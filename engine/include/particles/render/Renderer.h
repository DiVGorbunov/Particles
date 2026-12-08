#pragma once

#include "particles/render/RenderTypes.h"

#include <string>

namespace particles {

// Backend-agnostic renderer interface. One implementation per graphics API
// (WebGL2 for the web build, DX12 for the Windows build).
class IRenderer
{
public:
    virtual ~IRenderer() = default;

    virtual bool Init(const SurfaceDesc& surface) = 0;
    virtual void Shutdown() = 0;

    virtual void BeginFrame() = 0;
    virtual void Clear(const Color& color) = 0;
    virtual void EndFrame() = 0;

    virtual RenderBackend GetBackend() const = 0;
    virtual Extent2D GetSurfaceExtent() const = 0;

    // Human-readable description of the device/context, for logs and UI.
    virtual std::string GetDeviceDescription() const = 0;
};

} // namespace particles
