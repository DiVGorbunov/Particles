#pragma once

#include <cstdint>

namespace particles::rhi {

// Typed reference to a device resource. A default-constructed handle is null.
// The generation lets the device detect handles to resources that were destroyed.
template <typename Tag>
struct Handle
{
    uint32_t index = 0;
    uint32_t generation = 0; // 0 = null handle

    constexpr bool IsValid() const { return generation != 0; }
    constexpr explicit operator bool() const { return IsValid(); }

    friend constexpr bool operator==(const Handle&, const Handle&) = default;
};

using BufferHandle = Handle<struct BufferTag>;
using ShaderHandle = Handle<struct ShaderTag>;
using PipelineHandle = Handle<struct PipelineTag>;
using TextureHandle = Handle<struct TextureTag>;

} // namespace particles::rhi
