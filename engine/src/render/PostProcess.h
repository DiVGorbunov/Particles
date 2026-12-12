#pragma once

#include "particles/core/Math.h"
#include "particles/rhi/Handle.h"
#include "particles/rhi/Types.h"

#include <array>
#include <cstdint>

namespace particles {

struct PostProcessSettings;

namespace rhi {
class ICommandList;
class IDevice;
} // namespace rhi

// The render targets the scene is drawn into and the passes that turn them into the image on
// screen. Per frame, Prepare for the swapchain size; the Renderer draws the scene into
// GetSceneColor and GetSceneDepth (soft particles read GetDepthCopy, a copy of the opaque scene's
// depth) and distortion particles into GetDistortion; then Execute runs:
//   1. Distortion (when the frame has any): the scene color, shifted by the distortion buffer.
//   2. Bloom: a prefilter (exposure, soft threshold, Karis average against fireflies) into half
//      size, then downsamples to smaller and smaller levels (a 13-tap filter, as in Call of Duty:
//      Advanced Warfare) and upsamples back with a 3x3 tent, each level a blend of its own
//      downsample and the level below by the scatter.
//   3. Composite into the swapchain: exposure, bloom, tonemapping, vignette, sRGB encoding and
//      dithering against banding.
class PostProcess
{
public:
    PostProcess() = default;
    ~PostProcess();

    PostProcess(const PostProcess&) = delete;
    PostProcess& operator=(const PostProcess&) = delete;

    bool Init(rhi::IDevice& device);
    void Shutdown();

    // (Re)creates the targets for this size; false if they cannot be made (nothing is drawn).
    bool Prepare(Extent2D extent);

    rhi::TextureHandle GetSceneColor() const { return m_sceneColor; }
    rhi::TextureHandle GetSceneDepth() const { return m_sceneDepth; }
    rhi::TextureHandle GetDepthCopy() const { return m_depthCopy; }
    // Null where the device cannot render into float textures (no distortion then).
    rhi::TextureHandle GetDistortion() const { return m_distortion; }
    // The two targets of weighted blended OIT (kOitBlendState); null without float targets.
    rhi::TextureHandle GetOitAccumulation() const { return m_oitAccumulation; }
    rhi::TextureHandle GetOitWeights() const { return m_oitWeights; }

    // Blends what the OIT targets hold over the scene color; outside render passes.
    void ResolveOit(rhi::ICommandList& commands);

    // Outside render passes. `distorted`: the distortion buffer holds this frame's offsets.
    void Execute(rhi::ICommandList& commands, const PostProcessSettings& settings, bool distorted);

    // Passes run by the last Execute.
    uint32_t GetPassCount() const { return m_passCount; }

private:
    static constexpr uint32_t kMaxBloomLevels = 6;

    void DestroyTargets();
    void FullScreenPass(rhi::ICommandList& commands, rhi::TextureHandle target, rhi::PipelineHandle pipeline,
                        const char* name);

    rhi::IDevice* m_device = nullptr;
    rhi::Format m_colorFormat = rhi::Format::RGBA8Unorm;
    Extent2D m_extent;

    rhi::TextureHandle m_sceneColor;
    rhi::TextureHandle m_sceneDepth;
    rhi::TextureHandle m_depthCopy;
    rhi::TextureHandle m_distortion;
    rhi::TextureHandle m_distortedColor; // the scene color after distortion
    rhi::TextureHandle m_oitAccumulation;
    rhi::TextureHandle m_oitWeights;
    std::array<rhi::TextureHandle, kMaxBloomLevels> m_bloomDown{};
    std::array<rhi::TextureHandle, kMaxBloomLevels> m_bloomUp{}; // the last level has none
    uint32_t m_bloomLevels = 0;

    rhi::BufferHandle m_constants; // PostConstants
    rhi::ShaderHandle m_vertexShader;
    rhi::ShaderHandle m_distortionShader;
    rhi::ShaderHandle m_prefilterShader;
    rhi::ShaderHandle m_downsampleShader;
    rhi::ShaderHandle m_upsampleShader;
    rhi::ShaderHandle m_compositeShader;
    rhi::ShaderHandle m_oitResolveShader;
    rhi::PipelineHandle m_distortionPipeline;
    rhi::PipelineHandle m_prefilterPipeline;
    rhi::PipelineHandle m_downsamplePipeline;
    rhi::PipelineHandle m_upsamplePipeline;
    rhi::PipelineHandle m_compositePipeline;
    rhi::PipelineHandle m_oitResolvePipeline;

    uint32_t m_passCount = 0;
};

} // namespace particles
