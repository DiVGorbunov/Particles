#pragma once

#include "particles/core/Image.h"
#include "particles/simulation/ParticleSystemAsset.h"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace particles {

// XML format of a particle system asset (version 1):
//
//   <ParticleSystem version="1" name="Sparks">
//     <Emitter name="Sparks" maxParticles="2000" simulationSpace="World" offset="0 0 0" rotation="0 0 0">
//       <Renderer type="Sprite" blendMode="Additive" alignment="Camera" frameWidth="128" ...>
//         <Texture id="texture" name="burst.jpg" encoding="file">...Base64...</Texture>
//       </Renderer>
//       <Module type="SpawnRate" enabled="true" rate="450"/>
//       <Module type="SizeOverLife" enabled="true">
//         <Curve id="curve"><Key time="0" value="1"/><Key time="1" value="0.3"/></Curve>
//       </Module>
//     </Emitter>
//   </ParticleSystem>
//
// Attributes and child elements are the parameters the asset reflects (ParameterVisitor),
// named by their ids; ranges, vectors and colors are space-separated numbers. Modules are
// written stage by stage in stack order and loaded back into their stage's stack. The
// renderer's `type` is a RendererType id (Sprite, Ribbon, Mesh); without it the renderer is a
// Sprite. Textures are embedded: the original image file (encoding="file") when the image has
// one, otherwise the raw RGBA8 pixels (encoding="rgba8" with width and height). Meshes embed
// their model file: <Mesh id="mesh" name="crystal.fbx" encoding="file">...Base64...</Mesh>,
// read back with LoadFbxMesh; meshes made in memory have no file and are not saved.

std::string SaveParticleSystemXml(const ParticleSystemAsset& asset);

struct ParticleSystemLoadResult
{
    std::shared_ptr<ParticleSystemAsset> asset; // nullptr if the file could not be loaded
    std::string error;                          // why, when asset is nullptr
    // Parts that were skipped or kept at their defaults (unknown modules, bad values, ...).
    std::vector<std::string> warnings;
};

ParticleSystemLoadResult LoadParticleSystemXml(std::string_view xml, const ImageDecoder& decodeImage);

} // namespace particles
