#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace particles {

// Decoded image in CPU memory: 8-bit RGBA, rows top to bottom, tightly packed.
// The engine does not decode files; the host application loads images (the editor uses Qt)
// and hands them over in this form. Renderers create GPU textures from it on first use.
struct Image
{
    std::string name;
    uint32_t width = 0;
    uint32_t height = 0;
    std::vector<uint8_t> pixels; // width * height * 4 bytes

    // The encoded file (PNG, JPEG, ...) the pixels were decoded from, kept so assets can be
    // saved with the original file; empty for images made in memory.
    std::vector<uint8_t> sourceFile;

    bool IsValid() const
    {
        return width > 0 && height > 0 && pixels.size() == static_cast<size_t>(width) * height * 4;
    }
};

// Decodes an image file (PNG, JPEG, ...) for the engine, which has no image decoders of its own:
// loaders that find images embedded in files (particle system XML, FBX models) ask the host.
// Returns nullptr when the data is not a readable image.
using ImageDecoder = std::function<std::shared_ptr<Image>(std::string_view name, std::span<const uint8_t> data)>;

} // namespace particles
