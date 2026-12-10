#include "render/ParticleTextureCache.h"

#include "particles/core/Image.h"
#include "particles/core/Log.h"
#include "particles/rhi/Device.h"

#include <algorithm>

namespace particles {

ParticleTextureCache::~ParticleTextureCache()
{
    Shutdown();
}

void ParticleTextureCache::Init(rhi::IDevice& device)
{
    m_device = &device;
}

void ParticleTextureCache::Shutdown()
{
    if (m_device == nullptr)
    {
        return;
    }
    for (CachedTexture& texture : m_textures)
    {
        m_device->Destroy(texture.handle);
    }
    m_textures.clear();
    m_device = nullptr;
}

rhi::TextureHandle ParticleTextureCache::Get(const std::shared_ptr<const Image>& image)
{
    if (!image || m_device == nullptr)
    {
        return {};
    }

    const auto cached = std::ranges::find(m_textures, image, &CachedTexture::image);
    if (cached != m_textures.end())
    {
        return cached->handle;
    }

    // First use: upload. A failure is cached too, so it is reported once.
    rhi::TextureHandle handle;
    if (image->IsValid())
    {
        handle = m_device->CreateTexture({
            .width = image->width,
            .height = image->height,
            .format = rhi::Format::RGBA8Unorm,
            .initialData = image->pixels.data(),
            .generateMips = true,
            .debugName = image->name,
        });
    }
    else
    {
        LogError("Particle image '{}' is invalid ({}x{}, {} bytes); drawing the default texture", image->name,
                 image->width, image->height, image->pixels.size());
    }
    m_textures.push_back({ image, handle });
    return handle;
}

void ParticleTextureCache::ReleaseUnused()
{
    if (m_device == nullptr)
    {
        return;
    }
    // An image only the cache still references belongs to no asset any more.
    std::erase_if(m_textures, [this](const CachedTexture& texture) {
        if (texture.image.use_count() > 1)
        {
            return false;
        }
        m_device->Destroy(texture.handle);
        return true;
    });
}

} // namespace particles
