#pragma once

#include "particles/core/Curve.h"
#include "particles/core/Image.h"
#include "particles/core/Math.h"
#include "particles/core/Mesh.h"
#include "particles/core/VectorField.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>

namespace particles {

// A parameter's names: `id` is stable and used in saved files (letters and digits, starts
// with a lowercase letter), `label` is what the editor shows and may change freely.
struct ParameterName
{
    std::string_view id;
    std::string_view label;
};

// One option of a choice parameter, named like a parameter.
struct ChoiceOption
{
    std::string_view id;
    std::string_view label;
};

// Allowed range and step of a float parameter, for editor sliders and spin boxes. Files may
// hold values outside it.
struct FloatHint
{
    float min = 0.0f;
    float max = 1.0f;
    float step = 0.01f;
};

// Reflection of editable parameters. Modules and asset settings describe their parameters by
// calling the visitor once per parameter with a reference to the value; the editor builds its
// widgets from these calls and the XML serializer reads or writes the values through them.
//
// References stay valid as long as the object that reported them, so a visitor that keeps them
// (like the editor's property table) must be rebuilt when that object is removed.
class ParameterVisitor
{
public:
    virtual ~ParameterVisitor() = default;

    ParameterVisitor(const ParameterVisitor&) = delete;
    ParameterVisitor& operator=(const ParameterVisitor&) = delete;

protected:
    ParameterVisitor() = default;

public:
    virtual void Float(const ParameterName& name, float& value, const FloatHint& hint) = 0;
    virtual void Range(const ParameterName& name, FloatRange& value, const FloatHint& hint) = 0;
    virtual void Vector(const ParameterName& name, Float3& value, const FloatHint& hint) = 0;
    virtual void UInt(const ParameterName& name, uint32_t& value, uint32_t min, uint32_t max) = 0;
    virtual void Bool(const ParameterName& name, bool& value) = 0;
    virtual void Text(const ParameterName& name, std::string& value) = 0;
    virtual void ColorValue(const ParameterName& name, Color& value) = 0;
    virtual void Curve(const ParameterName& name, FloatCurve& value, const FloatHint& valueHint) = 0;
    virtual void Gradient(const ParameterName& name, ColorGradient& value) = 0;
    virtual void Texture(const ParameterName& name, std::shared_ptr<const Image>& value) = 0;
    virtual void MeshValue(const ParameterName& name, std::shared_ptr<const Mesh>& value) = 0;
    virtual void VectorFieldValue(const ParameterName& name, std::shared_ptr<const VectorField>& value) = 0;

    // A choice between named options; `get` / `set` work with the option index.
    virtual void Choice(const ParameterName& name, std::span<const ChoiceOption> options, std::function<int()> get,
                        std::function<void(int)> set) = 0;

    // Choice over an enum whose values are 0, 1, ... in the order of `options`.
    template <typename E>
    void Enum(const ParameterName& name, E& value, std::span<const ChoiceOption> options)
    {
        static_assert(std::is_enum_v<E>);
        Choice(
            name, options, [&value] { return static_cast<int>(value); },
            [&value](int index) { value = static_cast<E>(index); });
    }
};

} // namespace particles
