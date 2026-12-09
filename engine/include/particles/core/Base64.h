#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace particles {

// Standard Base64 (RFC 4648) with '=' padding. `lineLength` > 0 inserts a '\n' after every
// that many output characters, for readable text files.
std::string EncodeBase64(std::span<const uint8_t> data, size_t lineLength = 0);

// Decodes Base64, ignoring whitespace; false on any other invalid character or bad padding.
bool DecodeBase64(std::string_view text, std::vector<uint8_t>& data);

} // namespace particles
