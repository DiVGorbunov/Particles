#pragma once

#include "particles/core/Image.h"
#include "particles/simulation/ParticleSystemAsset.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace particles {

class ParticleSystemComponent;
class Scene;
class SceneObject;

// XML format of a scene (version 1): objects with their particle systems, static meshes and
// children. The files the assets were loaded from (images, models, FGA fields) are stored once
// each at the end, and the assets refer to them by id:
//
//   <Scene version="1">
//     <Object name="Fire" position="-1.25 0 -4" rotation="0 0 0" scale="1">
//       <ParticleSystem version="1" name="Fire" seed="7">
//         ...ParticleSystemXml.h, with <Texture id="texture" name="flame_8x8.png" file="1"/>...
//       </ParticleSystem>
//       <Object name="Stone 1" position="0.62 0.08 0" rotation="0 10 0" scale="0.36">
//         <Mesh name="rock.fbx" file="2"/>
//       </Object>
//     </Object>
//     <File id="1" name="flame_8x8.png" library="textures/flame_8x8.png"/>
//     <File id="2" name="rock.fbx">...Base64...</File>
//   </Scene>
//
// Rotations are Euler angles in degrees (Quat::FromEulerDegrees). A file that the host keeps in
// a library of its own (the editor's built-in assets) is named by its path there instead of
// embedded. Only particle systems and meshes loaded from files are saved: cameras and meshes
// made in memory (the editor's ground) are left out, and so is a mesh component's texture.

// How a scene file refers to files the host has in its own library.
struct SceneLibrary
{
    // Saving: the library path of a file with these contents, or empty to embed the file.
    std::function<std::string(std::span<const uint8_t> bytes)> findFile;
    // Loading: the contents of the library file at `path`, or nullopt when there is none.
    std::function<std::optional<std::vector<uint8_t>>(std::string_view path)> readFile;
};

// The document for `objects`, each with its descendants.
std::string SaveSceneXml(std::span<const SceneObject* const> objects, const SceneLibrary& library = {});

struct LoadedParticleSystem
{
    SceneObject* object = nullptr;
    ParticleSystemComponent* component = nullptr;
    // The asset the component plays, writable (the component only holds it as const).
    std::shared_ptr<ParticleSystemAsset> asset;
};

struct SceneLoadResult
{
    bool ok = false;
    std::string error; // why nothing was loaded, when !ok
    // Parts that were skipped or kept at their defaults.
    std::vector<std::string> warnings;
    // The root objects created, in document order, and every particle system among them.
    std::vector<SceneObject*> objects;
    std::vector<LoadedParticleSystem> particleSystems;
};

// Adds the document's objects to `scene`. Embedded images and the textures of models are decoded
// by `decodeImage`.
SceneLoadResult LoadSceneXml(std::string_view xml, Scene& scene, const ImageDecoder& decodeImage,
                             const SceneLibrary& library = {});

} // namespace particles
