#pragma once

#include "particles/core/Math.h"

#include <algorithm>
#include <initializer_list>
#include <span>
#include <utility>
#include <vector>

namespace particles {

// Piecewise-linear curve over normalized time [0, 1], e.g. a value over particle lifetime.
// Outside the first/last key the curve holds the end values; an empty curve yields T{}.
template <typename T>
class Curve
{
public:
    struct Key
    {
        float time = 0.0f;
        T value{};
    };

    Curve() = default;

    Curve(std::initializer_list<Key> keys)
        : m_keys(keys)
    {
        std::ranges::sort(m_keys, {}, &Key::time);
    }

    T Evaluate(float time) const
    {
        if (m_keys.empty())
        {
            return T{};
        }
        if (time <= m_keys.front().time)
        {
            return m_keys.front().value;
        }
        for (size_t i = 1; i < m_keys.size(); ++i)
        {
            const Key& next = m_keys[i];
            if (time < next.time)
            {
                const Key& previous = m_keys[i - 1];
                const float span = next.time - previous.time;
                const float t = span > 0.0f ? (time - previous.time) / span : 0.0f;
                return Lerp(previous.value, next.value, t);
            }
        }
        return m_keys.back().value;
    }

    std::span<const Key> GetKeys() const { return m_keys; }

    void SetKeys(std::vector<Key> keys)
    {
        m_keys = std::move(keys);
        std::ranges::sort(m_keys, {}, &Key::time);
    }

private:
    std::vector<Key> m_keys;
};

using FloatCurve = Curve<float>;
using ColorGradient = Curve<Color>;

} // namespace particles
