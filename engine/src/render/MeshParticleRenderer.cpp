#include "render/MeshParticleRenderer.h"

#include "particles/core/Random.h"
#include "particles/simulation/ParticleSystemInstance.h"

#include <algorithm>
#include <cmath>
#include <functional>

namespace particles {

namespace {

// Per-particle random streams of the spin axis (see ParticleRandom).
constexpr uint32_t kSpinAxisHeightStream = 0x4D534801;
constexpr uint32_t kSpinAxisAngleStream = 0x4D534802;

constexpr Float3 kMeshUp = { 0.0f, 1.0f, 0.0f };

Float3 Normalize(const Float3& v)
{
    const float length = Length(v);
    return length > 0.0f ? v * (1.0f / length) : Float3{};
}

// The rotation of a matrix whose columns are orthogonal and of equal length (a scene placement).
Quat GetRotation(const Matrix4x4& matrix)
{
    const Float3 x = Normalize(matrix.GetColumn(0));
    const Float3 y = Normalize(matrix.GetColumn(1));
    const Float3 z = Normalize(matrix.GetColumn(2));
    // Rotation matrix element (row, column) is column `column`'s component `row`.
    const float trace = x.x + y.y + z.z;
    Quat q;
    if (trace > 0.0f)
    {
        const float s = std::sqrt(trace + 1.0f) * 2.0f;
        q = { (y.z - z.y) / s, (z.x - x.z) / s, (x.y - y.x) / s, 0.25f * s };
    }
    else if (x.x > y.y && x.x > z.z)
    {
        const float s = std::sqrt(1.0f + x.x - y.y - z.z) * 2.0f;
        q = { 0.25f * s, (y.x + x.y) / s, (z.x + x.z) / s, (y.z - z.y) / s };
    }
    else if (y.y > z.z)
    {
        const float s = std::sqrt(1.0f + y.y - x.x - z.z) * 2.0f;
        q = { (y.x + x.y) / s, 0.25f * s, (z.y + y.z) / s, (z.x - x.z) / s };
    }
    else
    {
        const float s = std::sqrt(1.0f + z.z - x.x - y.y) * 2.0f;
        q = { (z.x + x.z) / s, (z.y + y.z) / s, 0.25f * s, (x.y - y.x) / s };
    }
    return q.Normalized();
}

// The shortest rotation that turns the unit vector `from` to the direction of `to`; none if
// `to` has no direction.
Quat RotationBetween(const Float3& from, const Float3& to)
{
    const float length = Length(to);
    if (length < 1e-6f)
    {
        return {};
    }
    const Float3 direction = to * (1.0f / length);
    const float cosine = Dot(from, direction);
    if (cosine < -0.9999f)
    {
        // Opposite directions: half a turn about any axis across `from`.
        Float3 axis = Cross(from, { 1.0f, 0.0f, 0.0f });
        if (Length(axis) < 1e-3f)
        {
            axis = Cross(from, { 0.0f, 0.0f, 1.0f });
        }
        return Quat::FromAxisAngle(Normalize(axis), kPi);
    }
    const Float3 axis = Cross(from, direction);
    return Quat{ axis.x, axis.y, axis.z, 1.0f + cosine }.Normalized();
}

// The axis a particle's rotation turns its mesh about, in mesh space.
Float3 GetSpinAxis(MeshSpinAxis spinAxis, uint32_t seed)
{
    switch (spinAxis)
    {
    case MeshSpinAxis::X: return { 1.0f, 0.0f, 0.0f };
    case MeshSpinAxis::Y: return { 0.0f, 1.0f, 0.0f };
    case MeshSpinAxis::Z: return { 0.0f, 0.0f, 1.0f };
    case MeshSpinAxis::Random: break;
    }
    // Uniform over the sphere: uniform height, uniform angle around.
    const float height = ParticleRandom(seed, kSpinAxisHeightStream) * 2.0f - 1.0f;
    const float angle = ParticleRandom(seed, kSpinAxisAngleStream) * 2.0f * kPi;
    const float radius = std::sqrt(std::max(1.0f - height * height, 0.0f));
    return { radius * std::cos(angle), height, radius * std::sin(angle) };
}

} // namespace

MeshParticleRenderer::~MeshParticleRenderer()
{
    Shutdown();
}

bool MeshParticleRenderer::Init(rhi::IDevice& device, GpuAssetCache& assets)
{
    return m_drawer.Init(device, assets, "MeshParticles");
}

void MeshParticleRenderer::Shutdown()
{
    m_drawer.Shutdown();
    m_instances.clear();
}

void MeshParticleRenderer::BeginFrame(const Matrix4x4& view)
{
    m_view = view;
    m_drawer.BeginFrame();
}

uint32_t MeshParticleRenderer::Submit(const EmitterInstance& emitter, const Matrix4x4& systemToWorld,
                                      bool canExtendLastBatch)
{
    const ParticleData& particles = emitter.GetParticles();
    const EmitterAsset& asset = emitter.GetAsset();
    const auto* renderer = dynamic_cast<const MeshRendererDesc*>(asset.renderer.get());
    if (particles.count == 0 || renderer == nullptr)
    {
        return kNoBatch;
    }

    const ParticleSpace space = GetParticleSpace(asset, systemToWorld);
    // How the simulation space is turned in the world.
    const Quat spaceRotation = space.local ? GetRotation(space.toWorld) : Quat{};
    const bool alignToVelocity = renderer->alignment == MeshAlignment::Velocity;

    m_instances.clear();
    for (uint32_t i = 0; i < particles.count; ++i)
    {
        Float3 position = particles.position[i];
        float scale = particles.size[i];
        if (space.local)
        {
            position = space.toWorld.TransformPoint(position);
            scale *= space.scale;
        }

        Quat rotation;
        if (alignToVelocity)
        {
            const Float3 velocity =
                space.local ? space.toWorld.TransformVector(particles.velocity[i]) : particles.velocity[i];
            rotation = RotationBetween(kMeshUp, velocity) * Quat::FromAxisAngle(kMeshUp, particles.rotation[i]);
        }
        else
        {
            const Float3 axis = GetSpinAxis(renderer->spinAxis, particles.seed[i]);
            rotation = spaceRotation * Quat::FromAxisAngle(axis, particles.rotation[i]);
        }
        m_instances.push_back({ position, scale, rotation, PackRGBA8(particles.color[i]), renderer->intensity });
    }

    if (renderer->blendMode == BlendMode::AlphaBlend)
    {
        // The camera looks along -Z in view space: the farthest copy has the lowest view z.
        const auto viewDepth = [this](const MeshInstance& instance) {
            return m_view.TransformPoint(instance.position).z;
        };
        std::ranges::sort(m_instances, std::less{}, viewDepth);
    }

    return m_drawer.Add(renderer->mesh, renderer->texture, renderer->blendMode, renderer->lit, m_instances,
                        canExtendLastBatch);
}

void MeshParticleRenderer::Upload()
{
    m_drawer.Upload();
}

void MeshParticleRenderer::DrawBatch(rhi::ICommandList& commands, rhi::BufferHandle frameConstants, uint32_t batch,
                                     ParticlePass pass)
{
    if (pass != ParticlePass::Scene && pass != ParticlePass::ShadowDepth)
    {
        return;
    }
    m_drawer.DrawBatch(commands, frameConstants, batch, pass == ParticlePass::ShadowDepth);
}

} // namespace particles
