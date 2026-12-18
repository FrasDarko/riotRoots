/// @file
/// @brief A tuning panel in Dear ImGui: sliders from slider metadata, each with a reset to its default and a
/// mark while it differs from it, under collapsible headings with a "Defaults" button each.
/// @details The rules (range, step, comparison with the default, the value's text) are params.hpp's and
/// tested there; this header draws them. Call between `ImGui::Begin` and `End` of a window the tool owns.
///
/// A row: a dot while the value differs from its default, the label (its hint as a tooltip), the slider
/// with the value and unit written on it (Ctrl+click types a value), and a reset arrow while it differs.
/// A heading counts its changed rows ("Ground and air · 2 changed") and offers "Defaults" for them.
///
/// @code
///   // A table of sliders over a struct (prkos::platformer::paramSliders() is one), in groups:
///   std::vector<const prkos::platformer::ParamSlider*> wall = ...;        // or a span of sliders
///   if (toolkit::paramGroup("Wall", model.params, defaults.params, wall)) {
///       // model.params changed this frame
///   }
///
///   // One slider of a tool's own:
///   static constexpr toolkit::SliderSpec speedSpec{.label = "Speed", .minimum = 0, .maximum = 10,
///                                                  .step = 0.1, .unit = "m/s"};
///   toolkit::paramSlider(speedSpec, speedMps, 1.6);
/// @endcode
#pragma once
#include "toolkit/params.hpp"

#include <string_view>

namespace toolkit {

/// @brief Draw one slider row.
/// @param shown The value in the slider's units; set to the new value (stepped) when the row changes it.
/// @param shownDefault Its default, which the reset arrow restores.
/// @return Whether the value changed this frame.
bool paramSlider(const SliderSpec& spec, double& shown, double shownDefault);

/// @brief Open a collapsible group of rows.
/// @param changed How many of its rows differ from their defaults (written beside the title).
/// @return Whether the group is open; only then draw its rows and call `endParamGroup`.
bool beginParamGroup(std::string_view title, int changed, bool defaultOpen = true);
/// @brief The group's "Defaults" button, disabled while nothing in it is changed.
/// @return Whether it was pressed this frame.
bool paramGroupDefaults(int changed);
/// @brief Close a group `beginParamGroup` opened.
void endParamGroup();

/// @brief A group of rows over the members of `values`, from a table of sliders (or pointers to them).
/// @return Whether a value changed this frame.
template <class Values, class Table>
bool paramGroup(std::string_view title, Values& values, const Values& defaults, const Table& sliders,
                bool defaultOpen = true) {
    int changed = 0;
    for (const auto& element : sliders) {
        const auto& slider = sliderOf(element);
        changed += differs(specOf(slider), shownValue(slider, values), shownValue(slider, defaults)) ? 1 : 0;
    }
    if (!beginParamGroup(title, changed, defaultOpen)) {
        return false;
    }
    bool edited = false;
    if (paramGroupDefaults(changed)) {
        for (const auto& element : sliders) {
            resetValue(sliderOf(element), values, defaults);
        }
        edited = true;
    }
    for (const auto& element : sliders) {
        const auto& slider = sliderOf(element);
        double shown = shownValue(slider, values);
        if (paramSlider(specOf(slider), shown, shownValue(slider, defaults))) {
            setShownValue(slider, values, shown);
            edited = true;
        }
    }
    endParamGroup();
    return edited;
}

} // namespace toolkit
