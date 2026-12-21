// The engine side of the MCP server: see CMakeLists.txt. Both functions return JSON.

#include <particles/core/Xml.h>
#include <particles/simulation/Modules.h>
#include <particles/simulation/ParticleSystemInstance.h>
#include <particles/simulation/ParticleSystemXml.h>
#include <particles/simulation/Renderers.h>

#include <emscripten/bind.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <string>
#include <string_view>
#include <vector>

using namespace particles;

namespace {

// ---------------------------------------------------------------------------------------------
// JSON
// ---------------------------------------------------------------------------------------------

std::string Json(std::string_view text)
{
    constexpr char kHex[] = "0123456789abcdef";
    std::string out = "\"";
    for (const char c : text)
    {
        if (c == '"' || c == '\\')
        {
            out += '\\';
            out += c;
        }
        else if (static_cast<unsigned char>(c) < 0x20)
        {
            out += "\\u00";
            out += kHex[c >> 4];
            out += kHex[c & 15];
        }
        else
        {
            out += c;
        }
    }
    return out + '"';
}

std::string Json(float value)
{
    char buffer[32];
    const auto [end, error] = std::to_chars(buffer, buffer + sizeof(buffer), std::isfinite(value) ? value : 0.0f);
    return { buffer, error == std::errc() ? end : buffer };
}

std::string Json(const Float3& value)
{
    return "[" + Json(value.x) + "," + Json(value.y) + "," + Json(value.z) + "]";
}

std::string Json(const Color& value)
{
    return "[" + Json(value.r) + "," + Json(value.g) + "," + Json(value.b) + "," + Json(value.a) + "]";
}

// "a,b,c" from anything with a function that writes one item.
template <typename Items, typename Write>
std::string Join(const Items& items, Write write)
{
    std::string out;
    for (const auto& item : items)
    {
        out += (out.empty() ? "" : ",") + write(item);
    }
    return out;
}

std::string Json(const XmlElement& element)
{
    return "{\"name\":" + Json(element.name) + ",\"attributes\":{" +
           Join(element.attributes, [](const auto& a) { return Json(a.first) + ":" + Json(a.second); }) +
           "},\"children\":[" + Join(element.children, [](const XmlElement& child) { return Json(child); }) +
           "],\"text\":" + Json(element.text) + "}";
}

// ---------------------------------------------------------------------------------------------
// Description of the parameters
// ---------------------------------------------------------------------------------------------

// Lists the parameters an object reflects, with their types, defaults and usual ranges.
class ParameterDescriber final : public ParameterVisitor
{
public:
    std::string GetJson() const
    {
        return "[" + Join(m_parameters, [](const std::string& parameter) { return parameter; }) + "]";
    }

    void Float(const ParameterName& name, float& value, const FloatHint& hint) override
    {
        Add(name, "float", Json(value), Limits(hint));
    }
    void Range(const ParameterName& name, FloatRange& value, const FloatHint& hint) override
    {
        Add(name, "range", "[" + Json(value.min) + "," + Json(value.max) + "]", Limits(hint));
    }
    void Vector(const ParameterName& name, Float3& value, const FloatHint& hint) override
    {
        Add(name, "vector", Json(value), Limits(hint));
    }
    void UInt(const ParameterName& name, uint32_t& value, uint32_t min, uint32_t max) override
    {
        Add(name, "uint", std::to_string(value),
            ",\"min\":" + std::to_string(min) + ",\"max\":" + std::to_string(max));
    }
    void Bool(const ParameterName& name, bool& value) override { Add(name, "bool", value ? "true" : "false"); }
    void Text(const ParameterName& name, std::string& value) override { Add(name, "text", Json(value)); }
    void ColorValue(const ParameterName& name, Color& value) override { Add(name, "color", Json(value)); }
    void Curve(const ParameterName& name, FloatCurve& value, const FloatHint& hint) override
    {
        const auto key = [](const FloatCurve::Key& k) { return "[" + Json(k.time) + "," + Json(k.value) + "]"; };
        Add(name, "curve", "[" + Join(value.GetKeys(), key) + "]", Limits(hint));
    }
    void Gradient(const ParameterName& name, ColorGradient& value) override
    {
        const auto key = [](const ColorGradient::Key& k) { return "[" + Json(k.time) + "," + Json(k.value) + "]"; };
        Add(name, "gradient", "[" + Join(value.GetKeys(), key) + "]");
    }
    void Texture(const ParameterName& name, std::shared_ptr<const Image>&) override { Add(name, "texture", "null"); }
    void MeshValue(const ParameterName& name, std::shared_ptr<const Mesh>&) override { Add(name, "mesh", "null"); }
    void VectorFieldValue(const ParameterName& name, std::shared_ptr<const VectorField>&) override
    {
        const VectorFieldGenerator generator;
        const auto patterns = { VectorFieldPattern::CurlNoise, VectorFieldPattern::Vortex };
        Add(name, "vectorField", "null",
            ",\"generators\":[" +
                Join(patterns, [](VectorFieldPattern p) { return Json(GetVectorFieldPatternId(p)); }) +
                "],\"resolution\":" + std::to_string(generator.resolution) +
                ",\"maxResolution\":" + std::to_string(VectorField::kMaxSize) +
                ",\"frequency\":" + std::to_string(generator.frequency) +
                ",\"seed\":" + std::to_string(generator.seed));
    }
    void Choice(const ParameterName& name, std::span<const ChoiceOption> options, std::function<int()> get,
                std::function<void(int)>) override
    {
        Add(name, "choice", Json(options[static_cast<size_t>(get())].id),
            ",\"options\":[" + Join(options, [](const ChoiceOption& option) { return Json(option.id); }) + "]");
    }

private:
    static std::string Limits(const FloatHint& hint)
    {
        return ",\"min\":" + Json(hint.min) + ",\"max\":" + Json(hint.max);
    }

    void Add(const ParameterName& name, std::string_view type, const std::string& defaultValue,
             const std::string& more = {})
    {
        m_parameters.push_back("{\"id\":" + Json(name.id) + ",\"label\":" + Json(name.label) + ",\"type\":" +
                               Json(type) + ",\"default\":" + defaultValue + more + "}");
    }

    std::vector<std::string> m_parameters;
};

std::string DescribeEngine()
{
    ParameterDescriber emitterParameters;
    EmitterAsset().ReflectSettings(emitterParameters);

    const auto renderer = [](const RendererType& type) {
        ParameterDescriber parameters;
        type.create()->Reflect(parameters);
        return "{\"id\":" + Json(type.id) + ",\"description\":" + Json(type.description) +
               ",\"parameters\":" + parameters.GetJson() + "}";
    };
    const auto module = [](const ModuleType& type) {
        constexpr std::string_view kStages[] = { "Spawn", "Initialize", "Update" };
        ParameterDescriber parameters;
        type.create()->Reflect(parameters);
        return "{\"id\":" + Json(type.id) + ",\"stage\":" + Json(kStages[static_cast<size_t>(type.stage)]) +
               ",\"description\":" + Json(type.description) + ",\"parameters\":" + parameters.GetJson() + "}";
    };
    return "{\"emitter\":" + emitterParameters.GetJson() + ",\"renderers\":[" + Join(GetRendererTypes(), renderer) +
           "],\"modules\":[" + Join(GetModuleTypes(), module) + "]}";
}

// ---------------------------------------------------------------------------------------------
// Checking an effect
// ---------------------------------------------------------------------------------------------

constexpr float kStepSeconds = 1.0f / 30.0f;
constexpr uint32_t kSamplesPerStep = 64;   // particles of an emitter looked at in one step
constexpr uint32_t kMeasuredCapacity = 4000; // enough of a GPU emitter to see where it goes

// Images are not decoded here (the editor does it): a stand-in that keeps the file, so that it
// is saved again as it was.
std::shared_ptr<Image> KeepImageFile(std::string_view name, std::span<const uint8_t> data)
{
    auto image = std::make_shared<Image>();
    image->name = name;
    image->width = 1;
    image->height = 1;
    image->pixels.assign(4, 255);
    image->sourceFile.assign(data.begin(), data.end());
    return image;
}

// Where the particles were: the box that holds nearly all of them, stray ones left out.
struct Extents
{
    std::array<std::vector<float>, 3> low;
    std::array<std::vector<float>, 3> high;
    std::vector<float> centerHeights; // without the size: how low the particles themselves go

    void Add(const Float3& position, float halfSize)
    {
        centerHeights.push_back(position.y);
        const float values[3] = { position.x, position.y, position.z };
        for (size_t axis = 0; axis < 3; ++axis)
        {
            low[axis].push_back(values[axis] - halfSize);
            high[axis].push_back(values[axis] + halfSize);
        }
    }

    static float Percentile(std::vector<float>& values, float fraction)
    {
        const auto nth = values.begin() + static_cast<ptrdiff_t>(fraction * static_cast<float>(values.size() - 1));
        std::ranges::nth_element(values, nth);
        return *nth;
    }

    std::string GetJson()
    {
        if (low[0].empty())
        {
            return "null";
        }
        const Float3 min = { Percentile(low[0], 0.02f), Percentile(low[1], 0.02f), Percentile(low[2], 0.02f) };
        const Float3 max = { Percentile(high[0], 0.98f), Percentile(high[1], 0.98f), Percentile(high[2], 0.98f) };
        return "{\"min\":" + Json(min) + ",\"max\":" + Json(max) +
               ",\"lowestCenter\":" + Json(Percentile(centerHeights, 0.02f)) + "}";
    }
};

struct EmitterStats
{
    uint32_t peak = 0;
    double peakTime = 0.0;
    double lastAlive = 0.0;
    double fullSince = -1.0; // when particles first had no room
    Extents extents;
};

std::vector<EmitterStats> Simulate(const std::shared_ptr<ParticleSystemAsset>& asset, float seconds)
{
    std::vector<EmitterStats> stats(asset->emitters.size());

    // Counts, with every emitter as it is: a GPU emitter's births and deaths are known here too.
    ParticleSystemInstance instance(asset);
    const int steps = static_cast<int>(seconds / kStepSeconds);
    for (int step = 0; step < steps; ++step)
    {
        const double time = step * static_cast<double>(kStepSeconds);
        instance.Update(kStepSeconds, {});
        for (size_t i = 0; i < stats.size(); ++i)
        {
            const EmitterInstance& emitter = instance.GetEmitters()[i];
            const uint32_t count = emitter.GetParticleCount();
            EmitterStats& s = stats[i];
            if (count > s.peak)
            {
                s.peak = count;
                s.peakTime = time;
            }
            if (count > 0)
            {
                s.lastAlive = time;
            }
            uint32_t wanted = 0;
            for (const auto& module : emitter.GetAsset().spawnModules)
            {
                wanted += module->IsEnabled() ? module->GetSpawnCount({ time, time + kStepSeconds }) : 0;
            }
            if (s.fullSince < 0.0 && wanted > 0 && count >= emitter.GetAsset().maxParticles)
            {
                s.fullSince = time;
            }
        }
    }

    // Places, on the CPU: only there can the particles be read.
    for (const auto& emitter : asset->emitters)
    {
        if (emitter->simulationTarget == SimulationTarget::Gpu)
        {
            emitter->simulationTarget = SimulationTarget::Cpu;
            emitter->maxParticles = std::min(emitter->maxParticles, kMeasuredCapacity);
        }
    }
    ParticleSystemInstance measured(asset);
    for (int step = 0; step < steps; ++step)
    {
        measured.Update(kStepSeconds, {});
        for (size_t i = 0; i < stats.size(); ++i)
        {
            const ParticleData& particles = measured.GetEmitters()[i].GetParticles();
            const EmitterAsset& emitter = measured.GetEmitters()[i].GetAsset();
            const bool local = emitter.simulationSpace == SimulationSpace::Local;
            const Transform emitterToSystem = local ? emitter.GetLocalTransform() : Transform{};
            const uint32_t stride = std::max(particles.count / kSamplesPerStep, 1u);
            for (uint32_t p = 0; p < particles.count; p += stride)
            {
                stats[i].extents.Add(emitterToSystem.TransformPoint(particles.position[p]), particles.size[p] * 0.5f);
            }
        }
    }
    return stats;
}

// Loads an effect as the editor would. Returns { error } or { warnings, xml, document, emitters }:
// `xml` is the effect as the engine saves it, `document` the same as a tree, `emitters` what
// they did in `seconds` of simulation (a system at the origin; bounds in system space, with the
// particles' sizes; lowestCenter without).
std::string CheckParticleSystem(const std::string& xml, float seconds)
{
    const ParticleSystemLoadResult loaded = LoadParticleSystemXml(xml, KeepImageFile);
    if (!loaded.asset)
    {
        return "{\"error\":" + Json(loaded.error) + "}";
    }
    const std::string saved = SaveParticleSystemXml(*loaded.asset);
    std::vector<EmitterStats> stats = Simulate(loaded.asset, seconds);

    std::string emitters;
    for (size_t i = 0; i < stats.size(); ++i)
    {
        EmitterStats& s = stats[i];
        emitters += (i > 0 ? ",{" : "{") + ("\"name\":" + Json(loaded.asset->emitters[i]->name)) +
                    ",\"peak\":" + std::to_string(s.peak) + ",\"peakTime\":" + Json(static_cast<float>(s.peakTime)) +
                    ",\"lastAlive\":" + Json(static_cast<float>(s.lastAlive)) +
                    ",\"fullSince\":" + Json(static_cast<float>(s.fullSince)) + ",\"bounds\":" + s.extents.GetJson() +
                    "}";
    }
    return "{\"warnings\":[" + Join(loaded.warnings, [](const std::string& w) { return Json(w); }) +
           "],\"xml\":" + Json(saved) + ",\"document\":" + Json(ParseXml(saved).root) + ",\"emitters\":[" + emitters +
           "]}";
}

} // namespace

EMSCRIPTEN_BINDINGS(particles_tool)
{
    emscripten::function("describeEngine", &DescribeEngine);
    emscripten::function("checkParticleSystem", &CheckParticleSystem);
}
