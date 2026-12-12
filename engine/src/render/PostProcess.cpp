#include "render/PostProcess.h"

#include "particles/core/Log.h"
#include "particles/rhi/CommandList.h"
#include "particles/rhi/Device.h"
#include "particles/scene/CameraComponent.h"
#include "render/BlendModes.h"
#include "render/SceneTargets.h"

#include <algorithm>
#include <cmath>
#include <span>
#include <string>
#include <string_view>

namespace particles {

namespace {

// Uniform block "PostConstants", once per frame.
struct PostConstants
{
    float bloom[4];   // x: threshold, y: knee (threshold times soft knee), z: intensity, w: scatter
    float grading[4]; // x: exposure multiplier, y: tonemapper, z: vignette, w: bloom on
};
static_assert(sizeof(PostConstants) == 32, "must match the std140 layout of PostConstants");

constexpr uint32_t kPostConstantsSlot = 1;
constexpr uint32_t kSourceSlot = 0; // the texture a pass filters
constexpr uint32_t kSecondSlot = 1; // the distortion buffer, the bloom level above, the bloom
constexpr uint32_t kMinBloomSize = 8; // levels stop before getting smaller than this

constexpr rhi::SamplerState kLinearClamp = { .filter = rhi::Filter::Linear, .address = rhi::AddressMode::Clamp };
constexpr rhi::SamplerState kNearestClamp = { .filter = rhi::Filter::Nearest, .address = rhi::AddressMode::Clamp };

// A full-screen triangle; vUv is 0..1 over the target (0 at its first row, as texture UVs).
constexpr const char* kVertexShaderSource = R"(#version 300 es
out vec2 vUv;

void main()
{
    vec2 corner = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    vUv = corner;
    gl_Position = vec4(corner * 2.0 - 1.0, 0.0, 1.0);
}
)";

constexpr std::string_view kPixelPrologue = R"(#version 300 es
precision highp float;

layout(std140) uniform PostConstants
{
    vec4 uBloom;   // x: threshold, y: knee, z: intensity, w: scatter
    vec4 uGrading; // x: exposure multiplier, y: tonemapper, z: vignette, w: bloom on
};

in vec2 vUv;
out vec4 outColor;

// Half floats overflow to infinity; keep it out of the filters.
vec3 Finite(vec3 color)
{
    return min(color, vec3(60000.0));
}
)";

// The scene seen through the distortion buffer, its offset split a little per channel.
constexpr std::string_view kDistortionBody = R"(
uniform sampler2D uSource;
uniform sampler2D uDistortion;

void main()
{
    vec2 offset = texture(uDistortion, vUv).xy;
    vec4 color = texture(uSource, vUv + offset);
    color.r = texture(uSource, vUv + offset * 1.03).r;
    color.b = texture(uSource, vUv + offset * 0.97).b;
    outColor = color;
}
)";

// Weighted blended OIT, resolved over the scene (see kOitBlendState): the weighted average of
// the layers' colors covers the scene by (1 - revealage). Blended by OneMinusSrcAlpha / SrcAlpha.
constexpr std::string_view kOitResolveBody = R"(
uniform sampler2D uSource;  // rgb: sum of weighted colors, a: revealage
uniform sampler2D uWeights; // r: sum of weights

void main()
{
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    vec4 accumulation = texelFetch(uSource, pixel, 0);
    if (accumulation.a > 0.9999)
    {
        discard; // nothing in front of the scene here
    }
    float weight = texelFetch(uWeights, pixel, 0).r;
    outColor = vec4(Finite(accumulation.rgb) / max(weight, 1e-5), accumulation.a);
}
)";

// 13 bilinear taps over a 6x6 texel footprint of the source (Jimenez, "Next Generation Post
// Processing in Call of Duty: Advanced Warfare"): five 2x2 boxes, weighted 0.5 for the center
// one and 0.125 for each corner one. The prefilter variant weights each box by the inverse of
// its brightness (the Karis average, so a single very bright pixel cannot flicker as a big
// blob) and keeps only what is above the threshold.
constexpr std::string_view kDownsampleBody = R"(
uniform sampler2D uSource;

vec3 Tap(vec2 uv)
{
    return Finite(texture(uSource, uv).rgb);
}

#ifdef PREFILTER
float KarisWeight(vec3 color)
{
    return 1.0 / (1.0 + max(max(color.r, color.g), color.b));
}

// Soft threshold: a quadratic curve over threshold +- knee, linear above.
vec3 Threshold(vec3 color)
{
    float brightness = max(max(color.r, color.g), color.b);
    float soft = clamp(brightness - uBloom.x + uBloom.y, 0.0, 2.0 * uBloom.y);
    soft = soft * soft / (4.0 * uBloom.y + 1e-5);
    float contribution = max(soft, brightness - uBloom.x) / max(brightness, 1e-5);
    return color * contribution;
}
#endif

void main()
{
    vec2 t = 1.0 / vec2(textureSize(uSource, 0));
    vec3 a = Tap(vUv + t * vec2(-2.0, 2.0));
    vec3 b = Tap(vUv + t * vec2(0.0, 2.0));
    vec3 c = Tap(vUv + t * vec2(2.0, 2.0));
    vec3 d = Tap(vUv + t * vec2(-2.0, 0.0));
    vec3 e = Tap(vUv);
    vec3 f = Tap(vUv + t * vec2(2.0, 0.0));
    vec3 g = Tap(vUv + t * vec2(-2.0, -2.0));
    vec3 h = Tap(vUv + t * vec2(0.0, -2.0));
    vec3 i = Tap(vUv + t * vec2(2.0, -2.0));
    vec3 j = Tap(vUv + t * vec2(-1.0, 1.0));
    vec3 k = Tap(vUv + t * vec2(1.0, 1.0));
    vec3 l = Tap(vUv + t * vec2(-1.0, -1.0));
    vec3 m = Tap(vUv + t * vec2(1.0, -1.0));

    vec3 center = (j + k + l + m) * 0.25;
    vec3 topLeft = (a + b + d + e) * 0.25;
    vec3 topRight = (b + c + e + f) * 0.25;
    vec3 bottomLeft = (d + e + g + h) * 0.25;
    vec3 bottomRight = (e + f + h + i) * 0.25;
#ifdef PREFILTER
    center *= uGrading.x;
    topLeft *= uGrading.x;
    topRight *= uGrading.x;
    bottomLeft *= uGrading.x;
    bottomRight *= uGrading.x;
    float wc = 0.5 * KarisWeight(center);
    float w0 = 0.125 * KarisWeight(topLeft);
    float w1 = 0.125 * KarisWeight(topRight);
    float w2 = 0.125 * KarisWeight(bottomLeft);
    float w3 = 0.125 * KarisWeight(bottomRight);
    vec3 color = (center * wc + topLeft * w0 + topRight * w1 + bottomLeft * w2 + bottomRight * w3) /
                 (wc + w0 + w1 + w2 + w3);
    color = Threshold(color);
#else
    vec3 color = center * 0.5 + (topLeft + topRight + bottomLeft + bottomRight) * 0.125;
#endif
    outColor = vec4(color, 1.0);
}
)";

// A 3x3 tent over the level below (uSource, half this size), blended with this level's own
// downsample by the scatter.
constexpr std::string_view kUpsampleBody = R"(
uniform sampler2D uSource;
uniform sampler2D uHigh;

vec3 Tent(sampler2D source, vec2 uv)
{
    vec2 t = 1.0 / vec2(textureSize(source, 0));
    vec3 sum = texture(source, uv).rgb * 4.0;
    sum += (texture(source, uv + vec2(t.x, 0.0)).rgb + texture(source, uv - vec2(t.x, 0.0)).rgb +
            texture(source, uv + vec2(0.0, t.y)).rgb + texture(source, uv - vec2(0.0, t.y)).rgb) * 2.0;
    sum += texture(source, uv + t).rgb + texture(source, uv - t).rgb +
           texture(source, uv + vec2(t.x, -t.y)).rgb + texture(source, uv + vec2(-t.x, t.y)).rgb;
    return sum / 16.0;
}

void main()
{
    vec3 high = texture(uHigh, vUv).rgb;
    outColor = vec4(mix(high, Tent(uSource, vUv), uBloom.w), 1.0);
}
)";

constexpr std::string_view kCompositeBody = R"(
uniform sampler2D uSource;
uniform sampler2D uBloomTexture;

vec3 Tent(sampler2D source, vec2 uv)
{
    vec2 t = 1.0 / vec2(textureSize(source, 0));
    vec3 sum = texture(source, uv).rgb * 4.0;
    sum += (texture(source, uv + vec2(t.x, 0.0)).rgb + texture(source, uv - vec2(t.x, 0.0)).rgb +
            texture(source, uv + vec2(0.0, t.y)).rgb + texture(source, uv - vec2(0.0, t.y)).rgb) * 2.0;
    sum += texture(source, uv + t).rgb + texture(source, uv - t).rgb +
           texture(source, uv + vec2(t.x, -t.y)).rgb + texture(source, uv + vec2(-t.x, t.y)).rgb;
    return sum / 16.0;
}

// ACES filmic, Stephen Hill's fit of the RRT and ODT (BakingLab); input scaled as in three.js,
// so mid grey stays about where it is without tonemapping.
vec3 Aces(vec3 color)
{
    const mat3 kInput = mat3(0.59719, 0.07600, 0.02840, 0.35458, 0.90834, 0.13383, 0.04823, 0.01566, 0.83777);
    const mat3 kOutput = mat3(1.60475, -0.10208, -0.00327, -0.53108, 1.10813, -0.07276, -0.07367, -0.00605, 1.07602);
    color = kInput * (color / 0.6);
    vec3 a = color * (color + 0.0245786) - 0.000090537;
    vec3 b = color * (0.983729 * color + 0.4329510) + 0.238081;
    return clamp(kOutput * (a / b), 0.0, 1.0);
}

// AgX (Troy Sobotka), the minimal fit by Benjamin Wrensch: a log encoding in a rotated working
// space and a sigmoid. Its output is display-encoded; it is decoded here, as the others are
// linear and the sRGB encoding comes last.
vec3 AgX(vec3 color)
{
    const mat3 kInset = mat3(0.842479062253094, 0.0423282422610123, 0.0423756549057051,
                             0.0784335999999992, 0.878468636469772, 0.0784336,
                             0.0792237451477643, 0.0791661274605434, 0.879142973793104);
    const mat3 kOutset = mat3(1.19687900512017, -0.0528968517574562, -0.0529716355144438,
                              -0.0980208811401368, 1.15190312990417, -0.0980434501171241,
                              -0.0990297440797205, -0.0989611768448433, 1.15107367264116);
    const float kMinEv = -12.47393;
    const float kMaxEv = 4.026069;
    vec3 x = clamp(log2(max(kInset * color, vec3(1e-10))), kMinEv, kMaxEv);
    x = (x - kMinEv) / (kMaxEv - kMinEv);
    vec3 x2 = x * x;
    vec3 x4 = x2 * x2;
    x = 15.5 * x4 * x2 - 40.14 * x4 * x + 31.96 * x4 - 6.868 * x2 * x + 0.4298 * x2 + 0.1191 * x - 0.00232;
    return pow(clamp(kOutset * x, 0.0, 1.0), vec3(2.2));
}

// Khronos PBR Neutral: colors as they are up to the start of compression, then highlights
// compressed towards white.
vec3 Neutral(vec3 color)
{
    const float kStart = 0.8 - 0.04;
    const float kDesaturation = 0.15;
    float x = min(color.r, min(color.g, color.b));
    float offset = x < 0.08 ? x - 6.25 * x * x : 0.04;
    color -= offset;
    float peak = max(color.r, max(color.g, color.b));
    if (peak < kStart)
    {
        return color;
    }
    const float d = 1.0 - kStart;
    float newPeak = 1.0 - d * d / (peak + d - kStart);
    color *= newPeak / peak;
    float g = 1.0 - 1.0 / (kDesaturation * (peak - newPeak) + 1.0);
    return mix(color, vec3(newPeak), g);
}

vec3 Tonemap(vec3 color)
{
    int tonemapper = int(uGrading.y + 0.5);
    if (tonemapper == 1)
    {
        return Aces(color);
    }
    if (tonemapper == 2)
    {
        return AgX(color);
    }
    if (tonemapper == 3)
    {
        return Neutral(color);
    }
    return clamp(color, 0.0, 1.0);
}

vec3 LinearToSrgb(vec3 color)
{
    vec3 low = color * 12.92;
    vec3 high = 1.055 * pow(color, vec3(1.0 / 2.4)) - 0.055;
    return mix(low, high, step(vec3(0.0031308), color));
}

// Interleaved gradient noise (Jimenez), -0.5..0.5.
float Noise(vec2 pixel)
{
    return fract(52.9829189 * fract(dot(pixel, vec2(0.06711056, 0.00583715)))) - 0.5;
}

void main()
{
    vec3 color = Finite(texture(uSource, vUv).rgb) * uGrading.x;
    if (uGrading.w > 0.5)
    {
        color += Tent(uBloomTexture, vUv) * uBloom.z;
    }
    color = Tonemap(max(color, vec3(0.0)));

    vec2 fromCenter = vUv - 0.5;
    color *= 1.0 - uGrading.z * smoothstep(0.15, 1.0, dot(fromCenter, fromCenter) * 2.0);

    color = LinearToSrgb(clamp(color, 0.0, 1.0)) + Noise(gl_FragCoord.xy) / 255.0;
    outColor = vec4(color, 1.0);
}
)";

std::string MakePixelShader(std::string_view defines, std::string_view body)
{
    std::string source(kPixelPrologue);
    // Defines must follow the #version line, which the prologue starts with.
    source.insert(source.find('\n') + 1, defines);
    source += body;
    return source;
}

} // namespace

PostProcess::~PostProcess()
{
    Shutdown();
}

bool PostProcess::Init(rhi::IDevice& device)
{
    m_device = &device;
    m_colorFormat = GetSceneColorFormat(device.GetCaps());

    m_constants = device.CreateBuffer({
        .usage = rhi::BufferUsage::Uniform,
        .memory = rhi::BufferMemory::Dynamic,
        .size = sizeof(PostConstants),
        .debugName = "PostConstants",
    });
    const auto createPixelShader = [&](std::string_view defines, std::string_view body, std::string_view name) {
        const std::string source = MakePixelShader(defines, body);
        return device.CreateShader({ .stage = rhi::ShaderStage::Pixel, .source = source, .debugName = name });
    };
    m_vertexShader = device.CreateShader({
        .stage = rhi::ShaderStage::Vertex,
        .source = kVertexShaderSource,
        .debugName = "PostFullScreenVS",
    });
    m_distortionShader = createPixelShader("", kDistortionBody, "PostDistortionPS");
    m_prefilterShader = createPixelShader("#define PREFILTER\n", kDownsampleBody, "PostBloomPrefilterPS");
    m_downsampleShader = createPixelShader("", kDownsampleBody, "PostBloomDownsamplePS");
    m_upsampleShader = createPixelShader("", kUpsampleBody, "PostBloomUpsamplePS");
    m_compositeShader = createPixelShader("", kCompositeBody, "PostCompositePS");
    m_oitResolveShader = createPixelShader("", kOitResolveBody, "OitResolvePS");
    if (!m_constants || !m_vertexShader || !m_distortionShader || !m_prefilterShader || !m_downsampleShader ||
        !m_upsampleShader || !m_compositeShader || !m_oitResolveShader)
    {
        Shutdown();
        return false;
    }

    constexpr rhi::UniformBufferBinding postConstants[] = {
        { .name = "PostConstants", .slot = kPostConstantsSlot },
    };
    const auto createPipeline = [&](rhi::ShaderHandle pixelShader, std::span<const rhi::TextureBinding> textures,
                                    bool usesConstants, rhi::Format format, std::string_view name) {
        rhi::PipelineDesc pipeline;
        pipeline.vertexShader = m_vertexShader;
        pipeline.pixelShader = pixelShader;
        pipeline.textures = textures;
        if (usesConstants)
        {
            pipeline.uniformBuffers = postConstants;
        }
        pipeline.colorFormat = format;
        pipeline.debugName = name;
        return device.CreatePipeline(pipeline);
    };
    constexpr rhi::TextureBinding distortionTextures[] = {
        { .name = "uSource", .slot = kSourceSlot, .sampler = kLinearClamp },
        { .name = "uDistortion", .slot = kSecondSlot, .sampler = kNearestClamp },
    };
    constexpr rhi::TextureBinding filterTextures[] = {
        { .name = "uSource", .slot = kSourceSlot, .sampler = kLinearClamp },
    };
    constexpr rhi::TextureBinding upsampleTextures[] = {
        { .name = "uSource", .slot = kSourceSlot, .sampler = kLinearClamp },
        { .name = "uHigh", .slot = kSecondSlot, .sampler = kLinearClamp },
    };
    constexpr rhi::TextureBinding compositeTextures[] = {
        { .name = "uSource", .slot = kSourceSlot, .sampler = kLinearClamp },
        { .name = "uBloomTexture", .slot = kSecondSlot, .sampler = kLinearClamp },
    };
    constexpr rhi::TextureBinding oitTextures[] = {
        { .name = "uSource", .slot = kSourceSlot, .sampler = kNearestClamp },
        { .name = "uWeights", .slot = kSecondSlot, .sampler = kNearestClamp },
    };
    // Distortion and OIT run only where float targets are available (kDistortionFormat, kOitFormat).
    if (device.GetCaps().floatRenderTargets)
    {
        m_distortionPipeline =
            createPipeline(m_distortionShader, distortionTextures, false, m_colorFormat, "PostDistortion");

        rhi::PipelineDesc pipeline;
        pipeline.vertexShader = m_vertexShader;
        pipeline.pixelShader = m_oitResolveShader;
        pipeline.textures = oitTextures;
        pipeline.colorFormat = m_colorFormat;
        pipeline.blend = { true, rhi::BlendFactor::OneMinusSrcAlpha, rhi::BlendFactor::SrcAlpha, rhi::BlendOp::Add,
                           rhi::BlendFactor::Zero, rhi::BlendFactor::One, rhi::BlendOp::Add, rhi::ColorWrite::All };
        pipeline.debugName = "OitResolve";
        m_oitResolvePipeline = device.CreatePipeline(pipeline);
    }
    m_prefilterPipeline = createPipeline(m_prefilterShader, filterTextures, true, m_colorFormat, "PostBloomPrefilter");
    m_downsamplePipeline =
        createPipeline(m_downsampleShader, filterTextures, false, m_colorFormat, "PostBloomDownsample");
    m_upsamplePipeline = createPipeline(m_upsampleShader, upsampleTextures, true, m_colorFormat, "PostBloomUpsample");
    m_compositePipeline = createPipeline(m_compositeShader, compositeTextures, true,
                                         device.GetSwapchainColorFormat(), "PostComposite");
    if ((device.GetCaps().floatRenderTargets && (!m_distortionPipeline || !m_oitResolvePipeline)) ||
        !m_prefilterPipeline ||
        !m_downsamplePipeline || !m_upsamplePipeline || !m_compositePipeline)
    {
        Shutdown();
        return false;
    }
    return true;
}

void PostProcess::Shutdown()
{
    if (m_device == nullptr)
    {
        return;
    }
    DestroyTargets();
    for (rhi::PipelineHandle* pipeline : { &m_distortionPipeline, &m_prefilterPipeline, &m_downsamplePipeline,
                                           &m_upsamplePipeline, &m_compositePipeline, &m_oitResolvePipeline })
    {
        m_device->Destroy(*pipeline);
        *pipeline = {};
    }
    for (rhi::ShaderHandle* shader : { &m_vertexShader, &m_distortionShader, &m_prefilterShader, &m_downsampleShader,
                                       &m_upsampleShader, &m_compositeShader, &m_oitResolveShader })
    {
        m_device->Destroy(*shader);
        *shader = {};
    }
    m_device->Destroy(m_constants);
    m_constants = {};
    m_device = nullptr;
}

void PostProcess::DestroyTargets()
{
    for (rhi::TextureHandle* texture : { &m_sceneColor, &m_sceneDepth, &m_depthCopy, &m_distortion, &m_distortedColor,
                                         &m_oitAccumulation, &m_oitWeights })
    {
        m_device->Destroy(*texture);
        *texture = {};
    }
    for (uint32_t level = 0; level < kMaxBloomLevels; ++level)
    {
        m_device->Destroy(m_bloomDown[level]);
        m_device->Destroy(m_bloomUp[level]);
        m_bloomDown[level] = {};
        m_bloomUp[level] = {};
    }
    m_bloomLevels = 0;
    m_extent = {};
}

bool PostProcess::Prepare(Extent2D extent)
{
    if (m_device == nullptr || extent.width == 0 || extent.height == 0)
    {
        return false;
    }
    if (extent == m_extent && m_sceneColor)
    {
        return true;
    }
    DestroyTargets();

    const auto createTarget = [&](uint32_t width, uint32_t height, rhi::Format format, const char* name) {
        return m_device->CreateTexture({
            .width = width,
            .height = height,
            .format = format,
            .renderTarget = true,
            .debugName = name,
        });
    };
    m_sceneColor = createTarget(extent.width, extent.height, m_colorFormat, "SceneColor");
    m_sceneDepth = createTarget(extent.width, extent.height, kSceneDepthFormat, "SceneDepth");
    m_depthCopy = createTarget(extent.width, extent.height, kSceneDepthFormat, "SceneDepthCopy");
    bool created = m_sceneColor && m_sceneDepth && m_depthCopy;
    if (m_distortionPipeline)
    {
        m_distortion = createTarget(extent.width, extent.height, kDistortionFormat, "DistortionBuffer");
        m_distortedColor = createTarget(extent.width, extent.height, m_colorFormat, "DistortedSceneColor");
        created = created && m_distortion && m_distortedColor;
    }
    if (m_oitResolvePipeline)
    {
        m_oitAccumulation = createTarget(extent.width, extent.height, kOitFormat, "OitAccumulation");
        m_oitWeights = createTarget(extent.width, extent.height, kOitFormat, "OitWeights");
        created = created && m_oitAccumulation && m_oitWeights;
    }

    // Bloom levels from half size down, while both sides stay at least kMinBloomSize.
    uint32_t width = extent.width / 2;
    uint32_t height = extent.height / 2;
    while (m_bloomLevels < kMaxBloomLevels && width >= kMinBloomSize && height >= kMinBloomSize)
    {
        const uint32_t level = m_bloomLevels++;
        m_bloomDown[level] = createTarget(width, height, m_colorFormat, "BloomDown");
        created = created && m_bloomDown[level];
        width /= 2;
        height /= 2;
    }
    // The upsample chain: every level but the smallest, which is its own upsample.
    for (uint32_t level = 0; level + 1 < m_bloomLevels; ++level)
    {
        // Same size as the downsample of the level.
        const uint32_t levelWidth = std::max(extent.width >> (level + 1), 1u);
        const uint32_t levelHeight = std::max(extent.height >> (level + 1), 1u);
        m_bloomUp[level] = createTarget(levelWidth, levelHeight, m_colorFormat, "BloomUp");
        created = created && m_bloomUp[level];
    }

    if (!created)
    {
        LogError("Could not create the {}x{} scene render targets", extent.width, extent.height);
        DestroyTargets();
        return false;
    }
    m_extent = extent;
    return true;
}

void PostProcess::FullScreenPass(rhi::ICommandList& commands, rhi::TextureHandle target,
                                 rhi::PipelineHandle pipeline, const char* name)
{
    const rhi::TextureHandle targets[] = { target };
    commands.BeginRenderPass({
        .colorTargets = target ? std::span<const rhi::TextureHandle>(targets) : std::span<const rhi::TextureHandle>(),
        .colorLoadOp = rhi::LoadOp::DontCare,
        .depthLoadOp = rhi::LoadOp::DontCare,
        .debugName = name,
    });
    commands.SetPipeline(pipeline);
    commands.SetUniformBuffer(kPostConstantsSlot, m_constants, 0, sizeof(PostConstants));
    commands.Draw(3);
    commands.EndRenderPass();
    ++m_passCount;
}

void PostProcess::ResolveOit(rhi::ICommandList& commands)
{
    if (!m_oitResolvePipeline || !m_oitAccumulation)
    {
        return;
    }
    const rhi::TextureHandle targets[] = { m_sceneColor };
    commands.BeginRenderPass({
        .colorTargets = targets,
        .colorLoadOp = rhi::LoadOp::Load,
        .debugName = "OitResolve",
    });
    commands.SetPipeline(m_oitResolvePipeline);
    commands.SetTexture(kSourceSlot, m_oitAccumulation);
    commands.SetTexture(kSecondSlot, m_oitWeights);
    commands.Draw(3);
    commands.EndRenderPass();
}

void PostProcess::Execute(rhi::ICommandList& commands, const PostProcessSettings& settings, bool distorted)
{
    m_passCount = 0;
    if (m_device == nullptr || !m_sceneColor)
    {
        return;
    }

    const float threshold = std::max(settings.bloomThreshold, 0.0f);
    const bool bloom = settings.bloom && settings.bloomIntensity > 0.0f && m_bloomLevels > 0;
    const PostConstants constants = {
        .bloom = { threshold, threshold * std::clamp(settings.bloomSoftKnee, 0.0f, 1.0f) + 1e-4f,
                   std::max(settings.bloomIntensity, 0.0f), std::clamp(settings.bloomScatter, 0.0f, 1.0f) },
        .grading = { std::exp2(std::clamp(settings.exposure, -16.0f, 16.0f)),
                     static_cast<float>(settings.tonemapper), std::clamp(settings.vignette, 0.0f, 1.0f),
                     bloom ? 1.0f : 0.0f },
    };
    m_device->UpdateBuffer(m_constants, 0, &constants, sizeof(constants));

    // 1. Distortion.
    rhi::TextureHandle scene = m_sceneColor;
    if (distorted && m_distortion && m_distortedColor)
    {
        commands.SetTexture(kSourceSlot, m_sceneColor);
        commands.SetTexture(kSecondSlot, m_distortion);
        FullScreenPass(commands, m_distortedColor, m_distortionPipeline, "Distortion");
        scene = m_distortedColor;
    }

    // 2. Bloom.
    rhi::TextureHandle bloomTexture = scene; // bound but not read without bloom
    if (bloom)
    {
        commands.SetTexture(kSourceSlot, scene);
        FullScreenPass(commands, m_bloomDown[0], m_prefilterPipeline, "BloomPrefilter");
        for (uint32_t level = 1; level < m_bloomLevels; ++level)
        {
            commands.SetTexture(kSourceSlot, m_bloomDown[level - 1]);
            FullScreenPass(commands, m_bloomDown[level], m_downsamplePipeline, "BloomDownsample");
        }
        bloomTexture = m_bloomDown[m_bloomLevels - 1];
        for (uint32_t level = m_bloomLevels - 1; level-- > 0;)
        {
            commands.SetTexture(kSourceSlot, bloomTexture);
            commands.SetTexture(kSecondSlot, m_bloomDown[level]);
            FullScreenPass(commands, m_bloomUp[level], m_upsamplePipeline, "BloomUpsample");
            bloomTexture = m_bloomUp[level];
        }
    }

    // 3. Composite into the swapchain.
    commands.SetTexture(kSourceSlot, scene);
    commands.SetTexture(kSecondSlot, bloomTexture);
    FullScreenPass(commands, {}, m_compositePipeline, "Composite");
}

} // namespace particles
