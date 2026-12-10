#include "particles/core/VectorField.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <format>
#include <string>

namespace particles {

namespace {

// --- Sampling ------------------------------------------------------------------------------

// The two cells around a normalized coordinate along one axis, and the weight of the second.
struct AxisCells
{
    uint32_t first = 0;
    uint32_t second = 0;
    float weight = 0.0f;
};

AxisCells GetAxisCells(float u, uint32_t size, bool tile)
{
    const float x = u * static_cast<float>(size) - 0.5f; // cell centers at whole numbers
    const float base = std::floor(x);
    const auto first = static_cast<int64_t>(base);
    const auto count = static_cast<int64_t>(size);
    const auto place = [&](int64_t index) {
        return static_cast<uint32_t>(tile ? ((index % count) + count) % count : std::clamp<int64_t>(index, 0, count - 1));
    };
    return { place(first), place(first + 1), x - base };
}

// --- Periodic gradient noise (Perlin) --------------------------------------------------------

uint32_t Hash(uint32_t x, uint32_t y, uint32_t z, uint32_t seed)
{
    uint32_t hash = seed * 0x9E3779B9u;
    hash ^= x * 0x85EBCA6Bu;
    hash = (hash << 13) | (hash >> 19);
    hash ^= y * 0xC2B2AE35u;
    hash = (hash << 13) | (hash >> 19);
    hash ^= z * 0x27D4EB2Fu;
    // Murmur3 finalizer.
    hash ^= hash >> 16;
    hash *= 0x85EBCA6Bu;
    hash ^= hash >> 13;
    hash *= 0xC2B2AE35u;
    hash ^= hash >> 16;
    return hash;
}

// Perlin's 12 edge gradients.
constexpr std::array<Float3, 12> kGradients = { {
    { 1, 1, 0 }, { -1, 1, 0 }, { 1, -1, 0 }, { -1, -1, 0 },
    { 1, 0, 1 }, { -1, 0, 1 }, { 1, 0, -1 }, { -1, 0, -1 },
    { 0, 1, 1 }, { 0, -1, 1 }, { 0, 1, -1 }, { 0, -1, -1 },
} };

float Fade(float t)
{
    return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
}

// Gradient noise of period `period` lattice cells on every axis, about -1..1.
float PeriodicNoise(const Float3& p, uint32_t period, uint32_t seed)
{
    const float fx = std::floor(p.x);
    const float fy = std::floor(p.y);
    const float fz = std::floor(p.z);
    const Float3 local = { p.x - fx, p.y - fy, p.z - fz };
    const auto wrap = [period](float cell, int offset) {
        const auto count = static_cast<int64_t>(period);
        return static_cast<uint32_t>(((static_cast<int64_t>(cell) + offset) % count + count) % count);
    };

    float corners[2][2][2];
    for (int dz = 0; dz < 2; ++dz)
    {
        for (int dy = 0; dy < 2; ++dy)
        {
            for (int dx = 0; dx < 2; ++dx)
            {
                const Float3& gradient = kGradients[Hash(wrap(fx, dx), wrap(fy, dy), wrap(fz, dz), seed) % 12];
                const Float3 offset = { local.x - static_cast<float>(dx), local.y - static_cast<float>(dy),
                                        local.z - static_cast<float>(dz) };
                corners[dz][dy][dx] = Dot(gradient, offset);
            }
        }
    }
    const float u = Fade(local.x);
    const float v = Fade(local.y);
    const float w = Fade(local.z);
    const auto lerp2 = [&](int dz) {
        return Lerp(Lerp(corners[dz][0][0], corners[dz][0][1], u), Lerp(corners[dz][1][0], corners[dz][1][1], u), v);
    };
    return Lerp(lerp2(0), lerp2(1), w);
}

// Curl of a vector potential made of three independent noises: a divergence-free flow, so
// particles swirl without bunching up or spreading out.
Float3 CurlNoise(const Float3& p, uint32_t period, uint32_t seed)
{
    constexpr float h = 1e-3f;
    const auto potential = [&](int channel, const Float3& at) {
        return PeriodicNoise(at, period, seed * 3u + static_cast<uint32_t>(channel));
    };
    const auto derivative = [&](int channel, const Float3& axis) {
        return (potential(channel, p + axis * h) - potential(channel, p - axis * h)) / (2.0f * h);
    };
    const Float3 dx = { 1, 0, 0 };
    const Float3 dy = { 0, 1, 0 };
    const Float3 dz = { 0, 0, 1 };
    return {
        derivative(2, dy) - derivative(1, dz),
        derivative(0, dz) - derivative(2, dx),
        derivative(1, dx) - derivative(0, dy),
    };
}

// A tornado around +Y: air spirals in near the bottom of the box (y = -1), climbs the core and
// spreads out at the top (y = 1). The swirl is a Rankine vortex (solid rotation inside the core,
// falling off outside it) whose core widens with height.
Float3 Vortex(const Float3& p)
{
    const float height = std::clamp((p.y + 1.0f) * 0.5f, 0.0f, 1.0f); // 0 at the bottom, 1 at the top
    const float core = 0.12f + 0.3f * height;
    const float radius = std::sqrt(p.x * p.x + p.z * p.z);
    const float lift = 0.2f + 0.8f * std::exp(-(radius * radius) / (core * core));
    if (radius < 1e-6f)
    {
        return { 0.0f, lift, 0.0f };
    }
    const Float3 outward = { p.x / radius, 0.0f, p.z / radius };
    const Float3 around = { -outward.z, 0.0f, outward.x }; // counter-clockwise seen from above
    const float swirl = radius < core ? radius / core : core / radius;
    // Inflow below, outflow above; none on the axis itself.
    const float radial = (height - 0.55f) * 0.8f * std::min(radius / core, 1.0f);
    return around * swirl + outward * radial + Float3{ 0.0f, lift, 0.0f };
}

std::string FormatNumber(float value)
{
    char buffer[32];
    const auto [end, error] = std::to_chars(buffer, buffer + sizeof(buffer), value);
    return error == std::errc() ? std::string(buffer, end) : std::string("0");
}

} // namespace

bool VectorField::IsValid() const
{
    const auto inRange = [](uint32_t size) { return size >= 1 && size <= kMaxSize; };
    return inRange(sizeX) && inRange(sizeY) && inRange(sizeZ) &&
           vectors.size() == static_cast<size_t>(sizeX) * sizeY * sizeZ && boundsMax.x > boundsMin.x &&
           boundsMax.y > boundsMin.y && boundsMax.z > boundsMin.z;
}

Float3 VectorField::Sample(const Float3& uvw, bool tileX, bool tileY, bool tileZ) const
{
    if (!IsValid() || !std::isfinite(uvw.x) || !std::isfinite(uvw.y) || !std::isfinite(uvw.z))
    {
        return {};
    }
    const AxisCells x = GetAxisCells(uvw.x, sizeX, tileX);
    const AxisCells y = GetAxisCells(uvw.y, sizeY, tileY);
    const AxisCells z = GetAxisCells(uvw.z, sizeZ, tileZ);
    const auto row = [&](uint32_t cy, uint32_t cz) { return Lerp(At(x.first, cy, cz), At(x.second, cy, cz), x.weight); };
    const auto slice = [&](uint32_t cz) { return Lerp(row(y.first, cz), row(y.second, cz), y.weight); };
    return Lerp(slice(z.first), slice(z.second), z.weight);
}

VectorFieldLoadResult LoadFga(std::span<const uint8_t> file, std::string_view name)
{
    VectorFieldLoadResult result;
    const std::string text(file.begin(), file.end()); // null-terminated for strtof
    const char* cursor = text.c_str();
    const char* const end = cursor + text.size();
    size_t numbersRead = 0;
    const auto next = [&](float& value) {
        while (cursor < end && (*cursor == ',' || *cursor == ';' || std::isspace(static_cast<unsigned char>(*cursor))))
        {
            ++cursor;
        }
        if (cursor >= end)
        {
            return false;
        }
        char* stop = nullptr;
        value = std::strtof(cursor, &stop);
        if (stop == cursor || !std::isfinite(value))
        {
            return false;
        }
        cursor = stop;
        ++numbersRead;
        return true;
    };

    float header[9];
    for (float& value : header)
    {
        if (!next(value))
        {
            result.error = std::format("number {} of the header (grid size and box) is missing or not a number",
                                       numbersRead + 1);
            return result;
        }
    }

    auto field = std::make_shared<VectorField>();
    field->name = name;
    uint32_t* sizes[] = { &field->sizeX, &field->sizeY, &field->sizeZ };
    for (int axis = 0; axis < 3; ++axis)
    {
        const float size = header[axis];
        if (size < 1.0f || size > static_cast<float>(VectorField::kMaxSize) || size != std::floor(size))
        {
            result.error = std::format("the grid size must be whole numbers from 1 to {}, not {} x {} x {}",
                                       VectorField::kMaxSize, header[0], header[1], header[2]);
            return result;
        }
        *sizes[axis] = static_cast<uint32_t>(size);
    }
    field->boundsMin = { header[3], header[4], header[5] };
    field->boundsMax = { header[6], header[7], header[8] };
    if (!(field->boundsMax.x > field->boundsMin.x && field->boundsMax.y > field->boundsMin.y &&
          field->boundsMax.z > field->boundsMin.z))
    {
        result.error = "the box maximum must be larger than its minimum on every axis";
        return result;
    }

    const size_t count = static_cast<size_t>(field->sizeX) * field->sizeY * field->sizeZ;
    field->vectors.resize(count);
    for (size_t i = 0; i < count; ++i)
    {
        Float3& vector = field->vectors[i];
        if (!next(vector.x) || !next(vector.y) || !next(vector.z))
        {
            result.error = std::format("expected {} vectors for a {} x {} x {} grid, read {}", count, field->sizeX,
                                       field->sizeY, field->sizeZ, i);
            return result;
        }
    }
    field->sourceFile.assign(file.begin(), file.end());
    result.field = std::move(field);
    return result;
}

std::string SaveFga(const VectorField& field)
{
    std::string text = std::format("{},{},{},\n", field.sizeX, field.sizeY, field.sizeZ);
    const auto appendVector = [&text](const Float3& v) {
        text += FormatNumber(v.x) + ',' + FormatNumber(v.y) + ',' + FormatNumber(v.z) + ",\n";
    };
    appendVector(field.boundsMin);
    appendVector(field.boundsMax);
    for (const Float3& vector : field.vectors)
    {
        appendVector(vector);
    }
    return text;
}

std::shared_ptr<VectorField> GenerateVectorField(const VectorFieldGenerator& generator)
{
    auto field = std::make_shared<VectorField>();
    const uint32_t size = std::clamp(generator.resolution, 2u, VectorField::kMaxSize);
    field->name = std::string(GetVectorFieldPatternLabel(generator.pattern));
    field->sizeX = field->sizeY = field->sizeZ = size;
    field->boundsMin = { -1.0f, -1.0f, -1.0f };
    field->boundsMax = { 1.0f, 1.0f, 1.0f };
    field->generator = generator;
    field->vectors.resize(static_cast<size_t>(size) * size * size);

    const uint32_t period = std::max(generator.frequency, 1u);
    float longest = 0.0f;
    for (uint32_t z = 0; z < size; ++z)
    {
        for (uint32_t y = 0; y < size; ++y)
        {
            for (uint32_t x = 0; x < size; ++x)
            {
                // The cell center, 0..1 in the box.
                const Float3 uvw = { (static_cast<float>(x) + 0.5f) / static_cast<float>(size),
                                     (static_cast<float>(y) + 0.5f) / static_cast<float>(size),
                                     (static_cast<float>(z) + 0.5f) / static_cast<float>(size) };
                Float3 vector;
                switch (generator.pattern)
                {
                case VectorFieldPattern::CurlNoise:
                    vector = CurlNoise(uvw * static_cast<float>(period), period, generator.seed);
                    break;
                case VectorFieldPattern::Vortex:
                    vector = Vortex(uvw * 2.0f - Float3{ 1.0f, 1.0f, 1.0f });
                    break;
                }
                field->vectors[(z * size + y) * size + x] = vector;
                longest = std::max(longest, Length(vector));
            }
        }
    }
    if (longest > 0.0f)
    {
        for (Float3& vector : field->vectors)
        {
            vector *= 1.0f / longest;
        }
    }
    return field;
}

std::string_view GetVectorFieldPatternId(VectorFieldPattern pattern)
{
    switch (pattern)
    {
    case VectorFieldPattern::CurlNoise: return "CurlNoise";
    case VectorFieldPattern::Vortex:    return "Vortex";
    }
    return "";
}

std::optional<VectorFieldPattern> FindVectorFieldPattern(std::string_view id)
{
    for (const VectorFieldPattern pattern : { VectorFieldPattern::CurlNoise, VectorFieldPattern::Vortex })
    {
        if (GetVectorFieldPatternId(pattern) == id)
        {
            return pattern;
        }
    }
    return std::nullopt;
}

std::string_view GetVectorFieldPatternLabel(VectorFieldPattern pattern)
{
    switch (pattern)
    {
    case VectorFieldPattern::CurlNoise: return "Curl noise";
    case VectorFieldPattern::Vortex:    return "Vortex";
    }
    return "Vector field";
}

} // namespace particles
