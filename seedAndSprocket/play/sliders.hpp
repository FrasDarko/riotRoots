/// @file
/// @brief How a tuning tool shows a number or a switch of one of the play library's tunings.
/// @details Every tunable of the library is a plain struct with default member values; each comes with a
/// list of `Slider`s (and `Toggle`s) in the order the prototype's panels show them, the way
/// `prkos::platformer::paramSliders` describes the body's parameters. A member keeps the library's units
/// (game units of 4 cm, seconds); a slider shows it in the units a person reads (metres, centimetres,
/// milliseconds) through `unitsPerDisplayUnit`. Its `key` stays when its label is reworded.
///
/// @code
///   using namespace seedAndSprocket::play;
///   ThrowTuning pitch;
///   for (const Slider<ThrowTuning>& s : throwSliders()) {
///       double shown = s.shown(pitch);             // "0.65" for "Ahead of her", m
///       s.set(pitch, shown + s.step);              // one step up
///   }
/// @endcode
#pragma once
#include <cmath>
#include <string_view>

namespace seedAndSprocket::play {

/// @brief One number of a tuning struct `T` as a tool's slider shows it.
template <typename T> struct Slider {
    double T::* member = nullptr; ///< The number, or
    int T::* whole = nullptr;     ///< a whole number (shown with no decimals).
    std::string_view key;         ///< Stable identifier, for files and tests (camelCase, the member's name).
    std::string_view label;       ///< The slider's caption.
    double minimum = 0;           ///< Lowest value, in display units.
    double maximum = 1;           ///< Highest value, in display units.
    double step = 0.01;           ///< The slider's step, in display units.
    double unitsPerDisplayUnit = 1; ///< The member's value is the shown value times this.
    std::string_view unit;          ///< The display unit's name ("" for a plain number).

    /// @return How many decimals the shown value needs for its step.
    constexpr int decimals() const {
        return step >= 1 ? 0 : step >= 0.1 ? 1 : 2;
    }
    /// @return The member's value in display units.
    double shown(const T& tuning) const {
        return (member ? tuning.*member : static_cast<double>(tuning.*whole)) / unitsPerDisplayUnit;
    }
    /// @brief Set the member from a value in display units (a whole number is rounded).
    void set(T& tuning, double shownValue) const {
        if (member) {
            tuning.*member = shownValue * unitsPerDisplayUnit;
        } else {
            tuning.*whole = static_cast<int>(std::lround(shownValue * unitsPerDisplayUnit));
        }
    }
};

/// @brief A switch of a tuning struct `T` as a tool's check box shows it.
template <typename T> struct Toggle {
    bool T::* member = nullptr;
    std::string_view key; ///< Stable identifier, for files and tests (camelCase, the member's name).
    std::string_view label;
};

/// @brief A number slider (shorthand for the tables).
template <typename T>
constexpr Slider<T> slider(double T::* member, std::string_view key, std::string_view label, double minimum,
                           double maximum, double step, double unitsPerDisplayUnit, std::string_view unit) {
    return {member, nullptr, key, label, minimum, maximum, step, unitsPerDisplayUnit, unit};
}
/// @brief A whole-number slider.
template <typename T>
constexpr Slider<T> wholeSlider(int T::* member, std::string_view key, std::string_view label, double minimum,
                                double maximum, std::string_view unit) {
    return {nullptr, member, key, label, minimum, maximum, 1, 1, unit};
}

} // namespace seedAndSprocket::play
