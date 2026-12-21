#include "render/GpuParticleRenderer.h"

#include "particles/core/Image.h"
#include "particles/core/Log.h"
#include "particles/rhi/CommandList.h"
#include "particles/rhi/Device.h"
#include "particles/simulation/GpuSimulation.h"
#include "particles/simulation/ParticleSystemInstance.h"
#include "render/FrameConstants.h"
#include "render/GpuAssetCache.h"
#include "render/Lighting.h"
#include "render/SceneTargets.h"
#include "render/SpriteCommon.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <initializer_list>
#include <span>
#include <string>

namespace particles {

namespace {

// Uniform block "GpuEmitterConstants" (std140): one emitter's settings for the passes that
// simulate and draw it.
struct GpuEmitterConstants
{
    Matrix4x4 emitterToWorld; // simulation space -> world (identity for World-space emitters)
    Matrix4x4 simulationToUvw[kMaxGpuVectorFields];
    Matrix4x4 fieldToSimulation[kMaxGpuVectorFields];
    float fieldParams[kMaxGpuVectorFields][4]; // x: intensity, y: velocity blend
    float fieldTile[kMaxGpuVectorFields][4];   // xyz: 1 on tiled axes
    float fieldSize[kMaxGpuVectorFields][4];   // xyz: cells per axis
    float accelerationDamping[4];              // xyz: acceleration, w: velocity damping of the step
    float timing[4];                           // x: step seconds, y: field count, zw: state texture size
    float spin[4];                             // x: on, y: min speed, z: max speed, w: random direction
    float stretch[4];                          // x: on, y: length per speed, z: max stretch, w: align to velocity
    float draw[4]; // x: size scale (simulation -> world), y: soft fade distance, z: intensity, w: distortion strength
    float flipbook0[4];                        // x: columns, y: frame count, zw: frame size in UV
    float flipbook1[4];                        // x: over lifetime, y: frames per second, z: loop, w: cycles
    float flipbook2[4];                        // x: blend frames
    float sizeLut[32];                         // size multiplier over life
    float spinLut[32];                         // spin multiplier over life
    float colorLut[32][4];                     // color multiplier over life
    float light[4];      // Light module: x: first light, y: lights, z: slots per light, w: radius per size
    float lightColor[4]; // rgb: linear color times intensity, w: times the particle color
};
static_assert(sizeof(GpuEmitterConstants) == 1696, "must match the std140 layout of GpuEmitterConstants");

constexpr uint32_t kLutSize = 32;
constexpr uint32_t kMaxStateWidth = 256;
constexpr uint32_t kConstantsSlot = 1;
constexpr uint32_t kMinSpawnCapacity = 256;

// Texture slots. Simulation: the state it reads and the vector fields. Draw: the state and the sprite.
constexpr uint32_t kPositionsSlot = 0;
constexpr uint32_t kVelocitiesSlot = 1;
constexpr uint32_t kAttributesSlot = 2;
constexpr uint32_t kColorsSlot = 3;
constexpr uint32_t kFirstFieldSlot = 3;
constexpr uint32_t kSpriteSlot = 4;

constexpr std::string_view kConstantsGlsl = R"(
layout(std140) uniform GpuEmitterConstants
{
    mat4 uEmitterToWorld;
    mat4 uSimulationToUvw[4];
    mat4 uFieldToSimulation[4];
    vec4 uFieldParams[4];
    vec4 uFieldTile[4];
    vec4 uFieldSize[4];
    vec4 uAccelerationDamping;
    vec4 uTiming;
    vec4 uSpin;
    vec4 uStretch;
    vec4 uDraw;
    vec4 uFlipbook0;
    vec4 uFlipbook1;
    vec4 uFlipbook2;
    vec4 uSizeLut[8];
    vec4 uSpinLut[8];
    vec4 uColorLut[32];
    vec4 uLight;
    vec4 uLightColor;
};

float Component(vec4 v, int i)
{
    return i == 0 ? v.x : (i == 1 ? v.y : (i == 2 ? v.z : v.w));
}

// The lookup tables hold 32 samples over life, at t = k / 31.
float SampleSizeLut(float t)
{
    float x = clamp(t, 0.0, 1.0) * 31.0;
    int i = min(int(x), 30);
    return mix(Component(uSizeLut[i >> 2], i & 3), Component(uSizeLut[(i + 1) >> 2], (i + 1) & 3), x - float(i));
}

float SampleSpinLut(float t)
{
    float x = clamp(t, 0.0, 1.0) * 31.0;
    int i = min(int(x), 30);
    return mix(Component(uSpinLut[i >> 2], i & 3), Component(uSpinLut[(i + 1) >> 2], (i + 1) & 3), x - float(i));
}

vec4 SampleColorLut(float t)
{
    float x = clamp(t, 0.0, 1.0) * 31.0;
    int i = min(int(x), 30);
    return mix(uColorLut[i], uColorLut[i + 1], x - float(i));
}

// The texel of a particle slot: rows of uTiming.z slots.
ivec2 SlotTexel(int slot)
{
    int width = int(uTiming.z);
    return ivec2(slot % width, slot / width);
}
)";

// Full-screen triangle; the pixel shader works per texel.
constexpr std::string_view kSimulateVertexShaderBody = R"(
void main()
{
    vec2 corner = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    gl_Position = vec4(corner * 2.0 - 1.0, 0.0, 1.0);
}
)";

// One step of every slot: the program of GpuSimulationDesc. Slot texel (x, y) is pixel (x, y).
constexpr std::string_view kSimulatePixelShaderBody = R"(
uniform sampler2D uPositions;  // xyz: position, w: age
uniform sampler2D uVelocities; // xyz: velocity, w: rotation
uniform sampler2D uAttributes; // x: lifetime, y: start size, z: seed
uniform sampler3D uField0;
uniform sampler3D uField1;
uniform sampler3D uField2;
uniform sampler3D uField3;

layout(location = 0) out vec4 outPosition;
layout(location = 1) out vec4 outVelocity;

// Same as ParticleRandom in Random.h.
float ParticleRandom(uint seed, uint stream)
{
    uint hash = seed ^ (stream * 0x9E3779B9u);
    hash ^= hash >> 16;
    hash *= 0x85EBCA6Bu;
    hash ^= hash >> 13;
    hash *= 0xC2B2AE35u;
    hash ^= hash >> 16;
    return float(hash >> 8) * (1.0 / 16777216.0);
}

// VectorFieldModule: inside the box, velocity = lerp(velocity + f * dt, f, blend).
vec3 ApplyField(sampler3D field, int index, vec3 position, vec3 velocity, float dt)
{
    vec3 uvw = (uSimulationToUvw[index] * vec4(position, 1.0)).xyz;
    vec3 tiled = uFieldTile[index].xyz;
    vec3 outside = vec3(lessThan(uvw, vec3(0.0))) + vec3(greaterThan(uvw, vec3(1.0)));
    if (dot(outside, vec3(1.0) - tiled) > 0.0)
    {
        return velocity; // past the end of a non-tiled axis
    }
    // Non-tiled axes stop at the outer cell centres; tiled ones wrap (the sampler repeats).
    vec3 halfCell = 0.5 / uFieldSize[index].xyz;
    uvw = mix(clamp(uvw, halfCell, vec3(1.0) - halfCell), uvw, tiled);
    vec3 force = mat3(uFieldToSimulation[index]) * texture(field, uvw).xyz * uFieldParams[index].x;
    return mix(velocity + force * dt, force, uFieldParams[index].y);
}

void main()
{
    ivec2 texel = ivec2(gl_FragCoord.xy);
    vec4 position = texelFetch(uPositions, texel, 0);
    vec4 velocity = texelFetch(uVelocities, texel, 0);
    vec4 attributes = texelFetch(uAttributes, texel, 0);

    float dt = uTiming.x;
    float lifetime = attributes.x;
    float age = position.w + dt;
    if (!(age < lifetime))
    {
        // Dead or never used: it stays dead until a spawn takes the slot.
        outPosition = vec4(position.xyz, age);
        outVelocity = velocity;
        return;
    }

    vec3 v = velocity.xyz + uAccelerationDamping.xyz * dt;
    int fieldCount = int(uTiming.y);
    if (fieldCount > 0) v = ApplyField(uField0, 0, position.xyz, v, dt);
    if (fieldCount > 1) v = ApplyField(uField1, 1, position.xyz, v, dt);
    if (fieldCount > 2) v = ApplyField(uField2, 2, position.xyz, v, dt);
    if (fieldCount > 3) v = ApplyField(uField3, 3, position.xyz, v, dt);
    v *= uAccelerationDamping.w;

    float rotation = velocity.w;
    if (uSpin.x > 0.5)
    {
        // The streams of RotationOverLifeModule.
        uint seed = uint(attributes.z);
        float speed = mix(uSpin.y, uSpin.z, ParticleRandom(seed, 0x524F5401u));
        if (uSpin.w > 0.5 && ParticleRandom(seed, 0x524F5402u) < 0.5)
        {
            speed = -speed;
        }
        rotation += speed * SampleSpinLut(age / lifetime) * dt;
    }

    outPosition = vec4(position.xyz + v * dt, age);
    outVelocity = vec4(v, rotation);
}
)";

// One point per newborn, on the texel of its slot. Newborns are written with age -dt into the
// state the simulation pass reads next, so that pass gives them their first step exactly as
// the CPU does: age 0, velocity updated, position moved.
constexpr std::string_view kSpawnVertexShaderBody = R"(
layout(location = 0) in vec4 aSlotPosition;     // x: slot, yzw: position
layout(location = 1) in vec4 aVelocityRotation; // xyz: velocity, w: rotation
layout(location = 2) in vec4 aAttributes;       // x: lifetime, y: size, z: seed
layout(location = 3) in vec4 aColor;

flat out vec4 vPosition;
flat out vec4 vVelocity;
flat out vec4 vAttributes;
flat out vec4 vColor;

void main()
{
    vPosition = vec4(aSlotPosition.yzw, -uTiming.x);
    vVelocity = aVelocityRotation;
    vAttributes = vec4(aAttributes.xyz, 0.0);
    vColor = aColor;

    // Texture row 0 is the bottom of clip space in GL.
    ivec2 texel = SlotTexel(int(aSlotPosition.x + 0.5));
    gl_Position = vec4((vec2(texel) + 0.5) / uTiming.zw * 2.0 - 1.0, 0.0, 1.0);
    gl_PointSize = 1.0;
}
)";

constexpr std::string_view kSpawnPixelShaderBody = R"(
flat in vec4 vPosition;
flat in vec4 vVelocity;
flat in vec4 vAttributes;
flat in vec4 vColor;

layout(location = 0) out vec4 outPosition;
layout(location = 1) out vec4 outVelocity;
layout(location = 2) out vec4 outAttributes;
layout(location = 3) out vec4 outColor;

void main()
{
    outPosition = vPosition;
    outVelocity = vVelocity;
    outAttributes = vAttributes;
    outColor = vColor;
}
)";

// One instance per used slot: the particle is read from the state textures.
constexpr std::string_view kDrawVertexShaderBody = R"(
uniform sampler2D uPositions;
uniform sampler2D uVelocities;
uniform sampler2D uAttributes;
uniform sampler2D uColors;

layout(location = 0) in vec2 aCorner; // quad corner, -0.5..0.5

out vec2 vTexCoord;
out vec3 vNextFrame;
out vec4 vColor;
out vec4 vParams;     // x: soft fade distance
out vec4 vDistortion; // see DistortionFrame
out vec3 vWorldPosition;
out vec3 vWorldNormal;
out vec4 vShadowSphere;

// Same as GetFrameSample in SpriteCommon.h: x: the flipbook frame, y: the next one, z: its share.
vec3 SampleFrames(float age, float lifetime)
{
    float frameCount = uFlipbook0.y;
    if (frameCount <= 1.0)
    {
        return vec3(0.0);
    }
    float position;
    if (uFlipbook1.x > 0.5)
    {
        float progress = clamp(age / lifetime, 0.0, 1.0);
        float frames = max(uFlipbook1.w, 0.0) * frameCount;
        position = min(progress * frames, max(frames - 1.0, 0.0));
    }
    else
    {
        position = max(age * uFlipbook1.y, 0.0);
        position = uFlipbook1.z > 0.5 ? position : min(position, frameCount - 1.0);
    }
    float whole = floor(position);
    float frame = mod(whole, frameCount);
    return uFlipbook2.x > 0.5 ? vec3(frame, mod(frame + 1.0, frameCount), position - whole) : vec3(frame, frame, 0.0);
}

// Top-left UV of a flipbook frame.
vec2 FrameOrigin(float frame)
{
    int columns = max(int(uFlipbook0.x), 1);
    int index = int(frame + 0.5);
    return vec2(float(index % columns), float(index / columns)) * uFlipbook0.zw;
}

void main()
{
    ivec2 texel = SlotTexel(gl_InstanceID);
    vec4 position = texelFetch(uPositions, texel, 0);
    vec4 attributes = texelFetch(uAttributes, texel, 0);
    float age = position.w;
    float lifetime = attributes.x;
    if (!(age < lifetime))
    {
        // A free slot: outside clip space, so nothing is drawn.
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
        vTexCoord = vec2(0.0);
        vNextFrame = vec3(0.0);
        vColor = vec4(0.0);
        vParams = vec4(0.0);
        vDistortion = vec4(0.0);
        vWorldPosition = vec3(0.0);
        vWorldNormal = vec3(0.0, 0.0, 1.0);
        vShadowSphere = vec4(0.0);
        return;
    }
    vec4 velocity = texelFetch(uVelocities, texel, 0);
    float t = age / lifetime;

    float size = attributes.y * SampleSizeLut(t);
    // Colors as the editor shows them, to linear (a power curve: the product converts as a whole).
    vec4 color = texelFetch(uColors, texel, 0) * SampleColorLut(t);
    vColor = vec4(SrgbToLinear(color.rgb) * uDraw.z, color.a);
    vParams = vec4(uDraw.y, 0.0, 0.0, 0.0);

    bool alignToVelocity = uStretch.w > 0.5;
    float stretch = 1.0;
    if (alignToVelocity && uStretch.x > 0.5 && size > 0.0)
    {
        stretch = min((size + length(velocity.xyz) * uStretch.y) / size, uStretch.z);
    }
    vec3 worldPosition = (uEmitterToWorld * vec4(position.xyz, 1.0)).xyz;
    vec3 worldVelocity = alignToVelocity ? mat3(uEmitterToWorld) * velocity.xyz : vec3(0.0);
    float rotation = alignToVelocity ? 0.0 : velocity.w;

    vec3 frames = SampleFrames(age, lifetime);
    // Corner +y is the top of the sprite; texture rows go top to bottom.
    vec2 inFrame = vec2(aCorner.x + 0.5, 0.5 - aCorner.y) * uFlipbook0.zw;
    vTexCoord = FrameOrigin(frames.x) + inFrame;
    vNextFrame = vec3(FrameOrigin(frames.y) + inFrame, frames.z);

    Billboard billboard = MakeBillboard(worldPosition, worldVelocity, stretch, rotation, size * uDraw.x, aCorner);
    gl_Position = billboard.clipPosition;
    vWorldPosition = billboard.worldPosition;
    vWorldNormal = billboard.worldNormal;
    vShadowSphere = billboard.shadowSphere;
    vDistortion = DistortionFrame(worldPosition, billboard.screenAxisX, size * uDraw.x, uDraw.w);
}
)";

// Light module: two points per light, into the light texture (kMaxGpuParticleLights x 2, see
// render/Lighting.h): row 0 the position and radius, row 1 the color. Light k of an emitter is
// its slot k * slotsPerLight; a free slot writes radius 0 (no light).
constexpr std::string_view kLightVertexShaderBody = R"(
uniform sampler2D uPositions;
uniform sampler2D uAttributes;
uniform sampler2D uColors;

flat out vec4 vValue;

void main()
{
    int light = gl_VertexID >> 1;
    int row = gl_VertexID & 1;
    ivec2 texel = SlotTexel(int(float(light) * uLight.z));
    vec4 position = texelFetch(uPositions, texel, 0);
    vec4 attributes = texelFetch(uAttributes, texel, 0);
    float age = position.w;
    float lifetime = attributes.x;
    vec4 value = vec4(0.0);
    if (age < lifetime)
    {
        float t = age / lifetime;
        if (row == 0)
        {
            vec3 worldPosition = (uEmitterToWorld * vec4(position.xyz, 1.0)).xyz;
            value = vec4(worldPosition, attributes.y * SampleSizeLut(t) * uDraw.x * uLight.w);
        }
        else
        {
            vec4 color = uLightColor.w > 0.5 ? texelFetch(uColors, texel, 0) * SampleColorLut(t) : vec4(1.0);
            value = vec4(SrgbToLinear(color.rgb) * color.a * uLightColor.rgb, 0.0);
        }
    }
    vValue = value;

    // Texture row 0 is the bottom of clip space in GL.
    vec2 target = vec2(uLight.x + float(light), float(row)) + 0.5;
    gl_Position = vec4(target / vec2(32.0, 2.0) * 2.0 - 1.0, 0.0, 1.0); // kMaxGpuParticleLights x 2
    gl_PointSize = 1.0;
}
)";

static_assert(kMaxGpuParticleLights == 32, "the light vertex shader places lights in a texture 32 wide");

constexpr std::string_view kLightPixelShaderBody = R"(
flat in vec4 vValue;

out vec4 outValue;

void main()
{
    outValue = vValue;
}
)";

// State textures hold exact floats: everything that reads or writes them runs at high precision.
constexpr std::string_view kHighPrecision = R"(
precision highp float;
precision highp int;
precision highp sampler2D;
precision highp sampler3D;
)";

constexpr float kQuadCorners[] = {
    -0.5f, -0.5f,
     0.5f, -0.5f,
     0.5f,  0.5f,
    -0.5f,  0.5f,
};
constexpr uint16_t kQuadIndices[] = { 0, 1, 2, 0, 2, 3 };

void Set4(float (&out)[4], float x, float y, float z, float w)
{
    out[0] = x;
    out[1] = y;
    out[2] = z;
    out[3] = w;
}

float Flag(bool value)
{
    return value ? 1.0f : 0.0f;
}

} // namespace

struct GpuParticleRenderer::Storage
{
    uint64_t id = 0;
    uint64_t step = 0; // the last step simulated
    uint32_t width = 0;
    uint32_t height = 0;

    // Positions and velocities: `current` holds the latest step, the other one the step before.
    std::array<rhi::TextureHandle, 2> positions{};
    std::array<rhi::TextureHandle, 2> velocities{};
    rhi::TextureHandle attributes;
    rhi::TextureHandle colors;
    uint32_t current = 0;
    bool cleared = false;

    rhi::BufferHandle constantsBuffer;
    rhi::BufferHandle spawnBuffer;
    uint32_t spawnCapacity = 0;

    // This frame.
    bool submitted = false;
    uint32_t batch = kNoBatch;
    uint32_t lightCount = 0; // lights in the light texture
    const GpuEmitterState* state = nullptr; // the emitter outlives the frame
    GpuEmitterConstants constants{};
    std::array<rhi::TextureHandle, kMaxGpuVectorFields> fields{};
};

GpuParticleRenderer::GpuParticleRenderer() = default;

GpuParticleRenderer::~GpuParticleRenderer()
{
    Shutdown();
}

bool GpuParticleRenderer::Init(rhi::IDevice& device, GpuAssetCache& assets)
{
    m_device = &device;
    m_assets = &assets;

    const rhi::DeviceCaps& caps = device.GetCaps();
    m_supported = caps.floatRenderTargets && caps.maxColorTargets >= 4 && caps.maxTexture3DSize > 0;
    if (!m_supported)
    {
        // Not an error: CPU emitters still draw. GPU emitters report it when they are submitted.
        return true;
    }

    m_quadVertices = device.CreateBuffer({
        .usage = rhi::BufferUsage::Vertex,
        .memory = rhi::BufferMemory::Static,
        .size = sizeof(kQuadCorners),
        .initialData = kQuadCorners,
        .debugName = "GpuSpriteQuadVertices",
    });
    m_quadIndices = device.CreateBuffer({
        .usage = rhi::BufferUsage::Index,
        .memory = rhi::BufferMemory::Static,
        .size = sizeof(kQuadIndices),
        .initialData = kQuadIndices,
        .debugName = "GpuSpriteQuadIndices",
    });
    const std::vector<uint8_t> defaultSprite = BuildDefaultSprite();
    m_defaultTexture = device.CreateTexture({
        .width = kDefaultSpriteSize,
        .height = kDefaultSpriteSize,
        .format = rhi::Format::RGBA8Unorm,
        .initialData = defaultSprite.data(),
        .generateMips = true,
        .debugName = "GpuSpriteDefaultTexture",
    });
    const std::vector<uint8_t> defaultDistortion = BuildDefaultDistortionSprite();
    m_defaultDistortionTexture = device.CreateTexture({
        .width = kDefaultDistortionSize,
        .height = kDefaultDistortionSize,
        .format = rhi::Format::RGBA8Unorm,
        .initialData = defaultDistortion.data(),
        .generateMips = true,
        .debugName = "GpuSpriteDefaultDistortionTexture",
    });
    const float noField[4] = {};
    m_emptyField = device.CreateTexture({
        .dimension = rhi::TextureDimension::Texture3D,
        .width = 1,
        .height = 1,
        .depth = 1,
        .format = rhi::Format::RGBA16Float,
        .initialData = noField,
        .debugName = "GpuEmptyVectorField",
    });

    const auto createShader = [&](rhi::ShaderStage stage, const std::string& source, std::string_view name) {
        return device.CreateShader({ .stage = stage, .source = source, .debugName = name });
    };
    m_simulateVertexShader = createShader(rhi::ShaderStage::Vertex, JoinGlsl({ kSimulateVertexShaderBody }),
                                          "GpuSimulateVS");
    m_simulatePixelShader = createShader(rhi::ShaderStage::Pixel,
                                         JoinGlsl({ kHighPrecision, kConstantsGlsl, kSimulatePixelShaderBody }),
                                         "GpuSimulatePS");
    m_spawnVertexShader = createShader(rhi::ShaderStage::Vertex,
                                       JoinGlsl({ kHighPrecision, kConstantsGlsl, kSpawnVertexShaderBody }),
                                       "GpuSpawnVS");
    m_spawnPixelShader = createShader(rhi::ShaderStage::Pixel, JoinGlsl({ kHighPrecision, kSpawnPixelShaderBody }),
                                      "GpuSpawnPS");
    m_drawVertexShader = createShader(rhi::ShaderStage::Vertex,
                                      JoinGlsl({ kHighPrecision, PARTICLES_GLSL_FRAME_CONSTANTS, PARTICLES_GLSL_COLOR,
                                                 kConstantsGlsl, kBillboardGlsl, kDrawVertexShaderBody }),
                                      "GpuSpriteVS");
    bool drawShadersCreated = true;
    for (size_t i = 0; i < kPixelShaderVariantCount; ++i)
    {
        const auto variant = static_cast<PixelShaderVariant>(i);
        for (const bool lit : { false, true })
        {
            if (lit && !CanBeLit(variant))
            {
                continue;
            }
            m_drawPixelShaders[i][lit] =
                createShader(rhi::ShaderStage::Pixel, MakePixelShaderSource(kSpritePixelShaderBody, variant, lit),
                             lit ? "GpuSpriteLitPS" : "GpuSpritePS");
            drawShadersCreated = drawShadersCreated && static_cast<bool>(m_drawPixelShaders[i][lit]);
        }
    }
    m_lightVertexShader = createShader(rhi::ShaderStage::Vertex,
                                       JoinGlsl({ kHighPrecision, PARTICLES_GLSL_COLOR, kConstantsGlsl,
                                                  kLightVertexShaderBody }),
                                       "GpuLightVS");
    m_lightPixelShader =
        createShader(rhi::ShaderStage::Pixel, JoinGlsl({ kHighPrecision, kLightPixelShaderBody }), "GpuLightPS");
    m_lightTexture = device.CreateTexture({
        .width = kMaxGpuParticleLights,
        .height = 2,
        .format = rhi::Format::RGBA32Float,
        .renderTarget = true,
        .debugName = "GpuParticleLights",
    });
    if (!m_quadVertices || !m_quadIndices || !m_defaultTexture || !m_defaultDistortionTexture || !m_emptyField ||
        !m_simulateVertexShader || !m_simulatePixelShader || !m_spawnVertexShader || !m_spawnPixelShader ||
        !m_drawVertexShader || !drawShadersCreated || !m_lightVertexShader || !m_lightPixelShader || !m_lightTexture)
    {
        Shutdown();
        return false;
    }

    constexpr rhi::UniformBufferBinding emitterConstants[] = {
        { .name = "GpuEmitterConstants", .slot = kConstantsSlot },
    };
    // State textures are read with texelFetch; 32-bit floats must not be filtered.
    constexpr rhi::SamplerState kStateSampler = { .filter = rhi::Filter::Nearest, .address = rhi::AddressMode::Clamp };
    constexpr rhi::SamplerState kFieldSampler = { .filter = rhi::Filter::Linear, .address = rhi::AddressMode::Repeat };

    // Simulation: a full-screen triangle into the next positions and velocities.
    {
        constexpr rhi::TextureBinding textures[] = {
            { .name = "uPositions", .slot = kPositionsSlot, .sampler = kStateSampler },
            { .name = "uVelocities", .slot = kVelocitiesSlot, .sampler = kStateSampler },
            { .name = "uAttributes", .slot = kAttributesSlot, .sampler = kStateSampler },
            { .name = "uField0", .slot = kFirstFieldSlot + 0, .sampler = kFieldSampler },
            { .name = "uField1", .slot = kFirstFieldSlot + 1, .sampler = kFieldSampler },
            { .name = "uField2", .slot = kFirstFieldSlot + 2, .sampler = kFieldSampler },
            { .name = "uField3", .slot = kFirstFieldSlot + 3, .sampler = kFieldSampler },
        };
        rhi::PipelineDesc pipeline;
        pipeline.vertexShader = m_simulateVertexShader;
        pipeline.pixelShader = m_simulatePixelShader;
        pipeline.uniformBuffers = emitterConstants;
        pipeline.textures = textures;
        pipeline.colorFormat = rhi::Format::RGBA32Float;
        pipeline.debugName = "GpuParticlesSimulate";
        m_simulatePipeline = device.CreatePipeline(pipeline);
    }

    // Spawn: one point per newborn into all four state textures.
    {
        constexpr rhi::VertexBufferLayout vertexBuffers[] = {
            { .slot = 0, .stride = sizeof(GpuParticleSpawn), .stepRate = rhi::VertexStepRate::PerVertex },
        };
        constexpr rhi::VertexAttribute vertexAttributes[] = {
            { .location = 0, .format = rhi::Format::RGBA32Float, .bufferSlot = 0, .offset = 0 },
            { .location = 1, .format = rhi::Format::RGBA32Float, .bufferSlot = 0, .offset = 16 },
            { .location = 2, .format = rhi::Format::RGBA32Float, .bufferSlot = 0, .offset = 32 },
            { .location = 3, .format = rhi::Format::RGBA32Float, .bufferSlot = 0, .offset = 48 },
        };
        static_assert(offsetof(GpuParticleSpawn, velocity) == 16 && offsetof(GpuParticleSpawn, lifetime) == 32 &&
                          offsetof(GpuParticleSpawn, color) == 48,
                      "the spawn vertex attributes read GpuParticleSpawn as four float4");
        rhi::PipelineDesc pipeline;
        pipeline.vertexShader = m_spawnVertexShader;
        pipeline.pixelShader = m_spawnPixelShader;
        pipeline.vertexBuffers = vertexBuffers;
        pipeline.vertexAttributes = vertexAttributes;
        pipeline.uniformBuffers = emitterConstants;
        pipeline.topology = rhi::PrimitiveTopology::PointList;
        pipeline.colorFormat = rhi::Format::RGBA32Float;
        pipeline.debugName = "GpuParticlesSpawn";
        m_spawnPipeline = device.CreatePipeline(pipeline);
    }

    // Lights: points into the light texture.
    {
        constexpr rhi::TextureBinding textures[] = {
            { .name = "uPositions", .slot = kPositionsSlot, .sampler = kStateSampler },
            { .name = "uAttributes", .slot = kAttributesSlot, .sampler = kStateSampler },
            { .name = "uColors", .slot = kColorsSlot, .sampler = kStateSampler },
        };
        rhi::PipelineDesc pipeline;
        pipeline.vertexShader = m_lightVertexShader;
        pipeline.pixelShader = m_lightPixelShader;
        pipeline.uniformBuffers = emitterConstants;
        pipeline.textures = textures;
        pipeline.topology = rhi::PrimitiveTopology::PointList;
        pipeline.colorFormat = rhi::Format::RGBA32Float;
        pipeline.debugName = "GpuParticleLights";
        m_lightPipeline = device.CreatePipeline(pipeline);
    }

    // Draw: like SpriteRenderer, one pipeline per blend mode and lighting, OIT and particle
    // shadows.
    bool drawPipelinesCreated = true;
    {
        constexpr rhi::VertexBufferLayout vertexBuffers[] = {
            { .slot = 0, .stride = 2 * sizeof(float), .stepRate = rhi::VertexStepRate::PerVertex },
        };
        constexpr rhi::VertexAttribute vertexAttributes[] = {
            { .location = 0, .format = rhi::Format::RG32Float, .bufferSlot = 0, .offset = 0 },
        };
        constexpr rhi::UniformBufferBinding uniformBuffers[] = {
            { .name = "FrameConstants", .slot = kFrameConstantsSlot },
            { .name = "GpuEmitterConstants", .slot = kConstantsSlot },
        };
        constexpr rhi::TextureBinding textures[] = {
            { .name = "uPositions", .slot = kPositionsSlot, .sampler = kStateSampler },
            { .name = "uVelocities", .slot = kVelocitiesSlot, .sampler = kStateSampler },
            { .name = "uAttributes", .slot = kAttributesSlot, .sampler = kStateSampler },
            { .name = "uColors", .slot = kColorsSlot, .sampler = kStateSampler },
            { .name = "uSprite", .slot = kSpriteSlot,
              .sampler = { .filter = rhi::Filter::Linear, .address = rhi::AddressMode::Clamp } },
        };
        rhi::PipelineDesc pipeline;
        pipeline.vertexShader = m_drawVertexShader;
        pipeline.vertexBuffers = vertexBuffers;
        pipeline.vertexAttributes = vertexAttributes;
        const auto create = [&](PixelShaderVariant variant, bool lit, const std::string& name) {
            const auto pipelineTextures = MakePipelineTextures(textures, variant, lit);
            const auto pipelineBuffers = MakePipelineUniformBuffers(uniformBuffers, variant, lit);
            pipeline.pixelShader = m_drawPixelShaders[static_cast<size_t>(variant)][lit && CanBeLit(variant)];
            pipeline.textures = pipelineTextures.Get();
            pipeline.uniformBuffers = pipelineBuffers.Get();
            pipeline.debugName = name;
            const rhi::PipelineHandle handle = device.CreatePipeline(pipeline);
            drawPipelinesCreated = drawPipelinesCreated && static_cast<bool>(handle);
            return handle;
        };
        pipeline.depthFormat = kSceneDepthFormat;
        for (const BlendMode mode : kBlendModes)
        {
            pipeline.colorFormat = GetSceneTargetFormat(device.GetCaps(), mode);
            pipeline.blend = ToBlendState(mode);
            pipeline.depthStencil = ToDepthState(mode);
            for (const bool lit : { false, true })
            {
                m_drawPipelines[static_cast<size_t>(mode)][lit] =
                    create(GetPixelShaderVariant(mode), lit && mode != BlendMode::Distortion,
                           std::string(lit ? "GpuSpritesLit" : "GpuSprites") + std::string(GetBlendModeName(mode)));
            }
        }
        pipeline.colorFormat = kOitFormat;
        pipeline.blend = kOitBlendState;
        pipeline.depthStencil = ToDepthState(BlendMode::AlphaBlend);
        for (const bool lit : { false, true })
        {
            m_oitPipelines[lit] = create(PixelShaderVariant::Oit, lit, lit ? "GpuSpritesLitOit" : "GpuSpritesOit");
        }
        pipeline.colorFormat = kShadowDensityFormat;
        pipeline.depthFormat = rhi::Format::Unknown;
        pipeline.blend = kShadowDensityBlendState;
        pipeline.depthStencil = {};
        m_densityPipeline = create(PixelShaderVariant::ShadowDensity, false, "GpuSpritesShadowDensity");
    }

    if (!m_simulatePipeline || !m_spawnPipeline || !m_lightPipeline || !drawPipelinesCreated)
    {
        Shutdown();
        return false;
    }
    return true;
}

void GpuParticleRenderer::Shutdown()
{
    if (m_device == nullptr)
    {
        return;
    }
    for (const auto& storage : m_storages)
    {
        DestroyStorage(*storage);
    }
    m_storages.clear();
    m_batches.clear();

    for (auto& pipelines : m_drawPipelines)
    {
        for (rhi::PipelineHandle& pipeline : pipelines)
        {
            m_device->Destroy(pipeline);
            pipeline = {};
        }
    }
    for (rhi::PipelineHandle* pipeline : { &m_oitPipelines[0], &m_oitPipelines[1], &m_densityPipeline,
                                           &m_lightPipeline, &m_simulatePipeline, &m_spawnPipeline })
    {
        m_device->Destroy(*pipeline);
        *pipeline = {};
    }
    for (auto& shaders : m_drawPixelShaders)
    {
        for (rhi::ShaderHandle& shader : shaders)
        {
            m_device->Destroy(shader);
            shader = {};
        }
    }
    for (rhi::ShaderHandle* shader : { &m_simulateVertexShader, &m_simulatePixelShader, &m_spawnVertexShader,
                                       &m_spawnPixelShader, &m_drawVertexShader, &m_lightVertexShader,
                                       &m_lightPixelShader })
    {
        m_device->Destroy(*shader);
        *shader = {};
    }
    m_device->Destroy(m_lightTexture);
    m_lightTexture = {};
    m_device->Destroy(m_defaultTexture);
    m_device->Destroy(m_defaultDistortionTexture);
    m_device->Destroy(m_emptyField);
    m_device->Destroy(m_quadIndices);
    m_device->Destroy(m_quadVertices);
    m_defaultTexture = {};
    m_defaultDistortionTexture = {};
    m_emptyField = {};
    m_quadIndices = {};
    m_quadVertices = {};
    m_device = nullptr;
    m_assets = nullptr;
}

void GpuParticleRenderer::BeginFrame(const Matrix4x4& /*view*/)
{
    m_batches.clear();
    m_particleCount = 0;
    m_passCount = 0;
    m_lightCount = 0;
    for (const auto& storage : m_storages)
    {
        storage->submitted = false;
        storage->batch = kNoBatch;
        storage->lightCount = 0;
        storage->state = nullptr;
    }
}

uint32_t GpuParticleRenderer::Submit(const EmitterInstance& emitter, const Matrix4x4& systemToWorld,
                                     bool /*canExtendLastBatch*/)
{
    const GpuEmitterState* state = emitter.GetGpuState();
    if (state == nullptr || m_device == nullptr)
    {
        return kNoBatch;
    }
    const EmitterAsset& asset = emitter.GetAsset();
    if (!m_supported)
    {
        Report("no-float-targets",
               "GPU particles need float render targets (EXT_color_buffer_float), which this device lacks; GPU "
               "emitters are not drawn");
        return kNoBatch;
    }

    Storage* storage = FindOrCreateStorage(*state, asset.name);
    if (storage == nullptr)
    {
        return kNoBatch;
    }
    if (storage->submitted)
    {
        return storage->batch; // the same emitter twice in one frame: simulated and drawn once
    }
    storage->submitted = true;
    storage->state = state;
    m_particleCount += state->aliveCount;

    if (asset.renderer->GetTypeId() != SpriteRendererDesc::kTypeId)
    {
        Report("renderer:" + asset.name, "Emitter '" + asset.name + "' simulates on the GPU, which draws sprites only; its " +
                                             std::string(asset.renderer->GetTypeName()) + " renderer draws sprites");
    }
    for (const std::string_view module : state->simulation.unsupportedModules)
    {
        Report("module:" + asset.name + ":" + std::string(module),
               "Emitter '" + asset.name + "': the " + std::string(module) +
                   " module cannot run on the GPU (or only one of its kind can); it has no effect there");
    }

    FillConstants(*storage, emitter, systemToWorld);

    // Light module: a share of the light texture, while it has room. Free slots give no light.
    storage->lightCount = 0;
    const std::optional<GpuParticleLight>& light = state->simulation.light;
    if (light && light->maxLights > 0 && state->usedSlots > 0 && m_lightCount < kMaxGpuParticleLights)
    {
        const uint32_t count = std::min({ light->maxLights, state->usedSlots, kMaxGpuParticleLights - m_lightCount });
        Set4(storage->constants.light, static_cast<float>(m_lightCount), static_cast<float>(count),
             static_cast<float>(state->usedSlots) / static_cast<float>(count), light->radiusScale);
        // As SrgbToLinear in the shaders.
        const auto linear = [&](float value) { return std::pow(std::max(value, 0.0f), 2.2f) * light->intensity; };
        Set4(storage->constants.lightColor, linear(light->color.r), linear(light->color.g), linear(light->color.b),
             Flag(light->useParticleColor));
        storage->lightCount = count;
        m_lightCount += count;
    }

    // The storage is kept (and simulated) while nothing is alive, e.g. between bursts.
    if (state->aliveCount == 0)
    {
        return kNoBatch;
    }
    const bool distortion = asset.renderer->blendMode == BlendMode::Distortion;
    rhi::TextureHandle texture =
        m_assets->GetTexture(asset.renderer->texture, distortion ? ImageColorSpace::Linear : ImageColorSpace::Srgb);
    if (!texture)
    {
        texture = distortion ? m_defaultDistortionTexture : m_defaultTexture;
    }
    m_batches.push_back({ storage, asset.renderer->blendMode, asset.renderer->lit && !distortion, texture });
    storage->batch = static_cast<uint32_t>(m_batches.size() - 1);
    return storage->batch;
}

void GpuParticleRenderer::Simulate(rhi::ICommandList& commands)
{
    if (m_device == nullptr)
    {
        return;
    }
    // Storage of emitters that were not submitted belongs to an emitter that is gone or restarted.
    std::erase_if(m_storages, [this](const std::unique_ptr<Storage>& storage) {
        if (storage->submitted)
        {
            return false;
        }
        DestroyStorage(*storage);
        return true;
    });

    constexpr Color kClear = { 0.0f, 0.0f, 0.0f, 0.0f };
    for (const auto& storagePointer : m_storages)
    {
        Storage& storage = *storagePointer;
        const GpuEmitterState& state = *storage.state;
        m_device->UpdateBuffer(storage.constantsBuffer, 0, &storage.constants, sizeof(GpuEmitterConstants));

        // New storage: every slot starts free (age 0, lifetime 0).
        if (!storage.cleared)
        {
            const rhi::TextureHandle first[] = { storage.positions[0], storage.velocities[0], storage.attributes,
                                                 storage.colors };
            const rhi::TextureHandle second[] = { storage.positions[1], storage.velocities[1] };
            for (const std::span<const rhi::TextureHandle> targets :
                 { std::span<const rhi::TextureHandle>(first), std::span<const rhi::TextureHandle>(second) })
            {
                commands.BeginRenderPass({ .colorTargets = targets, .colorLoadOp = rhi::LoadOp::Clear,
                                           .clearColor = kClear, .debugName = "GpuParticlesClear" });
                commands.EndRenderPass();
            }
            storage.cleared = true;
        }
        if (storage.step == state.step)
        {
            continue; // no new step (paused): draw the last one again
        }
        storage.step = state.step;

        const uint32_t current = storage.current;
        const uint32_t next = 1 - current;

        // 1. Newborns into their slots of the current state.
        const auto spawnCount = static_cast<uint32_t>(state.spawns.size());
        if (spawnCount > 0 && EnsureSpawnCapacity(storage, spawnCount))
        {
            m_device->UpdateBuffer(storage.spawnBuffer, 0, state.spawns.data(),
                                   spawnCount * static_cast<uint32_t>(sizeof(GpuParticleSpawn)));
            const rhi::TextureHandle targets[] = { storage.positions[current], storage.velocities[current],
                                                   storage.attributes, storage.colors };
            commands.BeginRenderPass(
                { .colorTargets = targets, .colorLoadOp = rhi::LoadOp::Load, .clearColor = {}, .debugName = "GpuParticlesSpawn" });
            commands.SetPipeline(m_spawnPipeline);
            commands.SetUniformBuffer(kConstantsSlot, storage.constantsBuffer, 0, sizeof(GpuEmitterConstants));
            commands.SetVertexBuffer(0, storage.spawnBuffer);
            commands.Draw(spawnCount);
            commands.EndRenderPass();
            ++m_passCount;
        }

        // 2. One step of every used slot, from the current state into the next.
        const uint32_t rows = (state.usedSlots + storage.width - 1) / storage.width;
        if (rows > 0)
        {
            const rhi::TextureHandle targets[] = { storage.positions[next], storage.velocities[next] };
            commands.BeginRenderPass(
                { .colorTargets = targets, .colorLoadOp = rhi::LoadOp::Load, .clearColor = {}, .debugName = "GpuParticlesSimulate" });
            commands.SetPipeline(m_simulatePipeline);
            commands.SetScissor({ .x = 0, .y = 0, .width = storage.width, .height = rows });
            commands.SetUniformBuffer(kConstantsSlot, storage.constantsBuffer, 0, sizeof(GpuEmitterConstants));
            commands.SetTexture(kPositionsSlot, storage.positions[current]);
            commands.SetTexture(kVelocitiesSlot, storage.velocities[current]);
            commands.SetTexture(kAttributesSlot, storage.attributes);
            for (uint32_t i = 0; i < kMaxGpuVectorFields; ++i)
            {
                commands.SetTexture(kFirstFieldSlot + i, storage.fields[i]);
            }
            commands.Draw(3);
            commands.EndRenderPass();
            ++m_passCount;
        }
        storage.current = next;
    }

    // The lights of this frame's particles, read by lit pixel shaders.
    if (m_lightCount > 0)
    {
        const rhi::TextureHandle lights[] = { m_lightTexture };
        commands.BeginRenderPass({ .colorTargets = lights, .colorLoadOp = rhi::LoadOp::Clear, .clearColor = kClear,
                                   .debugName = "GpuParticleLights" });
        for (const auto& storage : m_storages)
        {
            if (storage->lightCount == 0)
            {
                continue;
            }
            commands.SetPipeline(m_lightPipeline);
            commands.SetUniformBuffer(kConstantsSlot, storage->constantsBuffer, 0, sizeof(GpuEmitterConstants));
            commands.SetTexture(kPositionsSlot, storage->positions[storage->current]);
            commands.SetTexture(kAttributesSlot, storage->attributes);
            commands.SetTexture(kColorsSlot, storage->colors);
            commands.Draw(storage->lightCount * 2);
        }
        commands.EndRenderPass();
        ++m_passCount;
    }
}

void GpuParticleRenderer::DrawBatch(rhi::ICommandList& commands, rhi::BufferHandle frameConstants,
                                    uint32_t batchIndex, ParticlePass pass)
{
    if (batchIndex >= m_batches.size())
    {
        return;
    }
    const Batch& batch = m_batches[batchIndex];
    const Storage& storage = *batch.storage;
    rhi::PipelineHandle pipeline;
    switch (pass)
    {
    case ParticlePass::Scene:         pipeline = m_drawPipelines[static_cast<size_t>(batch.blendMode)][batch.lit]; break;
    case ParticlePass::Oit:           pipeline = m_oitPipelines[batch.lit]; break;
    case ParticlePass::ShadowDensity: pipeline = m_densityPipeline; break;
    case ParticlePass::ShadowDepth:   break;
    }
    if (!pipeline)
    {
        return;
    }
    commands.SetPipeline(pipeline);
    commands.SetUniformBuffer(kFrameConstantsSlot, frameConstants, 0, sizeof(FrameConstants));
    commands.SetUniformBuffer(kConstantsSlot, storage.constantsBuffer, 0, sizeof(GpuEmitterConstants));
    commands.SetTexture(kPositionsSlot, storage.positions[storage.current]);
    commands.SetTexture(kVelocitiesSlot, storage.velocities[storage.current]);
    commands.SetTexture(kAttributesSlot, storage.attributes);
    commands.SetTexture(kColorsSlot, storage.colors);
    commands.SetTexture(kSpriteSlot, batch.texture);
    commands.SetVertexBuffer(0, m_quadVertices);
    commands.SetIndexBuffer(m_quadIndices, rhi::IndexFormat::UInt16);
    commands.DrawIndexed(6, storage.state->usedSlots);
}

GpuParticleRenderer::Storage* GpuParticleRenderer::FindOrCreateStorage(const GpuEmitterState& state,
                                                                      std::string_view emitterName)
{
    const auto found = std::ranges::find_if(m_storages, [&](const auto& storage) { return storage->id == state.id; });
    if (found != m_storages.end())
    {
        return found->get();
    }
    if (state.capacity == 0)
    {
        return nullptr;
    }

    auto storage = std::make_unique<Storage>();
    storage->id = state.id;
    storage->width = std::min(state.capacity, kMaxStateWidth);
    storage->height = (state.capacity + storage->width - 1) / storage->width;
    if (storage->height > m_device->GetCaps().maxTextureSize)
    {
        Report("capacity:" + std::string(emitterName),
               "Emitter '" + std::string(emitterName) + "': " + std::to_string(state.capacity) +
                   " GPU particles do not fit in a texture; it is not drawn");
        return nullptr;
    }

    const auto createState = [&](std::string_view name) {
        return m_device->CreateTexture({
            .width = storage->width,
            .height = storage->height,
            .format = rhi::Format::RGBA32Float,
            .renderTarget = true,
            .debugName = name,
        });
    };
    storage->positions = { createState("GpuParticlePositions0"), createState("GpuParticlePositions1") };
    storage->velocities = { createState("GpuParticleVelocities0"), createState("GpuParticleVelocities1") };
    storage->attributes = createState("GpuParticleAttributes");
    storage->colors = createState("GpuParticleColors");
    storage->constantsBuffer = m_device->CreateBuffer({
        .usage = rhi::BufferUsage::Uniform,
        .memory = rhi::BufferMemory::Dynamic,
        .size = sizeof(GpuEmitterConstants),
        .debugName = "GpuEmitterConstants",
    });
    if (!storage->positions[0] || !storage->positions[1] || !storage->velocities[0] || !storage->velocities[1] ||
        !storage->attributes || !storage->colors || !storage->constantsBuffer)
    {
        LogError("Could not create the GPU particle storage of emitter '{}' ({} particles)", emitterName,
                 state.capacity);
        DestroyStorage(*storage);
        return nullptr;
    }
    m_storages.push_back(std::move(storage));
    return m_storages.back().get();
}

void GpuParticleRenderer::DestroyStorage(Storage& storage)
{
    for (rhi::TextureHandle* texture : { &storage.positions[0], &storage.positions[1], &storage.velocities[0],
                                         &storage.velocities[1], &storage.attributes, &storage.colors })
    {
        m_device->Destroy(*texture);
        *texture = {};
    }
    m_device->Destroy(storage.constantsBuffer);
    m_device->Destroy(storage.spawnBuffer);
    storage.constantsBuffer = {};
    storage.spawnBuffer = {};
    storage.spawnCapacity = 0;
}

bool GpuParticleRenderer::EnsureSpawnCapacity(Storage& storage, uint32_t count)
{
    if (count <= storage.spawnCapacity && storage.spawnBuffer)
    {
        return true;
    }
    const uint32_t capacity = std::max(std::bit_ceil(count), kMinSpawnCapacity);
    const rhi::BufferHandle buffer = m_device->CreateBuffer({
        .usage = rhi::BufferUsage::Vertex,
        .memory = rhi::BufferMemory::Dynamic,
        .size = capacity * static_cast<uint32_t>(sizeof(GpuParticleSpawn)),
        .debugName = "GpuParticleSpawns",
    });
    if (!buffer)
    {
        return false;
    }
    m_device->Destroy(storage.spawnBuffer);
    storage.spawnBuffer = buffer;
    storage.spawnCapacity = capacity;
    return true;
}

void GpuParticleRenderer::FillConstants(Storage& storage, const EmitterInstance& emitter,
                                        const Matrix4x4& systemToWorld)
{
    const EmitterAsset& asset = emitter.GetAsset();
    const GpuEmitterState& state = *emitter.GetGpuState();
    const GpuSimulationDesc& simulation = state.simulation;
    GpuEmitterConstants& constants = storage.constants;
    constants = {};

    const ParticleSpace space = GetParticleSpace(asset, systemToWorld);
    constants.emitterToWorld = space.local ? space.toWorld : Matrix4x4{};

    // Vector fields: the ones that could not be uploaded drop out.
    uint32_t fieldCount = 0;
    for (const GpuVectorField& field : simulation.vectorFields)
    {
        const rhi::TextureHandle texture = m_assets->GetVectorField(field.field);
        if (!texture || fieldCount == kMaxGpuVectorFields)
        {
            continue;
        }
        const uint32_t i = fieldCount++;
        constants.simulationToUvw[i] = field.simulationToUvw;
        constants.fieldToSimulation[i] = field.fieldToSimulation;
        Set4(constants.fieldParams[i], field.intensity, field.velocityBlend, 0.0f, 0.0f);
        Set4(constants.fieldTile[i], Flag(field.tile[0]), Flag(field.tile[1]), Flag(field.tile[2]), 0.0f);
        Set4(constants.fieldSize[i], static_cast<float>(field.field->sizeX), static_cast<float>(field.field->sizeY),
             static_cast<float>(field.field->sizeZ), 0.0f);
        storage.fields[i] = texture;
    }
    for (uint32_t i = fieldCount; i < kMaxGpuVectorFields; ++i)
    {
        storage.fields[i] = m_emptyField;
    }

    Set4(constants.accelerationDamping, simulation.acceleration.x, simulation.acceleration.y,
         simulation.acceleration.z, simulation.damping);
    Set4(constants.timing, state.deltaTime, static_cast<float>(fieldCount), static_cast<float>(storage.width),
         static_cast<float>(storage.height));
    Set4(constants.spin, Flag(simulation.spin), simulation.minSpinSpeed, simulation.maxSpinSpeed,
         Flag(simulation.randomSpinDirection));

    const auto* sprite = dynamic_cast<const SpriteRendererDesc*>(asset.renderer.get());
    const bool alignToVelocity = sprite != nullptr && sprite->alignment == SpriteAlignment::Velocity;
    Set4(constants.stretch, Flag(simulation.stretch), simulation.lengthPerSpeed, simulation.maxStretch,
         Flag(alignToVelocity));
    const RendererDesc& renderer = *asset.renderer;
    Set4(constants.draw, space.scale, IsOpaque(renderer.blendMode) ? 0.0f : renderer.softFadeDistance,
         renderer.intensity, sprite != nullptr ? sprite->distortionStrength : 0.0f);

    // Flipbook, as in SpriteRenderer: the default dot (and non-sprite renderers) show one frame.
    const std::shared_ptr<const Image>& image = asset.renderer->texture;
    const bool animated = sprite != nullptr && image && image->IsValid();
    const SpriteAnimation animation = animated ? sprite->animation : SpriteAnimation{};
    const FrameLayout layout = animated ? GetFrameLayout(animation, *image) : FrameLayout{};
    Set4(constants.flipbook0, static_cast<float>(layout.columns), static_cast<float>(layout.frameCount),
         layout.frameU, layout.frameV);
    Set4(constants.flipbook1, Flag(animation.timing == SpriteAnimationTiming::OverLifetime), animation.framesPerSecond,
         Flag(animation.loop), animation.cycles);
    Set4(constants.flipbook2, Flag(animation.blendFrames), 0.0f, 0.0f, 0.0f);

    for (uint32_t k = 0; k < kLutSize; ++k)
    {
        const float t = static_cast<float>(k) / static_cast<float>(kLutSize - 1);
        constants.sizeLut[k] = simulation.sizeOverLife ? simulation.sizeOverLife->Evaluate(t) : 1.0f;
        constants.spinLut[k] = simulation.spinCurve.Evaluate(t);
        const Color color = simulation.colorOverLife ? simulation.colorOverLife->Evaluate(t)
                                                     : Color{ 1.0f, 1.0f, 1.0f, 1.0f };
        Set4(constants.colorLut[k], color.r, color.g, color.b, color.a);
    }
}

void GpuParticleRenderer::Report(const std::string& key, const std::string& message)
{
    if (std::ranges::find(m_reported, key) != m_reported.end())
    {
        return;
    }
    m_reported.push_back(key);
    LogWarning("{}", message);
}

} // namespace particles
