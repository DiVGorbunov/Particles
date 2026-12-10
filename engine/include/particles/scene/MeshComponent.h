#pragma once

#include "particles/core/Image.h"
#include "particles/core/Mesh.h"
#include "particles/scene/Component.h"

#include <memory>
#include <utility>

namespace particles {

// Draws a static mesh at its scene object's transform: opaque and unlit, textured with its
// albedo. Without a mesh it draws nothing.
class MeshComponent final : public Component
{
public:
    explicit MeshComponent(std::shared_ptr<const Mesh> mesh, std::shared_ptr<const Image> texture = nullptr)
        : m_mesh(std::move(mesh))
        , m_texture(std::move(texture))
    {
    }

    const std::shared_ptr<const Mesh>& GetMesh() const { return m_mesh; }
    void SetMesh(std::shared_ptr<const Mesh> mesh) { m_mesh = std::move(mesh); }

    // Replaces the mesh's own albedo when set; without either the mesh is white.
    const std::shared_ptr<const Image>& GetTexture() const { return m_texture; }
    void SetTexture(std::shared_ptr<const Image> texture) { m_texture = std::move(texture); }

private:
    std::shared_ptr<const Mesh> m_mesh;
    std::shared_ptr<const Image> m_texture;
};

} // namespace particles
