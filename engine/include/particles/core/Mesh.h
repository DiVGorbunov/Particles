#pragma once

#include "particles/core/Image.h"
#include "particles/core/Math.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace particles {

struct MeshVertex
{
    Float3 position;
    // Texture coordinates: u to the right, v down from the image's top row (as Image stores it).
    float u = 0.0f;
    float v = 0.0f;
    // Unit length, pointing out of the front face; the same space as the position.
    Float3 normal = { 0.0f, 1.0f, 0.0f };
};

// Triangle mesh in CPU memory, ready to draw: an indexed triangle list with counter-clockwise
// front faces, in the scene's space (right-handed, Y up, meters). Made from model files by
// LoadFbxMesh (particles/core/Fbx.h); renderers create GPU buffers from it on first use.
struct Mesh
{
    std::string name;
    std::vector<MeshVertex> vertices;
    std::vector<uint32_t> indices; // three per triangle, each less than vertices.size()

    // The base color texture that came with the model, or nullptr.
    std::shared_ptr<const Image> albedo;

    // The model file the mesh was read from, kept so assets can be saved with it; empty for
    // meshes made in memory.
    std::vector<uint8_t> sourceFile;

    bool IsValid() const { return !vertices.empty() && !indices.empty() && indices.size() % 3 == 0; }
    uint32_t GetTriangleCount() const { return static_cast<uint32_t>(indices.size() / 3); }
};

} // namespace particles
