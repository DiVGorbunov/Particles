#pragma once

#include "particles/core/Curve.h"
#include "particles/core/Image.h"
#include "particles/core/Math.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>

namespace particles {

// Allowed range and step of a float parameter (editor sliders and spin boxes use it).
struct FloatHint
{
    float min = 0.0f;
    float max = 1.0f;
    float step = 0.01f;
};

// Reflection of editable parameters. Modules and asset settings describe their parameters by
// calling the visitor once per parameter with a reference to the value; an editor builds its
// widgets from these calls and writes the values back through the references.
//
// References stay valid as long as the object that reported them, so a visitor that keeps them
// (like the editor's property table) must be rebuilt when that object is removed.
class ParameterVisitor
{
public:
    virtual ~ParameterVisitor() = default;

    virtual void Float(std::string_view name, float& value, const FloatHint& hint) = 0;
    virtual void Range(std::string_view name, FloatRange& value, const FloatHint& hint) = 0;
    virtual void Vector(std::string_view name, Float3& value, const FloatHint& hint) = 0;
    virtual void UInt(std::string_view name, uint32_t& value, uint32_t min, uint32_t max) = 0;
    virtual void Bool(std::string_view name, bool& value) = 0;
    virtual void Text(std::string_view name, std::string& value) = 0;
    virtual void ColorValue(std::string_view name, Color& value) = 0;
    virtual void Curve(std::string_view name, FloatCurve& value, const FloatHint& valueHint) = 0;
    virtual void Gradient(std::string_view name, ColorGradient& value) = 0;
    virtual void Texture(std::string_view name, std::shared_ptr<const Image>& value) = 0;

    // A choice between named options; `get` / `set` work with the option index.
    virtual void Choice(std::string_view name, std::span<const std::string_view> options, std::function<int()> get,
                        std::function<void(int)> set) = 0;

    // Choice over an enum whose values are 0, 1, ... in the order of `options`.
    template <typename E>
    void Enum(std::string_view name, E& value, std::span<const std::string_view> options)
    {
        static_assert(std::is_enum_v<E>);
        Choice(
            name, options, [&value] { return static_cast<int>(value); },
            [&value](int index) { value = static_cast<E>(index); });
    }
};

} // namespace particles
