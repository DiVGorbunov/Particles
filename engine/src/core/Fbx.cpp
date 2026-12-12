#include "particles/core/Fbx.h"

#include <ufbx.h>

#include <format>
#include <utility>

namespace particles {

namespace {

struct SceneDeleter
{
    void operator()(ufbx_scene* scene) const { ufbx_free_scene(scene); }
};
using ScenePtr = std::unique_ptr<ufbx_scene, SceneDeleter>;

std::string ToString(const ufbx_string& text)
{
    return std::string(text.data, text.length);
}

std::string DescribeError(const ufbx_error& error)
{
    std::string text = ToString(error.description);
    if (error.info_length > 0)
    {
        text += ": ";
        text.append(error.info, error.info_length);
    }
    return text;
}

// The last part of a path, whichever slashes the tool that wrote the file used.
std::string GetFileName(const ufbx_string& path)
{
    std::string text = ToString(path);
    const size_t slash = text.find_last_of("/\\");
    return slash == std::string::npos ? text : text.substr(slash + 1);
}

// The texture a material takes its base color from: the PBR base color, or the diffuse color
// of older files. A layered texture stands for its first file texture.
const ufbx_texture* FindAlbedoTexture(const ufbx_material& material)
{
    for (const ufbx_texture* texture : { material.pbr.base_color.texture, material.fbx.diffuse_color.texture })
    {
        if (texture == nullptr)
        {
            continue;
        }
        if (texture->type == UFBX_TEXTURE_FILE)
        {
            return texture;
        }
        if (texture->file_textures.count > 0)
        {
            return texture->file_textures[0];
        }
    }
    return nullptr;
}

} // namespace

MeshLoadResult LoadFbxMesh(std::span<const uint8_t> file, std::string_view name, const ImageDecoder& decodeImage)
{
    MeshLoadResult result;

    ufbx_load_opts options = {};
    options.target_axes = ufbx_axes_right_handed_y_up;
    options.target_unit_meters = 1.0f;
    // Convert the vertices themselves rather than adding a root transform to every node.
    options.space_conversion = UFBX_SPACE_CONVERSION_MODIFY_GEOMETRY;
    // Lighting needs a normal at every corner: files without them get smooth ones.
    options.generate_missing_normals = true;
    ufbx_error error = {};
    const ScenePtr scene(ufbx_load_memory(file.data(), file.size(), &options, &error));
    if (!scene)
    {
        result.error = DescribeError(error);
        return result;
    }

    auto mesh = std::make_shared<Mesh>();
    mesh->name = name;

    // One vertex per triangle corner first; identical ones are merged below.
    std::vector<uint32_t> corners;
    const ufbx_texture* albedoTexture = nullptr;
    bool severalTextures = false;
    for (const ufbx_node* node : scene->nodes)
    {
        const ufbx_mesh* source = node->mesh;
        if (source == nullptr)
        {
            continue;
        }

        // A mirroring transform turns the faces inside out; reversing the corners keeps the
        // front faces counter-clockwise.
        const bool mirrored = ufbx_matrix_determinant(&node->geometry_to_world) < 0.0;
        // Normals go through the inverse transpose, which keeps them perpendicular to the
        // surface under non-uniform scale (and outward when mirrored).
        const ufbx_matrix normalToWorld = ufbx_matrix_for_normals(&node->geometry_to_world);
        corners.resize(source->max_face_triangles * 3);
        for (const ufbx_face face : source->faces)
        {
            const uint32_t triangleCount = ufbx_triangulate_face(corners.data(), corners.size(), source, face);
            for (uint32_t i = 0; i < triangleCount * 3; ++i)
            {
                const uint32_t k = i % 3; // corner of its triangle
                const uint32_t corner = corners[mirrored ? i - k + (2 - k) : i];
                const ufbx_vec3 position = ufbx_transform_position(
                    &node->geometry_to_world, ufbx_get_vertex_vec3(&source->vertex_position, corner));

                MeshVertex vertex;
                vertex.position = { static_cast<float>(position.x), static_cast<float>(position.y),
                                    static_cast<float>(position.z) };
                if (source->vertex_uv.exists)
                {
                    const ufbx_vec2 uv = ufbx_get_vertex_vec2(&source->vertex_uv, corner);
                    vertex.u = static_cast<float>(uv.x);
                    vertex.v = 1.0f - static_cast<float>(uv.y); // FBX counts v up from the bottom row
                }
                if (source->vertex_normal.exists)
                {
                    const ufbx_vec3 normal = ufbx_vec3_normalize(ufbx_transform_direction(
                        &normalToWorld, ufbx_get_vertex_vec3(&source->vertex_normal, corner)));
                    vertex.normal = { static_cast<float>(normal.x), static_cast<float>(normal.y),
                                      static_cast<float>(normal.z) };
                }
                mesh->vertices.push_back(vertex);
            }
        }

        for (const ufbx_material* material : node->materials)
        {
            const ufbx_texture* texture = material != nullptr ? FindAlbedoTexture(*material) : nullptr;
            if (texture == nullptr)
            {
                continue;
            }
            if (albedoTexture == nullptr)
            {
                albedoTexture = texture;
            }
            else if (texture != albedoTexture)
            {
                severalTextures = true;
            }
        }
    }
    if (mesh->vertices.empty())
    {
        result.error = "the file has no mesh with faces";
        return result;
    }

    // Merge identical corners into shared vertices.
    mesh->indices.resize(mesh->vertices.size());
    ufbx_vertex_stream stream = { mesh->vertices.data(), mesh->vertices.size(), sizeof(MeshVertex) };
    const size_t vertexCount =
        ufbx_generate_indices(&stream, 1, mesh->indices.data(), mesh->indices.size(), nullptr, &error);
    if (error.type != UFBX_ERROR_NONE)
    {
        result.error = DescribeError(error);
        return result;
    }
    mesh->vertices.resize(vertexCount);

    if (albedoTexture != nullptr)
    {
        const ufbx_string& path =
            albedoTexture->relative_filename.length > 0 ? albedoTexture->relative_filename : albedoTexture->filename;
        std::string textureName = GetFileName(path);
        if (textureName.empty())
        {
            textureName = std::string(name) + " texture";
        }

        if (albedoTexture->content.size == 0)
        {
            result.warnings.push_back(
                std::format("texture '{}' is not embedded in the file; the mesh has no texture", textureName));
        }
        else if (decodeImage)
        {
            const auto* bytes = static_cast<const uint8_t*>(albedoTexture->content.data);
            mesh->albedo = decodeImage(textureName, { bytes, albedoTexture->content.size });
            if (!mesh->albedo)
            {
                result.warnings.push_back(
                    std::format("cannot decode the embedded texture '{}'; the mesh has no texture", textureName));
            }
        }
        if (severalTextures)
        {
            result.warnings.push_back(
                std::format("the materials use several textures; the whole mesh is drawn with '{}'", textureName));
        }
    }

    mesh->sourceFile.assign(file.begin(), file.end());
    result.mesh = std::move(mesh);
    return result;
}

} // namespace particles
