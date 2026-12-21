#pragma once

#include "particles/core/Image.h"
#include "particles/core/Xml.h"
#include "particles/simulation/ParticleSystemAsset.h"

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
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
//
// In a document that holds several assets (a scene file, SceneXml.h) the files are not embedded
// where they are used: they are kept once each in an XmlFileTable, and textures, meshes and
// vector fields name theirs by id: <Texture id="texture" name="flame_8x8.png" file="3"/>.

std::string SaveParticleSystemXml(const ParticleSystemAsset& asset);

struct Mesh;
struct VectorField;

// The files of a document that holds several assets. Assets that share a file also share what
// was decoded from it, so a texture used by many emitters is one image (and one GPU texture).
struct XmlFileTable
{
    struct File
    {
        std::string id;
        std::string name;
        std::vector<uint8_t> bytes;
    };
    std::vector<File> files;

    // Decoded on first use, by file id; nullptr when the file could not be decoded.
    std::unordered_map<std::string, std::shared_ptr<const Image>> images;
    std::unordered_map<std::string, std::shared_ptr<const Mesh>> meshes;
    std::unordered_map<std::string, std::shared_ptr<const VectorField>> fields;

    // Saving: the id of the file with these contents, added if it is new.
    std::string Add(std::string_view name, std::span<const uint8_t> bytes);
    // Loading: the file with this id, or nullptr.
    const File* Find(std::string_view id) const;
};

// The <ParticleSystem> element of the format, for documents that contain particle systems.
// With `files` the asset's files go to the table, without it they are embedded.
XmlElement WriteParticleSystemElement(const ParticleSystemAsset& asset, XmlFileTable* files);
// Reads a <ParticleSystem> element (never fails: what cannot be read becomes a warning).
// `files` gives the files that file="id" attributes refer to.
std::shared_ptr<ParticleSystemAsset> ReadParticleSystemElement(const XmlElement& element,
                                                               const ImageDecoder& decodeImage, XmlFileTable* files,
                                                               std::vector<std::string>& warnings);

struct ParticleSystemLoadResult
{
    std::shared_ptr<ParticleSystemAsset> asset; // nullptr if the file could not be loaded
    std::string error;                          // why, when asset is nullptr
    // Parts that were skipped or kept at their defaults (unknown modules, bad values, ...).
    std::vector<std::string> warnings;
};

ParticleSystemLoadResult LoadParticleSystemXml(std::string_view xml, const ImageDecoder& decodeImage);

} // namespace particles
