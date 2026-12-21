#include "particles/scene/SceneXml.h"

#include "particles/core/Base64.h"
#include "particles/core/Fbx.h"
#include "particles/core/Mesh.h"
#include "particles/core/Xml.h"
#include "particles/scene/MeshComponent.h"
#include "particles/scene/ParticleSystemComponent.h"
#include "particles/scene/Scene.h"
#include "particles/scene/SceneObject.h"
#include "particles/simulation/ParticleSystemXml.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <initializer_list>
#include <locale>
#include <sstream>

namespace particles {

namespace {

constexpr uint32_t kFormatVersion = 1;
constexpr size_t kBase64LineLength = 100;

// Numbers as text always use '.', whatever the process locale is (as in ParticleSystemXml).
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

std::string Quote(std::string_view text)
{
    return "'" + std::string(text) + "'";
}

// Angles read back from a quaternion carry float noise (9.999999 for 10): a ten-thousandth of
// a degree is far below anything visible, and the file reads as it was typed.
Float3 RoundDegrees(const Float3& degrees)
{
    const auto round = [](float value) {
        const float rounded = std::round(value * 10000.0f) / 10000.0f;
        return rounded == 0.0f ? 0.0f : rounded; // no "-0"
    };
    return { round(degrees.x), round(degrees.y), round(degrees.z) };
}

// ---------------------------------------------------------------------------------------------
// Saving
// ---------------------------------------------------------------------------------------------

void WriteObject(XmlElement& parent, const SceneObject& object, XmlFileTable& files)
{
    XmlElement& element = parent.AddChild("Object");
    element.SetAttribute("name", object.GetName());
    const Transform& transform = object.GetLocalTransform();
    const Float3 rotation = RoundDegrees(transform.rotation.ToEulerDegrees());
    const Float3& position = transform.position;
    element.SetAttribute("position", FormatFloats({ position.x, position.y, position.z }));
    element.SetAttribute("rotation", FormatFloats({ rotation.x, rotation.y, rotation.z }));
    element.SetAttribute("scale", FormatFloats({ transform.scale }));

    if (const auto* component = object.GetComponent<ParticleSystemComponent>())
    {
        const ParticleSystemInstance& instance = component->GetInstance();
        XmlElement system = WriteParticleSystemElement(instance.GetAsset(), &files);
        system.SetAttribute("seed", std::to_string(instance.GetSeed()));
        element.children.push_back(std::move(system));
    }
    if (const auto* component = object.GetComponent<MeshComponent>())
    {
        // A mesh made in memory has no file to save.
        const std::shared_ptr<const Mesh>& mesh = component->GetMesh();
        if (mesh && !mesh->sourceFile.empty())
        {
            XmlElement& meshElement = element.AddChild("Mesh");
            meshElement.SetAttribute("name", mesh->name);
            meshElement.SetAttribute("file", files.Add(mesh->name, mesh->sourceFile));
        }
    }
    for (const SceneObject* child : object.GetChildren())
    {
        WriteObject(element, *child, files);
    }
}

// ---------------------------------------------------------------------------------------------
// Loading. What cannot be read is skipped with a warning, so a partly broken file still loads
// as much as it can.
// ---------------------------------------------------------------------------------------------

class SceneReader
{
public:
    SceneReader(Scene& scene, const ImageDecoder& decodeImage, SceneLoadResult& result)
        : m_scene(scene)
        , m_decodeImage(decodeImage)
        , m_result(result)
    {
    }

    void ReadFiles(const XmlElement& root, const SceneLibrary& library)
    {
        for (const XmlElement& element : root.children)
        {
            if (element.name != "File")
            {
                continue;
            }
            const std::string* id = element.FindAttribute("id");
            if (!id || m_files.Find(*id))
            {
                Warn(element.line, id ? "a second file " + Quote(*id) + " ignored" : "a file without an id ignored");
                continue;
            }
            XmlFileTable::File file;
            file.id = *id;
            if (const std::string* name = element.FindAttribute("name"))
            {
                file.name = *name;
            }

            if (const std::string* path = element.FindAttribute("library"))
            {
                std::optional<std::vector<uint8_t>> bytes =
                    library.readFile ? library.readFile(*path) : std::optional<std::vector<uint8_t>>();
                if (!bytes)
                {
                    Warn(element.line, "file " + Quote(*id) + ": " + Quote(*path) + " is not in the library");
                    continue;
                }
                file.bytes = std::move(*bytes);
            }
            else if (!DecodeBase64(element.text, file.bytes))
            {
                Warn(element.line, "file " + Quote(*id) + ": the embedded data is not valid Base64");
                continue;
            }
            m_files.files.push_back(std::move(file));
        }
    }

    SceneObject& ReadObject(const XmlElement& element, SceneObject* parent)
    {
        const std::string* name = element.FindAttribute("name");
        SceneObject& object = m_scene.CreateObject(name ? *name : "Object", parent);
        const std::string label = "object " + Quote(object.GetName());

        Transform transform;
        float numbers[3] = {};
        if (ReadFloats(element, label, "position", numbers))
        {
            transform.position = { numbers[0], numbers[1], numbers[2] };
        }
        if (ReadFloats(element, label, "rotation", numbers))
        {
            transform.rotation = Quat::FromEulerDegrees({ numbers[0], numbers[1], numbers[2] });
        }
        if (ReadFloats(element, label, "scale", { numbers, 1 }))
        {
            if (numbers[0] > 0.0f)
            {
                transform.scale = numbers[0];
            }
            else
            {
                Warn(element.line, label + ": scale must be above 0, using 1");
            }
        }
        object.SetLocalTransform(transform);
        for (const auto& [key, value] : element.attributes)
        {
            if (key != "name" && key != "position" && key != "rotation" && key != "scale")
            {
                Warn(element.line, label + ": unknown attribute " + key + " ignored");
            }
        }

        for (const XmlElement& child : element.children)
        {
            if (child.name == "ParticleSystem")
            {
                ReadParticleSystem(child, object, label);
            }
            else if (child.name == "Mesh")
            {
                ReadMesh(child, object, label);
            }
            else if (child.name == "Object")
            {
                ReadObject(child, &object);
            }
            else
            {
                Warn(child.line, label + ": unknown element <" + child.name + "> ignored");
            }
        }
        return object;
    }

private:
    void ReadParticleSystem(const XmlElement& element, SceneObject& object, const std::string& label)
    {
        std::vector<std::string> warnings;
        std::shared_ptr<ParticleSystemAsset> asset =
            ReadParticleSystemElement(element, m_decodeImage, &m_files, warnings);
        for (std::string& warning : warnings)
        {
            m_result.warnings.push_back(label + ": " + warning);
        }

        uint64_t seed = 1;
        if (const std::string* text = element.FindAttribute("seed"))
        {
            const auto [end, error] = std::from_chars(text->data(), text->data() + text->size(), seed);
            if (error != std::errc() || end != text->data() + text->size())
            {
                seed = 1;
                Warn(element.line, label + ": seed=" + Quote(*text) + " is not a whole number, using 1");
            }
        }
        auto& component = object.AddComponent<ParticleSystemComponent>(asset, seed);
        m_result.particleSystems.push_back({ .object = &object, .component = &component, .asset = std::move(asset) });
    }

    void ReadMesh(const XmlElement& element, SceneObject& object, const std::string& label)
    {
        const std::string* id = element.FindAttribute("file");
        const XmlFileTable::File* file = id ? m_files.Find(*id) : nullptr;
        if (!file)
        {
            Warn(element.line, label + ": the mesh's file is missing, no mesh");
            return;
        }

        // Shared with the particle systems that use the same model.
        std::shared_ptr<const Mesh>& mesh = m_files.meshes[file->id];
        if (!mesh)
        {
            const std::string* name = element.FindAttribute("name");
            MeshLoadResult loaded = LoadFbxMesh(file->bytes, name ? *name : file->name, m_decodeImage);
            for (const std::string& warning : loaded.warnings)
            {
                Warn(element.line, label + ": " + warning);
            }
            if (!loaded.mesh)
            {
                Warn(element.line, label + ": cannot read the model (" + loaded.error + "), no mesh");
                return;
            }
            mesh = std::move(loaded.mesh);
        }
        object.AddComponent<MeshComponent>(mesh);
    }

    // False when the attribute is missing or wrong (reported).
    bool ReadFloats(const XmlElement& element, const std::string& label, std::string_view attribute,
                    std::span<float> out)
    {
        const std::string* text = element.FindAttribute(attribute);
        if (!text)
        {
            return false;
        }
        if (!ParseFloats(*text, out))
        {
            Warn(element.line, label + ": " + std::string(attribute) + "=" + Quote(*text) + " is not " +
                                   std::to_string(out.size()) + " number(s), keeping the default");
            return false;
        }
        return true;
    }

    void Warn(uint32_t line, const std::string& message)
    {
        m_result.warnings.push_back("line " + std::to_string(line) + ": " + message);
    }

    Scene& m_scene;
    const ImageDecoder& m_decodeImage;
    SceneLoadResult& m_result;
    XmlFileTable m_files;
};

} // namespace

std::string SaveSceneXml(std::span<const SceneObject* const> objects, const SceneLibrary& library)
{
    XmlElement root;
    root.name = "Scene";
    root.SetAttribute("version", std::to_string(kFormatVersion));

    XmlFileTable files;
    for (const SceneObject* object : objects)
    {
        WriteObject(root, *object, files);
    }
    // The files go last, so the document starts with what is in the scene.
    for (const XmlFileTable::File& file : files.files)
    {
        XmlElement& element = root.AddChild("File");
        element.SetAttribute("id", file.id);
        element.SetAttribute("name", file.name);
        const std::string path = library.findFile ? library.findFile(file.bytes) : std::string();
        if (!path.empty())
        {
            element.SetAttribute("library", path);
        }
        else
        {
            element.text = EncodeBase64(file.bytes, kBase64LineLength);
        }
    }
    return WriteXml(root);
}

SceneLoadResult LoadSceneXml(std::string_view xml, Scene& scene, const ImageDecoder& decodeImage,
                             const SceneLibrary& library)
{
    SceneLoadResult result;
    const XmlParseResult parsed = ParseXml(xml);
    if (!parsed.ok)
    {
        result.error = "not a valid XML file (" + parsed.error + ")";
        return result;
    }
    const XmlElement& root = parsed.root;
    if (root.name != "Scene")
    {
        result.error = "the root element is <" + root.name + ">, expected <Scene>";
        return result;
    }
    uint32_t version = kFormatVersion;
    if (const std::string* text = root.FindAttribute("version"))
    {
        const auto [end, error] = std::from_chars(text->data(), text->data() + text->size(), version);
        if (error != std::errc() || end != text->data() + text->size())
        {
            version = kFormatVersion;
            result.warnings.push_back("version=" + Quote(*text) + " is not a number, reading as version " +
                                      std::to_string(kFormatVersion));
        }
    }
    if (version > kFormatVersion)
    {
        result.warnings.push_back("the scene is format version " + std::to_string(version) + ", newer than " +
                                  std::to_string(kFormatVersion) + ": unknown parts are skipped");
    }

    SceneReader reader(scene, decodeImage, result);
    reader.ReadFiles(root, library);
    for (const XmlElement& child : root.children)
    {
        if (child.name == "Object")
        {
            result.objects.push_back(&reader.ReadObject(child, nullptr));
        }
        else if (child.name != "File")
        {
            result.warnings.push_back("line " + std::to_string(child.line) + ": unknown element <" + child.name +
                                      "> ignored");
        }
    }
    result.ok = true;
    return result;
}

} // namespace particles
