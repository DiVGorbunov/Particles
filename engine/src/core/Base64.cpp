#include "particles/core/Base64.h"

namespace particles {

namespace {

constexpr char kAlphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

int DecodeChar(char c)
{
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

} // namespace

std::string EncodeBase64(std::span<const uint8_t> data, size_t lineLength)
{
    std::string text;
    text.reserve((data.size() + 2) / 3 * 4 + (lineLength ? data.size() / lineLength + 1 : 0));
    size_t column = 0;
    const auto put = [&](char c) {
        if (lineLength && column == lineLength)
        {
            text += '\n';
            column = 0;
        }
        text += c;
        ++column;
    };

    size_t i = 0;
    for (; i + 3 <= data.size(); i += 3)
    {
        const uint32_t bits = (uint32_t(data[i]) << 16) | (uint32_t(data[i + 1]) << 8) | data[i + 2];
        put(kAlphabet[(bits >> 18) & 63]);
        put(kAlphabet[(bits >> 12) & 63]);
        put(kAlphabet[(bits >> 6) & 63]);
        put(kAlphabet[bits & 63]);
    }
    const size_t rest = data.size() - i;
    if (rest > 0)
    {
        const uint32_t bits = (uint32_t(data[i]) << 16) | (rest == 2 ? uint32_t(data[i + 1]) << 8 : 0);
        put(kAlphabet[(bits >> 18) & 63]);
        put(kAlphabet[(bits >> 12) & 63]);
        put(rest == 2 ? kAlphabet[(bits >> 6) & 63] : '=');
        put('=');
    }
    return text;
}

bool DecodeBase64(std::string_view text, std::vector<uint8_t>& data)
{
    data.clear();
    data.reserve(text.size() / 4 * 3);
    uint32_t bits = 0;
    int count = 0;   // sextets collected in `bits`
    int padding = 0; // '=' seen
    for (const char c : text)
    {
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
        {
            continue;
        }
        if (c == '=')
        {
            ++padding;
            continue;
        }
        const int value = DecodeChar(c);
        if (value < 0 || padding > 0)
        {
            return false; // invalid character, or data after padding
        }
        bits = (bits << 6) | static_cast<uint32_t>(value);
        if (++count == 4)
        {
            data.push_back(static_cast<uint8_t>(bits >> 16));
            data.push_back(static_cast<uint8_t>(bits >> 8));
            data.push_back(static_cast<uint8_t>(bits));
            bits = 0;
            count = 0;
        }
    }
    // A final group of 2 or 3 sextets carries 1 or 2 bytes.
    if (count == 2 && padding <= 2)
    {
        data.push_back(static_cast<uint8_t>(bits >> 4));
    }
    else if (count == 3 && padding <= 1)
    {
        data.push_back(static_cast<uint8_t>(bits >> 10));
        data.push_back(static_cast<uint8_t>(bits >> 2));
    }
    else if (count != 0 || padding != 0)
    {
        return false;
    }
    return true;
}

} // namespace particles
