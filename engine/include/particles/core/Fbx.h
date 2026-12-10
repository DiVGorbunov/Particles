#pragma once

#include "particles/core/Image.h"
#include "particles/core/Mesh.h"

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace particles {

struct MeshLoadResult
{
    std::shared_ptr<Mesh> mesh; // nullptr if the file could not be read
    std::string error;          // why, when mesh is nullptr
    // What was left out (textures that are not embedded, ...).
    std::vector<std::string> warnings;
};

// Reads an FBX model (binary or ASCII, any version ufbx reads) into one static mesh: every
// mesh in the file, placed where the file's node hierarchy puts it, triangulated and converted
// to the scene's space (right-handed, Y up, meters). Only positions and the first UV set are
// kept; animation, skinning and materials beyond the texture are not.
//
// The texture of the first material with a base color (or diffuse) texture becomes the mesh's
// albedo when the file embeds it; `decodeImage` decodes it, as the engine has no image decoders.
// `name` names the mesh, usually after its file. The file itself is kept in Mesh::sourceFile.
MeshLoadResult LoadFbxMesh(std::span<const uint8_t> file, std::string_view name, const ImageDecoder& decodeImage);

} // namespace particles
