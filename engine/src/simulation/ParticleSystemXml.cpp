#include "particles/simulation/ParticleSystemXml.h"

#include "particles/core/Base64.h"
#include "particles/core/Fbx.h"
#include "particles/core/VectorField.h"
#include "particles/core/Xml.h"
#include "particles/simulation/Modules.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <locale>
#include <sstream>

namespace particles {

namespace {

constexpr uint32_t kFormatVersion = 1;
constexpr size_t kBase64LineLength = 100;

// ---------------------------------------------------------------------------------------------
// Values as text. Numbers always use '.', whatever the process locale is.
// ---------------------------------------------------------------------------------------------

std::string FormatFloats(std::initializer_list<float> values)
{
    std::string text;
    char buffer[32];
    for (const float value : values)
    {
        if (!text.empty())
        {
            text += ' ';
        }
        // Shortest text that reads back as the same float.
        const auto [end, error] = std::to_chars(buffer, buffer + sizeof(buffer), value);
        text.append(buffer, error == std::errc() ? end : buffer);
    }
    return text;
}

// Exactly out.size() finite numbers separated by whitespace.
bool ParseFloats(std::string_view text, std::span<float> out)
{
    std::istringstream stream{ std::string(text) };
    stream.imbue(std::locale::classic());
    for (float& value : out)
    {
        if (!(stream >> value) || !std::isfinite(value))
        {
            return false;
        }
    }
    stream >> std::ws;
    return stream.eof();
}

bool ParseUInt(std::string_view text, uint32_t& value)
{
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    return error == std::errc() && end == text.data() + text.size();
}

bool ParseBool(std::string_view text, bool& value)
{
    if (text == "true" || text == "1")
    {
        value = true;
        return true;
    }
    if (text == "false" || text == "0")
    {
        value = false;
        return true;
    }
    return false;
}

std::string Quote(std::string_view text)
{
    return "'" + std::string(text) + "'";
}

// ---------------------------------------------------------------------------------------------
// Writing: parameters become attributes of `element`, curves and textures child elements.
// ---------------------------------------------------------------------------------------------

class XmlParameterWriter final : public ParameterVisitor
{
public:
    explicit XmlParameterWriter(XmlElement& element)
        : m_element(element)
    {
    }

    void Float(const ParameterName& name, float& value, const FloatHint&) override
    {
        m_element.SetAttribute(name.id, FormatFloats({ value }));
    }

    void Range(const ParameterName& name, FloatRange& value, const FloatHint&) override
    {
        m_element.SetAttribute(name.id, FormatFloats({ value.min, value.max }));
    }

    void Vector(const ParameterName& name, Float3& value, const FloatHint&) override
    {
        m_element.SetAttribute(name.id, FormatFloats({ value.x, value.y, value.z }));
    }

    void UInt(const ParameterName& name, uint32_t& value, uint32_t, uint32_t) override
    {
        m_element.SetAttribute(name.id, std::to_string(value));
    }

    void Bool(const ParameterName& name, bool& value) override
    {
        m_element.SetAttribute(name.id, value ? "true" : "false");
    }

    void Text(const ParameterName& name, std::string& value) override { m_element.SetAttribute(name.id, value); }

    void ColorValue(const ParameterName& name, Color& value) override
    {
        m_element.SetAttribute(name.id, FormatFloats({ value.r, value.g, value.b, value.a }));
    }

    void Curve(const ParameterName& name, FloatCurve& value, const FloatHint&) override
    {
        XmlElement& curve = AddChild("Curve", name);
        for (const auto& key : value.GetKeys())
        {
            XmlElement& keyElement = curve.AddChild("Key");
            keyElement.SetAttribute("time", FormatFloats({ key.time }));
            keyElement.SetAttribute("value", FormatFloats({ key.value }));
        }
    }

    void Gradient(const ParameterName& name, ColorGradient& value) override
    {
        XmlElement& gradient = AddChild("Gradient", name);
        for (const auto& key : value.GetKeys())
        {
            XmlElement& keyElement = gradient.AddChild("Key");
            keyElement.SetAttribute("time", FormatFloats({ key.time }));
            keyElement.SetAttribute("color", FormatFloats({ key.value.r, key.value.g, key.value.b, key.value.a }));
        }
    }

    void Texture(const ParameterName& name, std::shared_ptr<const Image>& value) override
    {
        if (!value)
        {
            return; // no element: no texture
        }
        XmlElement& texture = AddChild("Texture", name);
        texture.SetAttribute("name", value->name);
        if (!value->sourceFile.empty())
        {
            texture.SetAttribute("encoding", "file");
            texture.text = EncodeBase64(value->sourceFile, kBase64LineLength);
        }
        else
        {
            texture.SetAttribute("encoding", "rgba8");
            texture.SetAttribute("width", std::to_string(value->width));
            texture.SetAttribute("height", std::to_string(value->height));
            texture.text = EncodeBase64(value->pixels, kBase64LineLength);
        }
    }

    void MeshValue(const ParameterName& name, std::shared_ptr<const Mesh>& value) override
    {
        // The model file is embedded as it is; a mesh made in memory has none and is not saved.
        if (!value || value->sourceFile.empty())
        {
            return; // no element: no mesh
        }
        XmlElement& mesh = AddChild("Mesh", name);
        mesh.SetAttribute("name", value->name);
        mesh.SetAttribute("encoding", "file");
        mesh.text = EncodeBase64(value->sourceFile, kBase64LineLength);
    }

    void VectorFieldValue(const ParameterName& name, std::shared_ptr<const VectorField>& value) override
    {
        if (!value)
        {
            return;
        }
        // A generated field is saved as its recipe, an imported one as its FGA file.
        if (value->generator)
        {
            const VectorFieldGenerator& generator = *value->generator;
            XmlElement& field = AddChild("VectorField", name);
            field.SetAttribute("name", value->name);
            field.SetAttribute("generator", std::string(GetVectorFieldPatternId(generator.pattern)));
            field.SetAttribute("resolution", std::to_string(generator.resolution));
            field.SetAttribute("frequency", std::to_string(generator.frequency));
            field.SetAttribute("seed", std::to_string(generator.seed));
            return;
        }
        if (value->sourceFile.empty())
        {
            return; // built in memory: nothing to save
        }
        XmlElement& field = AddChild("VectorField", name);
        field.SetAttribute("name", value->name);
        field.SetAttribute("encoding", "file");
        field.text = EncodeBase64(value->sourceFile, kBase64LineLength);
    }

    void Choice(const ParameterName& name, std::span<const ChoiceOption> options, std::function<int()> get,
                std::function<void(int)>) override
    {
        const int index = get();
        if (index >= 0 && index < static_cast<int>(options.size()))
        {
            m_element.SetAttribute(name.id, std::string(options[static_cast<size_t>(index)].id));
        }
    }

private:
    XmlElement& AddChild(std::string tag, const ParameterName& name)
    {
        XmlElement& child = m_element.AddChild(std::move(tag));
        child.SetAttribute("id", std::string(name.id));
        return child;
    }

    XmlElement& m_element;
};

// ---------------------------------------------------------------------------------------------
// Reading: the reverse. Missing values keep their defaults; bad ones keep them too and are
// reported as warnings, so a partly broken file still loads as much as it can.
// ---------------------------------------------------------------------------------------------

class XmlParameterReader final : public ParameterVisitor
{
public:
    XmlParameterReader(const XmlElement& element, std::string context, const ImageDecoder& decodeImage,
                       std::vector<std::string>& warnings)
        : m_element(element)
        , m_context(std::move(context))
        , m_decodeImage(decodeImage)
        , m_warnings(warnings)
    {
    }

    void Float(const ParameterName& name, float& value, const FloatHint&) override
    {
        ReadFloats(name, { &value, 1 }, "a number");
    }

    void Range(const ParameterName& name, FloatRange& value, const FloatHint&) override
    {
        float numbers[2] = { value.min, value.max };
        if (ReadFloats(name, numbers, "two numbers (min max)"))
        {
            value = { numbers[0], numbers[1] };
        }
    }

    void Vector(const ParameterName& name, Float3& value, const FloatHint&) override
    {
        float numbers[3] = {};
        if (ReadFloats(name, numbers, "three numbers (x y z)"))
        {
            value = { numbers[0], numbers[1], numbers[2] };
        }
    }

    void UInt(const ParameterName& name, uint32_t& value, uint32_t min, uint32_t max) override
    {
        const std::string* text = Attribute(name);
        uint32_t number = 0;
        if (!text)
        {
            return;
        }
        if (!ParseUInt(*text, number))
        {
            WarnValue(name, *text, "a whole number");
            return;
        }
        value = std::clamp(number, min, max);
        if (value != number)
        {
            Warn(m_element.line, std::string(name.id) + " " + std::to_string(number) + " is out of range, using " +
                                     std::to_string(value));
        }
    }

    void Bool(const ParameterName& name, bool& value) override
    {
        if (const std::string* text = Attribute(name); text && !ParseBool(*text, value))
        {
            WarnValue(name, *text, "true or false");
        }
    }

    void Text(const ParameterName& name, std::string& value) override
    {
        if (const std::string* text = Attribute(name))
        {
            value = *text;
        }
    }

    void ColorValue(const ParameterName& name, Color& value) override
    {
        float numbers[4] = {};
        if (ReadFloats(name, numbers, "four numbers (r g b a)"))
        {
            value = { numbers[0], numbers[1], numbers[2], numbers[3] };
        }
    }

    void Curve(const ParameterName& name, FloatCurve& value, const FloatHint&) override
    {
        ReadKeys<float>(name, "Curve", "value", 1, value, [](const float* numbers) { return numbers[0]; });
    }

    void Gradient(const ParameterName& name, ColorGradient& value) override
    {
        ReadKeys<Color>(name, "Gradient", "color", 4, value, [](const float* numbers) {
            return Color{ numbers[0], numbers[1], numbers[2], numbers[3] };
        });
    }

    void Texture(const ParameterName& name, std::shared_ptr<const Image>& value) override
    {
        const XmlElement* texture = Child("Texture", name);
        if (!texture)
        {
            return;
        }
        const std::string* imageName = texture->FindAttribute("name");
        const std::string label = imageName ? Quote(*imageName) : std::string("texture");

        std::vector<uint8_t> bytes;
        if (!DecodeBase64(texture->text, bytes))
        {
            Warn(texture->line, label + ": the embedded data is not valid Base64, no texture");
            return;
        }

        const std::string* encoding = texture->FindAttribute("encoding");
        if (!encoding || *encoding == "file")
        {
            std::shared_ptr<Image> image = m_decodeImage ? m_decodeImage(imageName ? *imageName : "", bytes) : nullptr;
            if (!image)
            {
                Warn(texture->line, label + ": cannot decode the embedded image file, no texture");
                return;
            }
            value = std::move(image);
        }
        else if (*encoding == "rgba8")
        {
            auto image = std::make_shared<Image>();
            image->name = imageName ? *imageName : "";
            const std::string* width = texture->FindAttribute("width");
            const std::string* height = texture->FindAttribute("height");
            image->pixels = std::move(bytes);
            if (!width || !height || !ParseUInt(*width, image->width) || !ParseUInt(*height, image->height) ||
                !image->IsValid())
            {
                Warn(texture->line, label + ": RGBA8 data does not match width and height, no texture");
                return;
            }
            value = std::move(image);
        }
        else
        {
            Warn(texture->line, label + ": unknown encoding " + Quote(*encoding) + ", no texture");
        }
    }

    void MeshValue(const ParameterName& name, std::shared_ptr<const Mesh>& value) override
    {
        const XmlElement* mesh = Child("Mesh", name);
        if (!mesh)
        {
            return;
        }
        const std::string* meshName = mesh->FindAttribute("name");
        const std::string label = meshName ? Quote(*meshName) : std::string("mesh");

        const std::string* encoding = mesh->FindAttribute("encoding");
        if (encoding && *encoding != "file")
        {
            Warn(mesh->line, label + ": unknown encoding " + Quote(*encoding) + ", no mesh");
            return;
        }
        std::vector<uint8_t> bytes;
        if (!DecodeBase64(mesh->text, bytes))
        {
            Warn(mesh->line, label + ": the embedded data is not valid Base64, no mesh");
            return;
        }

        MeshLoadResult loaded = LoadFbxMesh(bytes, meshName ? *meshName : "", m_decodeImage);
        if (!loaded.mesh)
        {
            Warn(mesh->line, label + ": cannot read the embedded model (" + loaded.error + "), no mesh");
            return;
        }
        for (const std::string& warning : loaded.warnings)
        {
            Warn(mesh->line, label + ": " + warning);
        }
        value = std::move(loaded.mesh);
    }

    void VectorFieldValue(const ParameterName& name, std::shared_ptr<const VectorField>& value) override
    {
        const XmlElement* element = Child("VectorField", name);
        if (!element)
        {
            return;
        }
        const std::string* fieldName = element->FindAttribute("name");
        const std::string label = fieldName ? Quote(*fieldName) : std::string("vector field");

        if (const std::string* patternId = element->FindAttribute("generator"))
        {
            const std::optional<VectorFieldPattern> pattern = FindVectorFieldPattern(*patternId);
            if (!pattern)
            {
                Warn(element->line, label + ": unknown generator " + Quote(*patternId) + ", no field");
                return;
            }
            VectorFieldGenerator generator;
            generator.pattern = *pattern;
            const auto readUInt = [&](const char* attribute, uint32_t& out) {
                const std::string* text = element->FindAttribute(attribute);
                if (text && !ParseUInt(*text, out))
                {
                    Warn(element->line, label + ": bad " + attribute + " " + Quote(*text) + ", using " +
                                            std::to_string(out));
                }
            };
            readUInt("resolution", generator.resolution);
            readUInt("frequency", generator.frequency);
            readUInt("seed", generator.seed);
            std::shared_ptr<VectorField> field = GenerateVectorField(generator);
            if (fieldName)
            {
                field->name = *fieldName;
            }
            value = std::move(field);
            return;
        }

        const std::string* encoding = element->FindAttribute("encoding");
        if (encoding && *encoding != "file")
        {
            Warn(element->line, label + ": unknown encoding " + Quote(*encoding) + ", no field");
            return;
        }
        std::vector<uint8_t> bytes;
        if (!DecodeBase64(element->text, bytes))
        {
            Warn(element->line, label + ": the embedded data is not valid Base64, no field");
            return;
        }
        VectorFieldLoadResult loaded = LoadFga(bytes, fieldName ? *fieldName : "");
        if (!loaded.field)
        {
            Warn(element->line, label + ": cannot read the embedded FGA file (" + loaded.error + "), no field");
            return;
        }
        value = std::move(loaded.field);
    }

    void Choice(const ParameterName& name, std::span<const ChoiceOption> options, std::function<int()>,
                std::function<void(int)> set) override
    {
        const std::string* text = Attribute(name);
        if (!text)
        {
            return;
        }
        for (size_t i = 0; i < options.size(); ++i)
        {
            if (options[i].id == *text)
            {
                set(static_cast<int>(i));
                return;
            }
        }
        std::string expected;
        for (const ChoiceOption& option : options)
        {
            expected += (expected.empty() ? "" : ", ") + std::string(option.id);
        }
        WarnValue(name, *text, "one of " + expected);
    }

    // Reports attributes and child elements no parameter asked for (typos, newer versions).
    // `checkChildren` is false when the caller reads the children itself.
    void WarnUnused(std::initializer_list<std::string_view> handledAttributes = {}, bool checkChildren = true) const
    {
        for (const auto& [key, value] : m_element.attributes)
        {
            const bool used = std::ranges::find(m_usedAttributes, key) != m_usedAttributes.end() ||
                              std::ranges::find(handledAttributes, key) != handledAttributes.end();
            if (!used)
            {
                Warn(m_element.line, "unknown attribute " + key + " ignored");
            }
        }
        for (const XmlElement& child : m_element.children)
        {
            if (checkChildren && std::ranges::find(m_usedChildren, &child) == m_usedChildren.end())
            {
                Warn(child.line, "unknown element <" + child.name + "> ignored");
            }
        }
    }

private:
    const std::string* Attribute(const ParameterName& name)
    {
        m_usedAttributes.emplace_back(name.id);
        return m_element.FindAttribute(name.id);
    }

    const XmlElement* Child(std::string_view tag, const ParameterName& name)
    {
        for (const XmlElement& child : m_element.children)
        {
            const std::string* id = child.FindAttribute("id");
            if (child.name == tag && id && *id == name.id)
            {
                m_usedChildren.push_back(&child);
                return &child;
            }
        }
        return nullptr;
    }

    bool ReadFloats(const ParameterName& name, std::span<float> out, std::string_view expected)
    {
        const std::string* text = Attribute(name);
        if (!text)
        {
            return false;
        }
        std::vector<float> numbers(out.size());
        if (!ParseFloats(*text, numbers))
        {
            WarnValue(name, *text, expected);
            return false;
        }
        std::ranges::copy(numbers, out.begin());
        return true;
    }

    template <typename T, typename MakeValue>
    void ReadKeys(const ParameterName& name, std::string_view tag, std::string_view valueAttribute,
                  size_t valueCount, particles::Curve<T>& curve, MakeValue makeValue)
    {
        const XmlElement* element = Child(tag, name);
        if (!element)
        {
            return;
        }
        std::vector<typename particles::Curve<T>::Key> keys;
        for (const XmlElement& keyElement : element->children)
        {
            const std::string* time = keyElement.FindAttribute("time");
            const std::string* value = keyElement.FindAttribute(valueAttribute);
            float numbers[5] = {};
            if (keyElement.name != "Key" || !time || !value || !ParseFloats(*time, { numbers, 1 }) ||
                !ParseFloats(*value, { numbers + 1, valueCount }))
            {
                Warn(keyElement.line, "bad key in " + std::string(name.id) + " ignored (expected <Key time=\"...\" " +
                                          std::string(valueAttribute) + "=\"...\"/>)");
                continue;
            }
            keys.push_back({ numbers[0], makeValue(numbers + 1) });
        }
        curve.SetKeys(std::move(keys));
    }

    void WarnValue(const ParameterName& name, std::string_view text, std::string_view expected) const
    {
        Warn(m_element.line, std::string(name.id) + "=" + Quote(text) + " is not " + std::string(expected) +
                                 ", keeping the default");
    }

    void Warn(uint32_t line, const std::string& message) const
    {
        m_warnings.push_back("line " + std::to_string(line) + ", " + m_context + ": " + message);
    }

    const XmlElement& m_element;
    std::string m_context;
    const ImageDecoder& m_decodeImage;
    std::vector<std::string>& m_warnings;
    std::vector<std::string> m_usedAttributes;
    std::vector<const XmlElement*> m_usedChildren;
};

template <typename Module>
void WriteModules(XmlElement& emitterElement, const std::vector<std::unique_ptr<Module>>& stack)
{
    for (const auto& module : stack)
    {
        XmlElement& element = emitterElement.AddChild("Module");
        const ModuleType* type = FindModuleType(*module);
        element.SetAttribute("type", std::string(type ? type->id : module->GetTypeName()));
        element.SetAttribute("enabled", module->IsEnabled() ? "true" : "false");
        XmlParameterWriter writer(element);
        module->Reflect(writer);
    }
}

void LoadEmitter(const XmlElement& element, EmitterAsset& emitter, const ImageDecoder& decodeImage,
                 std::vector<std::string>& warnings)
{
    XmlParameterReader settings(element, "emitter", decodeImage, warnings);
    emitter.ReflectSettings(settings);
    settings.WarnUnused({}, false); // Renderer and Module elements are read below

    const std::string context = "emitter " + Quote(emitter.name);
    for (const XmlElement& child : element.children)
    {
        if (child.name == "Renderer")
        {
            // Files written before there were other renderer types have sprites without a type.
            const std::string* typeId = child.FindAttribute("type");
            const RendererType* type =
                FindRendererType(typeId ? std::string_view(*typeId) : SpriteRendererDesc::kTypeId);
            if (!type)
            {
                warnings.push_back("line " + std::to_string(child.line) + ", " + context + ": unknown renderer type " +
                                   Quote(*typeId) + ", drawing sprites");
                continue;
            }
            emitter.renderer = type->create();
            XmlParameterReader reader(child, context + " renderer", decodeImage, warnings);
            emitter.renderer->Reflect(reader);
            reader.WarnUnused({ "type" });
        }
        else if (child.name == "Module")
        {
            const std::string* typeId = child.FindAttribute("type");
            const ModuleType* type = typeId ? FindModuleType(*typeId) : nullptr;
            if (!type)
            {
                warnings.push_back("line " + std::to_string(child.line) + ", " + context + ": " +
                                   (typeId ? "unknown module type " + Quote(*typeId) : "module without a type") +
                                   " skipped");
                continue;
            }

            std::unique_ptr<EmitterModule> module = type->create();
            XmlParameterReader reader(child, context + " module " + std::string(type->id), decodeImage, warnings);
            bool enabled = true;
            if (const std::string* text = child.FindAttribute("enabled"); text && !ParseBool(*text, enabled))
            {
                warnings.push_back("line " + std::to_string(child.line) + ", " + context + ": enabled=" + Quote(*text) +
                                   " is not true or false, keeping the module enabled");
            }
            module->SetEnabled(enabled);
            module->Reflect(reader);
            reader.WarnUnused({ "type", "enabled" });
            emitter.AddModule(std::move(module));
        }
        else
        {
            warnings.push_back("line " + std::to_string(child.line) + ", " + context + ": unknown element <" +
                               child.name + "> ignored");
        }
    }
}

} // namespace

std::string SaveParticleSystemXml(const ParticleSystemAsset& asset)
{
    XmlElement root;
    root.name = "ParticleSystem";
    root.SetAttribute("version", std::to_string(kFormatVersion));
    root.SetAttribute("name", asset.name);

    // Reflect() takes mutable references; the writer only reads through them.
    for (const auto& emitter : asset.emitters)
    {
        XmlElement& emitterElement = root.AddChild("Emitter");
        XmlParameterWriter settings(emitterElement);
        emitter->ReflectSettings(settings);

        XmlElement& rendererElement = emitterElement.AddChild("Renderer");
        rendererElement.SetAttribute("type", std::string(emitter->renderer->GetTypeId()));
        XmlParameterWriter renderer(rendererElement);
        emitter->renderer->Reflect(renderer);

        WriteModules(emitterElement, emitter->spawnModules);
        WriteModules(emitterElement, emitter->initializeModules);
        WriteModules(emitterElement, emitter->updateModules);
    }
    return WriteXml(root);
}

ParticleSystemLoadResult LoadParticleSystemXml(std::string_view xml, const ImageDecoder& decodeImage)
{
    ParticleSystemLoadResult result;

    const XmlParseResult parsed = ParseXml(xml);
    if (!parsed.ok)
    {
        result.error = "not a valid XML file (" + parsed.error + ")";
        return result;
    }
    const XmlElement& root = parsed.root;
    if (root.name != "ParticleSystem")
    {
        result.error = "the root element is <" + root.name + ">, expected <ParticleSystem>";
        return result;
    }

    uint32_t version = kFormatVersion;
    if (const std::string* text = root.FindAttribute("version"); text && !ParseUInt(*text, version))
    {
        result.warnings.push_back("version=" + Quote(*text) + " is not a number, reading as version " +
                                  std::to_string(kFormatVersion));
    }
    if (version > kFormatVersion)
    {
        result.warnings.push_back("the file is format version " + std::to_string(version) + ", newer than " +
                                  std::to_string(kFormatVersion) + ": unknown parts are skipped");
    }

    auto asset = std::make_shared<ParticleSystemAsset>();
    if (const std::string* name = root.FindAttribute("name"))
    {
        asset->name = *name;
    }
    for (const XmlElement& child : root.children)
    {
        if (child.name != "Emitter")
        {
            result.warnings.push_back("line " + std::to_string(child.line) + ": unknown element <" + child.name +
                                      "> ignored");
            continue;
        }
        LoadEmitter(child, asset->AddEmitter("Emitter"), decodeImage, result.warnings);
    }
    result.asset = std::move(asset);
    return result;
}

} // namespace particles
