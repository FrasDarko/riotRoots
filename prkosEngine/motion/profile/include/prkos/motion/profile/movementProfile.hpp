/// @file
/// @brief What a character can do, measured on its real controller: the lengths, speeds and times that a
/// level is made to, and the file that carries them from a workbench to a level editor.
/// @details Lengths are metres, times seconds, speeds metres a second; a positive height is always up,
/// whatever way a program's y axis points. Every measure has a symbol (JD), a key in the file
/// (`jumpDistance`) and a place in one table (`measures`), which both tools read: there is no second list.
/// A measure the profile lacks was not measured, or the character cannot do it; nothing fills it in.
///
/// @code
///   using prkos::profile::Measure;
///   prkos::profile::MovementProfile her = prkos::profile::load("batter.json");
///   double gap = .65 * her.at(Measure::JD);             // required: there in every valid profile
///   if (auto high = her[Measure::DJH]) { ... }          // optional
///   std::optional<double> up = her.reach(.7);           // how far a running jump gets 0.7 m higher
/// @endcode
#pragma once
#include <array>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace prkos::profile {

/// Where in the asset folder the profile is that programs start with, if there is one: the abilities of the
/// character as it moves by default.
inline constexpr std::string_view defaultPlace = "movement/movement-profile.json";

/// @brief What a profile may hold, by the symbols designers use.
enum class Measure {
    H,   ///< The character's height.
    W,   ///< The width of its collision box in the neutral stance.
    WS,  ///< Walking speed.
    RS,  ///< Running speed.
    AD,  ///< The run from standing to 95 % of the running speed.
    BD,  ///< The way from letting go at full run to under 5 % of it.
    JH,  ///< The rise of a jump with the button held.
    MJH, ///< The rise of the shortest press.
    JD,  ///< How far a held jump from a full run carries at the height it left from.
    JT,  ///< How long that takes.
    SJD, ///< The same distance from standing.
    DJH, ///< The most a jump and a second one in the air rise.
    DJD, ///< The most they carry from a full run; not necessarily the same flight as DJH.
    WJH, ///< The rise of a jump off a wall.
    WJD, ///< How far from the wall it carries at the height it left from.
    GRX, ///< How far aside a ledge can be caught.
    GRY, ///< How far above.
};
inline constexpr std::size_t measureCount = 17;

enum class Quantity { Length, Speed, Time };

/// @brief A measure as files and tools name it.
struct MeasureInfo {
    Measure measure;
    std::string_view symbol; ///< "JD"
    std::string_view key;    ///< In the file: "jumpDistance".
    std::string_view label;  ///< "Running jump, distance"
    Quantity quantity;
    bool required;  ///< Every valid profile has it.
    bool mayBeZero; ///< A character may start and stop at once.
};
/// @return Every measure, in the order of `Measure` and of the file.
std::span<const MeasureInfo, measureCount> measures();
const MeasureInfo& info(Measure measure);
/// @return "m", "m/s" or "s".
std::string_view unitOf(Quantity quantity);

/// @brief How far a held jump from a full run has carried when it comes down through a height.
struct ReachSample {
    double dy = 0; ///< Over the height it left from, metres; positive is up.
    double dx = 0; ///< Along, metres.
    bool operator==(const ReachSample&) const = default;
};

/// How far the sample at dy 0 may lie from JD, metres (or 2 % of JD if that is more): both are one flight,
/// read between two steps of the simulation.
inline constexpr double reachToleranceM = .05;

/// @brief The measured abilities of one character.
struct MovementProfile {
    std::array<std::optional<double>, measureCount> values{};
    /// By rising dy; empty when it was not measured.
    std::vector<ReachSample> jumpReachByHeight;

    std::optional<double> operator[](Measure measure) const {
        return values[static_cast<std::size_t>(measure)];
    }
    void set(Measure measure, double value) {
        values[static_cast<std::size_t>(measure)] = value;
    }
    /// @return The measure. @throws std::invalid_argument, naming it, where the profile lacks it.
    double at(Measure measure) const;
    /// @return How far a held jump from a full run carries to a landing `dy` metres higher (lower when
    /// negative), between the two samples around it; nothing outside what was measured.
    std::optional<double> reach(double dy) const;
    /// @brief Check that every required measure is there, every value finite and positive (the runs to speed
    /// and to a stop, and optional measures, may be 0) and the reach table in order and in line with JD.
    /// @throws std::invalid_argument naming the first field that is wrong.
    void validate() const;

    bool operator==(const MovementProfile&) const = default;
};

/// @brief A profile from its JSON text. Keys it does not know are ignored.
/// @param origin Named in the error messages, such as a file's path.
/// @throws std::runtime_error for text that is no valid profile, naming `origin` and the field.
MovementProfile parse(std::string_view json, std::string_view origin = "profile");
/// @return The profile as JSON text, its values to a thousandth of a millimetre.
std::string serialize(const MovementProfile& profile);
/// @throws std::runtime_error for a file that is missing or no valid profile.
MovementProfile load(const std::filesystem::path& path);
/// @brief Check the profile and write it, replacing the file in one step.
/// @throws std::invalid_argument for an invalid profile, std::runtime_error when it cannot be written.
void save(const MovementProfile& profile, const std::filesystem::path& path);

} // namespace prkos::profile
