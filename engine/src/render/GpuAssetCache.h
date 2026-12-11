#pragma once

#include "particles/rhi/Handle.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace particles {

struct Image;
struct Mesh;
struct VectorField;

namespace rhi {
class IDevice;
}

// A mesh's GPU buffers: MeshVertex vertices and 32-bit triangle list indices.
struct GpuMesh
{
    rhi::BufferHandle vertices;
    rhi::BufferHandle indices;
    uint32_t indexCount = 0; // 0 for no mesh

    explicit operator bool() const { return indexCount > 0; }
};

// How the RGB of an image is read.
enum class ImageColorSpace : uint8_t
{
    Srgb,   // colors (how images are painted): sampled as linear values
    Linear, // data, such as distortion directions: sampled as stored
};

// GPU copies of the images, meshes and vector fields that assets and scene components draw
// with, shared by every renderer of a frame. Each is uploaded on first use and released once
// nothing but the cache references it any more.
class GpuAssetCache
{
public:
    GpuAssetCache() = default;
    ~GpuAssetCache();

    GpuAssetCache(const GpuAssetCache&) = delete;
    GpuAssetCache& operator=(const GpuAssetCache&) = delete;

    void Init(rhi::IDevice& device);
    void Shutdown();

    // The texture of `image`; a null handle if `image` is null or could not be uploaded (the
    // caller then draws with its default texture). An image read both ways gets two textures.
    rhi::TextureHandle GetTexture(const std::shared_ptr<const Image>& image,
                                  ImageColorSpace colorSpace = ImageColorSpace::Srgb);

    // The buffers of `mesh`; empty if `mesh` is null or could not be uploaded (the caller then
    // draws its default mesh).
    GpuMesh GetMesh(const std::shared_ptr<const Mesh>& mesh);

    // `field` as a 3D RGBA16Float texture (xyz: the vector, cell (0, 0, 0) first); a null
    // handle if `field` is null or could not be uploaded.
    rhi::TextureHandle GetVectorField(const std::shared_ptr<const VectorField>& field);

    // Once per frame, before anything asks for textures or meshes: frees those whose image,
    // mesh or field only the cache still references.
    void ReleaseUnused();

private:
    struct CachedTexture
    {
        std::shared_ptr<const Image> image;
        ImageColorSpace colorSpace = ImageColorSpace::Srgb;
        rhi::TextureHandle handle; // null if the image could not be uploaded
    };

    struct CachedMesh
    {
        std::shared_ptr<const Mesh> mesh;
        GpuMesh buffers; // null handles if the mesh could not be uploaded
    };

    struct CachedField
    {
        std::shared_ptr<const VectorField> field;
        rhi::TextureHandle handle; // null if the field could not be uploaded
    };

    void Destroy(GpuMesh& buffers);

    rhi::IDevice* m_device = nullptr;
    std::vector<CachedTexture> m_textures;
    std::vector<CachedMesh> m_meshes;
    std::vector<CachedField> m_fields;
};

} // namespace particles
