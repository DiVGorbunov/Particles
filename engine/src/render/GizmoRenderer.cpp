#include "render/GizmoRenderer.h"

#include "particles/core/Math.h"
#include "particles/rhi/CommandList.h"
#include "particles/rhi/Device.h"
#include "particles/scene/TranslateGizmo.h"
#include "render/FrameConstants.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace particles {

namespace {

constexpr uint32_t kMaxVertices = 1536;
constexpr int kSegments = 16; // around the shafts and cones

// sRGB colors, written straight into the (sRGB-encoded) swapchain.
constexpr Color kAxisColors[] = {
    { 0.93f, 0.27f, 0.27f, 1.0f }, // X
    { 0.38f, 0.85f, 0.25f, 1.0f }, // Y
    { 0.25f, 0.52f, 1.0f, 1.0f },  // Z
};
constexpr Color kHighlightColor = { 1.0f, 0.84f, 0.2f, 1.0f };
constexpr float kPlaneAlpha = 0.4f;
constexpr float kPlaneHighlightAlpha = 0.75f;
constexpr float kDimmedAlpha = 0.25f; // the handles not being dragged

constexpr const char* kVertexShaderSource = "#version 300 es\n" PARTICLES_GLSL_FRAME_CONSTANTS R"(
layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec4 aColor;

out vec4 vColor;

void main()
{
    vColor = aColor;
    gl_Position = uProjection * (uView * vec4(aPosition, 1.0));
}
)";

constexpr const char* kPixelShaderSource = R"(#version 300 es
precision mediump float;

in vec4 vColor;
out vec4 outColor;

void main()
{
    outColor = vColor;
}
)";

struct GizmoVertex
{
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    uint32_t color = 0; // RGBA8
};

Float3 Normalized(const Float3& v)
{
    const float length = Length(v);
    return length > 1e-12f ? v * (1.0f / length) : Float3{};
}

// Builds the triangles of the gizmo, front faces counter-clockwise, with a simple light from
// the camera baked into the vertex colors so the shafts and cones read as round.
class GizmoMeshBuilder
{
public:
    GizmoMeshBuilder(std::vector<GizmoVertex>& vertices, const Float3& cameraPosition)
        : m_vertices(vertices)
        , m_cameraPosition(cameraPosition)
    {
    }

    void Triangle(const Float3& a, const Float3& b, const Float3& c, const Float3& normalA, const Float3& normalB,
                  const Float3& normalC, const Color& color)
    {
        Add(a, normalA, color);
        Add(b, normalB, color);
        Add(c, normalC, color);
    }

    // A round arrow along `axis` from `origin`: a shaft, then a cone up to `length`.
    void Arrow(const Float3& origin, const Float3& axis, float length, const Color& color)
    {
        Float3 u;
        Float3 v;
        MakeBasis(axis, u, v);
        const float shaftRadius = GizmoShape::kShaftRadius * length;
        const float coneRadius = GizmoShape::kConeRadius * length;
        const float coneStart = (1.0f - GizmoShape::kConeLength) * length;
        const Float3 tip = origin + axis * length;
        const Float3 coneBase = origin + axis * coneStart;
        // The cone's side normals lean towards the tip by its slope.
        const float slope = coneRadius / (GizmoShape::kConeLength * length);

        for (int i = 0; i < kSegments; ++i)
        {
            const Float3 r0 = Radial(u, v, i);
            const Float3 r1 = Radial(u, v, i + 1);

            // Shaft side (u x v = axis, so going from r0 to r1 runs counter-clockwise seen from
            // the tip; seen from outside, bottom-left, bottom-right, top-right).
            const Float3 b0 = origin + r0 * shaftRadius;
            const Float3 b1 = origin + r1 * shaftRadius;
            const Float3 t0 = coneBase + r0 * shaftRadius;
            const Float3 t1 = coneBase + r1 * shaftRadius;
            Triangle(b0, b1, t1, r0, r1, r1, color);
            Triangle(b0, t1, t0, r0, r1, r0, color);

            // Cone side and its base, facing back along the axis.
            const Float3 c0 = coneBase + r0 * coneRadius;
            const Float3 c1 = coneBase + r1 * coneRadius;
            const Float3 n0 = Normalized(r0 + axis * slope);
            const Float3 n1 = Normalized(r1 + axis * slope);
            Triangle(c0, c1, tip, n0, n1, Normalized(n0 + n1), color);
            Triangle(coneBase, c1, c0, -axis, -axis, -axis, color);
        }
    }

    // A flat square in the plane of `first` and `second`, seen from both sides.
    void Square(const Float3& origin, const Float3& first, const Float3& second, float start, float end,
                const Color& color)
    {
        const Float3 p00 = origin + first * start + second * start;
        const Float3 p10 = origin + first * end + second * start;
        const Float3 p11 = origin + first * end + second * end;
        const Float3 p01 = origin + first * start + second * end;
        const Float3 normal = Cross(first, second);
        Triangle(p00, p10, p11, normal, normal, normal, color);
        Triangle(p00, p11, p01, normal, normal, normal, color);
        Triangle(p00, p11, p10, -normal, -normal, -normal, color);
        Triangle(p00, p01, p11, -normal, -normal, -normal, color);
    }

private:
    static void MakeBasis(const Float3& axis, Float3& u, Float3& v)
    {
        const Float3 helper = std::abs(axis.y) < 0.9f ? Float3{ 0.0f, 1.0f, 0.0f } : Float3{ 1.0f, 0.0f, 0.0f };
        u = Normalized(Cross(helper, axis));
        v = Cross(axis, u); // u x v = axis
    }

    static Float3 Radial(const Float3& u, const Float3& v, int segment)
    {
        const float angle = 2.0f * kPi * static_cast<float>(segment) / static_cast<float>(kSegments);
        return u * std::cos(angle) + v * std::sin(angle);
    }

    void Add(const Float3& position, const Float3& normal, const Color& color)
    {
        // Lit from the camera, with a floor so the sides turned away stay readable.
        const float facing = std::max(Dot(normal, Normalized(m_cameraPosition - position)), 0.0f);
        const float shade = 0.55f + 0.45f * facing;
        const Color shaded = { color.r * shade, color.g * shade, color.b * shade, color.a };
        m_vertices.push_back({ position.x, position.y, position.z, PackRGBA8(shaded) });
    }

    std::vector<GizmoVertex>& m_vertices;
    Float3 m_cameraPosition;
};

} // namespace

GizmoRenderer::~GizmoRenderer()
{
    Shutdown();
}

bool GizmoRenderer::Init(rhi::IDevice& device)
{
    m_device = &device;

    m_vertices = device.CreateBuffer({
        .usage = rhi::BufferUsage::Vertex,
        .memory = rhi::BufferMemory::Dynamic,
        .size = kMaxVertices * static_cast<uint32_t>(sizeof(GizmoVertex)),
        .debugName = "GizmoVertices",
    });
    m_vertexShader = device.CreateShader({
        .stage = rhi::ShaderStage::Vertex,
        .source = kVertexShaderSource,
        .debugName = "GizmoVS",
    });
    m_pixelShader = device.CreateShader({
        .stage = rhi::ShaderStage::Pixel,
        .source = kPixelShaderSource,
        .debugName = "GizmoPS",
    });
    if (!m_vertices || !m_vertexShader || !m_pixelShader)
    {
        Shutdown();
        return false;
    }

    constexpr rhi::VertexBufferLayout vertexBuffers[] = {
        { .slot = 0, .stride = sizeof(GizmoVertex), .stepRate = rhi::VertexStepRate::PerVertex },
    };
    constexpr rhi::VertexAttribute vertexAttributes[] = {
        { .location = 0, .format = rhi::Format::RGB32Float, .bufferSlot = 0, .offset = offsetof(GizmoVertex, x) },
        { .location = 1, .format = rhi::Format::RGBA8Unorm, .bufferSlot = 0, .offset = offsetof(GizmoVertex, color) },
    };
    constexpr rhi::UniformBufferBinding uniformBuffers[] = {
        { .name = "FrameConstants", .slot = kFrameConstantsSlot },
    };

    rhi::PipelineDesc pipeline;
    pipeline.vertexShader = m_vertexShader;
    pipeline.pixelShader = m_pixelShader;
    pipeline.vertexBuffers = vertexBuffers;
    pipeline.vertexAttributes = vertexAttributes;
    pipeline.uniformBuffers = uniformBuffers;
    pipeline.topology = rhi::PrimitiveTopology::TriangleList;
    pipeline.rasterizer = { .cullMode = rhi::CullMode::Back };
    pipeline.depthStencil = { .depthTestEnable = true, .depthWriteEnable = true,
                              .depthCompare = rhi::CompareOp::LessEqual };
    pipeline.blend = rhi::BlendState::AlphaBlend();
    pipeline.colorFormat = device.GetSwapchainColorFormat();
    pipeline.depthFormat = device.GetSwapchainDepthFormat();
    pipeline.debugName = "Gizmo";

    m_pipeline = device.CreatePipeline(pipeline);
    if (!m_pipeline)
    {
        Shutdown();
        return false;
    }
    return true;
}

void GizmoRenderer::Shutdown()
{
    if (m_device == nullptr)
    {
        return;
    }

    m_device->Destroy(m_pipeline);
    m_device->Destroy(m_vertexShader);
    m_device->Destroy(m_pixelShader);
    m_device->Destroy(m_vertices);

    m_pipeline = {};
    m_vertexShader = {};
    m_pixelShader = {};
    m_vertices = {};
    m_device = nullptr;
}

void GizmoRenderer::Draw(rhi::ICommandList& commands, rhi::BufferHandle frameConstants, const TranslateGizmo& gizmo,
                         const GizmoView& view)
{
    m_drawn = false;
    if (!m_pipeline || !gizmo.visible)
    {
        return;
    }

    const float length = GetGizmoLength(gizmo, view);
    const auto handleAlpha = [&](GizmoHandle handle) {
        const float alpha = GetGizmoHandleVisibility(gizmo, view, handle);
        const bool dimmed = gizmo.active != GizmoHandle::None && gizmo.active != handle;
        return dimmed ? alpha * kDimmedAlpha : alpha;
    };
    const auto isHighlighted = [&](GizmoHandle handle) {
        return gizmo.active == handle || (gizmo.active == GizmoHandle::None && gizmo.hovered == handle);
    };

    std::vector<GizmoVertex> vertices;
    vertices.reserve(kMaxVertices);
    GizmoMeshBuilder builder(vertices, view.cameraPosition);

    // Arrows first, writing depth so they hide each other; the see-through squares after them.
    constexpr GizmoHandle kAxes[] = { GizmoHandle::AxisX, GizmoHandle::AxisY, GizmoHandle::AxisZ };
    for (int i = 0; i < 3; ++i)
    {
        const float alpha = handleAlpha(kAxes[i]);
        if (alpha <= 0.01f)
        {
            continue;
        }
        Color color = isHighlighted(kAxes[i]) ? kHighlightColor : kAxisColors[i];
        color.a = alpha;
        builder.Arrow(gizmo.position, GetGizmoHandleAxis(kAxes[i]), length, color);
    }

    // Each square takes the color of the axis it does not move along (its normal), as in most
    // 3D editors.
    struct Plane
    {
        GizmoHandle handle;
        int first;
        int second;
        int normal;
    };
    constexpr Plane kPlanes[] = {
        { GizmoHandle::PlaneXY, 0, 1, 2 },
        { GizmoHandle::PlaneYZ, 1, 2, 0 },
        { GizmoHandle::PlaneZX, 2, 0, 1 },
    };
    for (const Plane& plane : kPlanes)
    {
        const float visibility = handleAlpha(plane.handle);
        if (visibility <= 0.01f)
        {
            continue;
        }
        const bool highlighted = isHighlighted(plane.handle);
        Color color = highlighted ? kHighlightColor : kAxisColors[plane.normal];
        color.a = visibility * (highlighted ? kPlaneHighlightAlpha : kPlaneAlpha);
        builder.Square(gizmo.position, GetGizmoHandleAxis(kAxes[plane.first]), GetGizmoHandleAxis(kAxes[plane.second]),
                       GizmoShape::kPlaneStart * length, GizmoShape::kPlaneEnd * length, color);
    }

    if (vertices.empty())
    {
        return;
    }
    const auto vertexCount = static_cast<uint32_t>(std::min<size_t>(vertices.size(), kMaxVertices));
    m_device->UpdateBuffer(m_vertices, 0, vertices.data(), vertexCount * static_cast<uint32_t>(sizeof(GizmoVertex)));

    commands.BeginRenderPass({
        .colorTargets = {}, // the swapchain
        .colorLoadOp = rhi::LoadOp::Load,
        .depthLoadOp = rhi::LoadOp::Clear,
        .debugName = "Gizmo",
    });
    commands.SetPipeline(m_pipeline);
    commands.SetVertexBuffer(0, m_vertices);
    commands.SetUniformBuffer(kFrameConstantsSlot, frameConstants, 0, sizeof(FrameConstants));
    commands.Draw(vertexCount);
    commands.EndRenderPass();
    m_drawn = true;
}

} // namespace particles
