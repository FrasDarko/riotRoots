/// @file
/// @brief The rules by which the insides of buildings are lit, as data: which lights there are, and in which
/// rooms they hang where. A designer changes them in a file, not in code.
/// @details A plan is a JSON file (`assets/lighting/<name>.json`): named lights, and rules that hang them.
/// Every rule that fits a room adds its lights to it; a room that no rule fits stays dark. What a rule can
/// say of a place is one entry of `Place`; how each is laid out is one function in src/lightLayout.cpp.
///
/// @code
///   {
///     "lights": {"guide": {"shape": "point", "colour": [1, 0.6, 0.3], "strength": 0.7, "reachM": 3.5}},
///     "rules": [{"name": "way", "light": "guide", "place": "openings",
///                "rooms": {"underGround": true}, "everyM": 6, "offsetM": 0.5}]
///   }
/// @endcode
/// @code
///   const auto plan = prkos::interiors::LightPlan::load(assets / "lighting/default.json");
///   for (const auto& light : prkos::interiors::layOutLights(spaces, plan)) { ... }  // lightLayout.hpp
/// @endcode
#pragma once
#include "prkos/procgen/interiors/survey.hpp"

#include <array>
#include <filesystem>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace prkos::interiors {
enum class LightShape : std::uint8_t {
    Point, ///< Shines all round.
    Strip, ///< A level tube, shining all along it.
    Cone,  ///< Shines one way.
};
/// @brief One kind of light, as rules name it.
struct Light {
    std::string name;
    LightShape shape = LightShape::Point;
    std::array<float, 3> colour{1, .78f, .52f};
    double strength = 1, reachM = 4, radiusM = .05;
    double fogShare = 1; ///< How much of it the fog shows, 0 to 1.
    double lengthM{};    ///< Of a strip.
    /// Of a cone, as prkos::LampCone: from edge to edge; where it shines in the picture, 90 down; turned from
    /// there towards the rear wall; how deep it stands in its hood.
    double openingDeg = 60, headingDeg = 90, intoDepthDeg = 0, hoodM = 0;
    bool operator==(const Light&) const = default;
};
/// @brief Where in a room a rule hangs its lights.
enum class Place : std::uint8_t {
    Ceiling,     ///< `ceiling`: evenly along it, `offsetM` under it.
    Platforms,   ///< `platforms`: evenly along the underside of each, `offsetM` under it; see `everyM`.
    RearWall,    ///< `rearWall`: evenly along it, `offsetM` over the floor, beside windows and platforms.
    Shafts,      ///< `shafts`: evenly down a tunnel's steep parts, on their axis.
    Openings,    ///< `openings`: one in each doorway, `offsetM` under its top, and in each hatch.
    RoofWindows, ///< `roofWindows`: evenly over each window in the roof, `offsetM` over it, outdoors.
};
/// @brief Which rooms and tunnels a rule is for. What is not said does not matter.
struct Rooms {
    std::vector<Use> uses{}; ///< One of these; none: any.
    std::optional<bool> underGround{}, windowed{};
    std::array<double, 2> heightM{0, std::numeric_limits<double>::infinity()}; ///< As drawn, from and up to.
    std::array<double, 2> widthM{0, std::numeric_limits<double>::infinity()};
    /// Only where the other rules have hung nothing, neither inside nor in an opening of it: the last resort
    /// of a plan that leaves no room dark.
    bool unlit = false;
    /// @return Whether the rule is for this one, `unlit` aside.
    bool fit(const Space& space) const;
    bool operator==(const Rooms&) const = default;
};
struct Rule {
    std::string name; ///< Part of its lights' names: unlike any other rule's.
    std::string light;
    Place place{};
    Rooms rooms{};
    /// How far apart, about: one light for every so many metres, at least one. An opening, and a platform,
    /// nearer than this to another that the rule has lit stays without.
    double everyM = 6;
    double leastM = 0; ///< Nothing along a ceiling, a platform, a shaft or a window shorter than this.
    double offsetM = .8;
    double depthM = 0; ///< How far behind the plane characters move in; no further than the rear wall.
    bool operator==(const Rule&) const = default;
};
/// @brief The lights and the rules, valid.
struct LightPlan {
    std::vector<Light> lights;
    std::vector<Rule> rules;

    /// @return The light of this name; the plan's rules only name lights there are.
    const Light& light(std::string_view name) const;
    /// @brief Read a plan. Throws std::invalid_argument naming the light or the rule and what is wrong in
    /// it: an unknown field, a value outside its range, a light that is not there.
    static LightPlan parse(std::string_view json);
    /// @brief Read a UTF-8 file. Throws std::runtime_error when it cannot be read, else as parse(), with the
    /// file's name.
    static LightPlan load(const std::filesystem::path& path);
    bool operator==(const LightPlan&) const = default;
};
/// @return A use by its name in files: "room", "passage", "greenhouse", "powerPlant".
std::optional<Use> useOfName(std::string_view name);
std::string_view nameOf(Use use);
} // namespace prkos::interiors
