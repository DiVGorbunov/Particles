#pragma once

#include "particles/rhi/Handle.h"

#include <memory>
#include <vector>

namespace particles {

struct Image;

namespace rhi {
class IDevice;
}

// GPU copies of the images particle assets draw with, shared by every particle type renderer.
// An image is uploaded on first use and released once no asset references it any more.
class ParticleTextureCache
{
public:
    ParticleTextureCache() = default;
    ~ParticleTextureCache();

    ParticleTextureCache(const ParticleTextureCache&) = delete;
    ParticleTextureCache& operator=(const ParticleTextureCache&) = delete;

    void Init(rhi::IDevice& device);
    void Shutdown();

    // The texture of `image`; a null handle if `image` is null or could not be uploaded (the
    // caller then draws with its default texture).
    rhi::TextureHandle Get(const std::shared_ptr<const Image>& image);

    // Once per frame: frees the textures of images that only the cache still references.
    void ReleaseUnused();

private:
    struct CachedTexture
    {
        std::shared_ptr<const Image> image;
        rhi::TextureHandle handle; // null if the image could not be uploaded
    };

    rhi::IDevice* m_device = nullptr;
    std::vector<CachedTexture> m_textures;
};

} // namespace particles
