#include "render/GpuAssetCache.h"

#include "particles/core/Image.h"
#include "particles/core/Log.h"
#include "particles/core/Mesh.h"
#include "particles/core/VectorField.h"
#include "particles/rhi/Device.h"

#include <algorithm>

namespace particles {

GpuAssetCache::~GpuAssetCache()
{
    Shutdown();
}

void GpuAssetCache::Init(rhi::IDevice& device)
{
    m_device = &device;
}

void GpuAssetCache::Shutdown()
{
    if (m_device == nullptr)
    {
        return;
    }
    for (CachedTexture& texture : m_textures)
    {
        m_device->Destroy(texture.handle);
    }
    for (CachedMesh& mesh : m_meshes)
    {
        Destroy(mesh.buffers);
    }
    for (CachedField& field : m_fields)
    {
        m_device->Destroy(field.handle);
    }
    m_textures.clear();
    m_meshes.clear();
    m_fields.clear();
    m_device = nullptr;
}

rhi::TextureHandle GpuAssetCache::GetTexture(const std::shared_ptr<const Image>& image, ImageColorSpace colorSpace)
{
    if (!image || m_device == nullptr)
    {
        return {};
    }

    const auto cached = std::ranges::find_if(m_textures, [&](const CachedTexture& texture) {
        return texture.image == image && texture.colorSpace == colorSpace;
    });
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
            .format = colorSpace == ImageColorSpace::Srgb ? rhi::Format::RGBA8UnormSrgb : rhi::Format::RGBA8Unorm,
            .initialData = image->pixels.data(),
            .generateMips = true,
            .debugName = image->name,
        });
    }
    else
    {
        LogError("Image '{}' is invalid ({}x{}, {} bytes); drawing the default texture", image->name, image->width,
                 image->height, image->pixels.size());
    }
    m_textures.push_back({ image, colorSpace, handle });
    return handle;
}

rhi::TextureHandle GpuAssetCache::GetVectorField(const std::shared_ptr<const VectorField>& field)
{
    if (!field || m_device == nullptr)
    {
        return {};
    }
    const auto cached = std::ranges::find(m_fields, field, &CachedField::field);
    if (cached != m_fields.end())
    {
        return cached->handle;
    }

    rhi::TextureHandle handle;
    if (field->IsValid())
    {
        // Same cell order as the field: x fastest, then y, then z.
        std::vector<float> texels(field->vectors.size() * 4);
        for (size_t i = 0; i < field->vectors.size(); ++i)
        {
            texels[i * 4 + 0] = field->vectors[i].x;
            texels[i * 4 + 1] = field->vectors[i].y;
            texels[i * 4 + 2] = field->vectors[i].z;
        }
        handle = m_device->CreateTexture({
            .dimension = rhi::TextureDimension::Texture3D,
            .width = field->sizeX,
            .height = field->sizeY,
            .depth = field->sizeZ,
            .format = rhi::Format::RGBA16Float,
            .initialData = texels.data(),
            .debugName = field->name,
        });
    }
    else
    {
        LogError("Vector field '{}' is invalid ({}x{}x{}, {} vectors); it has no effect on the GPU", field->name,
                 field->sizeX, field->sizeY, field->sizeZ, field->vectors.size());
    }
    m_fields.push_back({ field, handle });
    return handle;
}

GpuMesh GpuAssetCache::GetMesh(const std::shared_ptr<const Mesh>& mesh)
{
    if (!mesh || m_device == nullptr)
    {
        return {};
    }

    const auto cached = std::ranges::find(m_meshes, mesh, &CachedMesh::mesh);
    if (cached != m_meshes.end())
    {
        return cached->buffers;
    }

    // First use: upload. A failure is cached too, so it is reported once.
    GpuMesh buffers;
    const bool indicesInRange = std::ranges::all_of(
        mesh->indices, [count = mesh->vertices.size()](uint32_t index) { return index < count; });
    if (mesh->IsValid() && indicesInRange)
    {
        buffers.vertices = m_device->CreateBuffer({
            .usage = rhi::BufferUsage::Vertex,
            .memory = rhi::BufferMemory::Static,
            .size = static_cast<uint32_t>(mesh->vertices.size() * sizeof(MeshVertex)),
            .initialData = mesh->vertices.data(),
            .debugName = mesh->name,
        });
        buffers.indices = m_device->CreateBuffer({
            .usage = rhi::BufferUsage::Index,
            .memory = rhi::BufferMemory::Static,
            .size = static_cast<uint32_t>(mesh->indices.size() * sizeof(uint32_t)),
            .initialData = mesh->indices.data(),
            .debugName = mesh->name,
        });
        if (buffers.vertices && buffers.indices)
        {
            buffers.indexCount = static_cast<uint32_t>(mesh->indices.size());
        }
        else
        {
            Destroy(buffers);
            LogError("Could not upload mesh '{}'", mesh->name);
        }
    }
    else
    {
        LogError("Mesh '{}' is invalid ({} vertices, {} indices); drawing the default mesh", mesh->name,
                 mesh->vertices.size(), mesh->indices.size());
    }
    m_meshes.push_back({ mesh, buffers });
    return buffers;
}

void GpuAssetCache::ReleaseUnused()
{
    if (m_device == nullptr)
    {
        return;
    }
    // Meshes first: a released mesh may hold the last other reference to its albedo image.
    std::erase_if(m_meshes, [this](CachedMesh& mesh) {
        if (mesh.mesh.use_count() > 1)
        {
            return false;
        }
        Destroy(mesh.buffers);
        return true;
    });
    std::erase_if(m_fields, [this](const CachedField& field) {
        if (field.field.use_count() > 1)
        {
            return false;
        }
        m_device->Destroy(field.handle);
        return true;
    });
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

void GpuAssetCache::Destroy(GpuMesh& buffers)
{
    m_device->Destroy(buffers.vertices);
    m_device->Destroy(buffers.indices);
    buffers = {};
}

} // namespace particles
