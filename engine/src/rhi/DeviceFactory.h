#pragma once

#include "particles/rhi/Device.h"

#include <memory>

namespace particles::rhi {

// Returns nullptr if the backend is not compiled into this build.
std::unique_ptr<IDevice> CreateDevice(RenderBackend backend);

} // namespace particles::rhi
