/// @file
/// @brief Parameters as a tuning panel shows them: a slider's range, step and unit, and the head-less rules
/// of stepping, comparing with the default and writing the value (the panel itself: paramPanel.hpp).
/// @details A tunable number is shown in the unit a person reads (metres, centimetres, degrees) and kept in
/// whatever unit its code uses. `SliderSpec` describes the slider; `stepped` holds a value to its range and
/// step; `differs` says whether a value shows differently from the default; `formatValue` writes it.
///
/// Tables of sliders over the members of a tuning struct - `prkos::platformer::paramSliders()` is the
/// pattern: a member pointer, a label, a range, a step, the member's units per shown unit and the unit's
/// name - are read through `specOf`, `shownValue` and `setShownValue`, which take any such slider type
/// (and one with `shown(values)` / `set(values, shown)` of its own).
///
/// @code
///   using namespace toolkit;
///   prkos::platformer::Params params, defaults;
///   for (const prkos::platformer::ParamSlider& s : prkos::platformer::paramSliders()) {
///       const SliderSpec spec = specOf(s);                       // "Run speed", 1..12, step 0.1, "m/s"
///       double shown = shownValue(s, params);                    // 9.6
///       setShownValue(s, params, stepped(spec, shown + 0.04));   // 9.6 again: held to the step
///       bool changed = differs(spec, shownValue(s, params), shownValue(s, defaults));
///   }
/// @endcode
#pragma once
#include <string>
#include <string_view>
#include <type_traits>

namespace toolkit {

/// @brief A slider as a person reads it.
struct SliderSpec {
    std::string_view label{};
    double minimum = 0;
    double maximum = 1;
    double step = 0;         ///< The slider's resolution; 0 is continuous.
    std::string_view unit{}; ///< "m/s", "°", "" for a plain number.
    int decimals = -1;       ///< Shown decimals; -1: as the step needs (`decimalsFor`).
    std::string_view hint{}; ///< A tooltip; empty for none.
};

/// @return The decimals a step needs, as the prototype's panels show them: none for a step of 1 or more,
/// one down to 0.1, two below.
constexpr int decimalsFor(double step) {
    return step >= 1 ? 0 : step >= 0.1 ? 1 : 2;
}
/// @return The decimals a slider shows.
constexpr int decimalsOf(const SliderSpec& spec) {
    return spec.decimals >= 0 ? spec.decimals : decimalsFor(spec.step);
}

/// @return The value held within the slider's range and rounded to its step, counted from the minimum.
double stepped(const SliderSpec& spec, double value);

/// @return Whether two values look different on the slider: more than half its last shown decimal apart.
bool differs(const SliderSpec& spec, double value, double reference);

/// @return The value as the slider shows it, with its unit: "9.6 m/s".
std::string formatValue(const SliderSpec& spec, double value);

/// @brief The `SliderSpec` of a slider of a table (label, minimum, maximum, step, unit).
template <class Slider> SliderSpec specOf(const Slider& slider) {
    SliderSpec spec{slider.label, slider.minimum, slider.maximum, slider.step, slider.unit};
    if constexpr (requires { slider.decimals(); }) {
        spec.decimals = slider.decimals();
    }
    return spec;
}

/// @return A table slider's value in its display unit.
template <class Slider, class Values> double shownValue(const Slider& slider, const Values& values) {
    if constexpr (requires { slider.shown(values); }) {
        return slider.shown(values);
    } else {
        return values.*(slider.member) / slider.unitsPerDisplayUnit;
    }
}

/// @brief Set a table slider's member from a value in its display unit.
template <class Slider, class Values> void setShownValue(const Slider& slider, Values& values, double shown) {
    if constexpr (requires { slider.set(values, shown); }) {
        slider.set(values, shown);
    } else {
        values.*(slider.member) = shown * slider.unitsPerDisplayUnit;
    }
}

/// @brief Set a table slider's member back to its value in `defaults`.
template <class Slider, class Values>
void resetValue(const Slider& slider, Values& values, const Values& defaults) {
    if constexpr (requires { slider.set(values, slider.shown(defaults)); }) {
        slider.set(values, slider.shown(defaults));
    } else {
        values.*(slider.member) = defaults.*(slider.member);
    }
}

/// @return The slider an element of a table refers to: itself, or what a pointer points at.
template <class Element> const auto& sliderOf(const Element& element) {
    if constexpr (std::is_pointer_v<Element>) {
        return *element;
    } else {
        return element;
    }
}

} // namespace toolkit
