#pragma once

#include "particles/render/Renderer.h"

#include <memory>

namespace particles {

// Returns nullptr if the backend is not compiled into this build.
std::unique_ptr<IRenderer> CreateRenderer(RenderBackend backend);

} // namespace particles
