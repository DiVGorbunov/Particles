#include "SceneFile.h"

#include "DemoScene.h"
#include "ImageLoader.h"

#include <particles/scene/Scene.h>
#include <particles/scene/SceneObject.h>
#include <particles/scene/SceneXml.h>

#include <QDebug>
#include <QDirIterator>
#include <QFile>

#include <algorithm>
#include <cmath>
#include <optional>
#include <span>

using namespace particles;

namespace {

// The folders of the built-in assets that scene files refer to, under ":/".
constexpr const char* kLibraryFolders[] = { "textures", "models" };
// The scene the editor starts with: editor/assets/scene.xml, compiled in with the assets.
constexpr const char* kStartupScenePath = ":/scene.xml";

// The library path ("textures/flame_8x8.png") of the built-in asset with these contents.
std::string FindLibraryFile(std::span<const uint8_t> bytes)
{
    for (const char* folder : kLibraryFolders)
    {
        QDirIterator files(QStringLiteral(":/") + QLatin1StringView(folder), QDir::Files,
                           QDirIterator::Subdirectories);
        while (files.hasNext())
        {
            const QFileInfo info = files.nextFileInfo();
            if (info.size() != static_cast<qint64>(bytes.size()))
            {
                continue; // only a file of the same size needs reading
            }
            QFile file(info.filePath());
            if (!file.open(QIODevice::ReadOnly))
            {
                continue;
            }
            const QByteArray data = file.readAll();
            if (data.size() == static_cast<qsizetype>(bytes.size()) &&
                std::equal(bytes.begin(), bytes.end(), reinterpret_cast<const uint8_t*>(data.constData())))
            {
                return info.filePath().mid(2).toStdString(); // without ":/"
            }
        }
    }
    return {};
}

std::optional<std::vector<uint8_t>> ReadLibraryFile(std::string_view path)
{
    const QString relative = QString::fromUtf8(path.data(), static_cast<qsizetype>(path.size()));
    // A scene names files in the library folders only.
    const bool inLibrary = std::ranges::any_of(kLibraryFolders, [&relative](const char* folder) {
        return relative.startsWith(QLatin1StringView(folder) + u'/');
    });
    if (!inLibrary || relative.contains(QStringLiteral("..")))
    {
        return std::nullopt;
    }
    QFile file(QStringLiteral(":/") + relative);
    if (!file.open(QIODevice::ReadOnly))
    {
        return std::nullopt;
    }
    const QByteArray data = file.readAll();
    return std::vector<uint8_t>(data.begin(), data.end());
}

SceneLibrary GetLibrary()
{
    return { .findFile = &FindLibraryFile, .readFile = &ReadLibraryFile };
}

// Euler angles from a quaternion carry float noise (9.999999 for 10): not what the panel should show.
Float3 RoundDegrees(const Float3& degrees)
{
    const auto round = [](float value) {
        const float rounded = std::round(value * 1000.0f) / 1000.0f;
        return rounded == 0.0f ? 0.0f : rounded;
    };
    return { round(degrees.x), round(degrees.y), round(degrees.z) };
}

} // namespace

std::string SaveSceneFile(const std::list<EditableParticleSystem>& systems)
{
    std::vector<const SceneObject*> objects;
    for (const EditableParticleSystem& system : systems)
    {
        // A system under another one's object is saved with that object.
        if (system.object->GetParent() == nullptr)
        {
            objects.push_back(system.object);
        }
    }
    return SaveSceneXml(objects, GetLibrary());
}

SceneFileLoadResult LoadSceneFile(Scene& scene, std::string_view xml)
{
    SceneFileLoadResult result;
    SceneLoadResult loaded = LoadSceneXml(xml, scene, GetImageDecoder(), GetLibrary());
    result.ok = loaded.ok;
    result.error = std::move(loaded.error);
    result.warnings = std::move(loaded.warnings);

    for (SceneObject* object : loaded.objects)
    {
        const auto loadedSystem = std::ranges::find(loaded.particleSystems, object, &LoadedParticleSystem::object);
        if (loadedSystem == loaded.particleSystems.end())
        {
            // The panel lists particle systems only: an object without one could be neither
            // edited, removed nor saved again.
            result.warnings.push_back("object '" + object->GetName() + "' has no particle system, left out");
            scene.DestroyObject(*object);
            continue;
        }
        EditableParticleSystem& system = result.systems.emplace_back();
        system.object = object;
        system.component = loadedSystem->component;
        system.asset = loadedSystem->asset;
        system.name = object->GetName();
        system.asset->name = system.name; // the panel keeps the two the same
        system.position = object->GetLocalTransform().position;
        system.rotationDegrees = RoundDegrees(object->GetLocalTransform().rotation.ToEulerDegrees());
    }
    return result;
}

std::vector<EditableParticleSystem> CreateStartupScene(Scene& scene, bool builtInDemo)
{
    if (builtInDemo)
    {
        return CreateDemoScene(scene);
    }
    QFile file(QString::fromLatin1(kStartupScenePath));
    if (!file.open(QIODevice::ReadOnly))
    {
        qWarning() << "No saved scene" << kStartupScenePath << "- showing the demo built in code";
        return CreateDemoScene(scene);
    }
    const QByteArray xml = file.readAll();
    SceneFileLoadResult loaded =
        LoadSceneFile(scene, std::string_view(xml.constData(), static_cast<size_t>(xml.size())));
    for (const std::string& warning : loaded.warnings)
    {
        qWarning().noquote() << "Scene" << kStartupScenePath << ":" << QString::fromStdString(warning);
    }
    if (!loaded.ok)
    {
        qWarning().noquote() << "Cannot load the scene" << kStartupScenePath << ":"
                             << QString::fromStdString(loaded.error) << "- showing the demo built in code";
        return CreateDemoScene(scene);
    }
    return std::move(loaded.systems);
}
