/// @file
/// @brief What a designer sets of a layered animation, as one plain value, and its file.
/// @details `numbersOf` lists every number with its name, its range and what a tool calls it: the file and
/// the sliders are made from that list, so a new number is one line there.
///
/// The file is JSON with a version of its own and lists only what differs from the numbers built in, so that
/// saving, loading and saving again gives the same text. A file of an earlier version is converted as it is
/// read and is itself left as it was; one of a later version is refused.
///
/// @code
///   layers::Animation animation;                                   // the built-in numbers
///   animation.layers[layers::Layer::Spin].weight = .5;
///   animation.shapes[layers::ShapeName::Rise].head = 80;
///   layers::save(animation, "batter.animation.json");
///   animation = layers::load("batter.animation.json");
/// @endcode
#pragma once
#include "prkos/motion/layers/alive.hpp"
#include "prkos/motion/layers/balance.hpp"
#include "prkos/motion/layers/batArc.hpp"
#include "prkos/motion/layers/batLayer.hpp"
#include "prkos/motion/layers/contacts.hpp"
#include "prkos/motion/layers/facing.hpp"
#include "prkos/motion/layers/hair.hpp"
#include "prkos/motion/layers/inertia.hpp"
#include "prkos/motion/layers/layerList.hpp"
#include "prkos/motion/layers/leap.hpp"
#include "prkos/motion/layers/limits.hpp"
#include "prkos/motion/layers/shape.hpp"
#include "prkos/motion/layers/spin.hpp"
#include "prkos/motion/layers/state.hpp"
#include "prkos/motion/layers/swingBody.hpp"

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace prkos::layers {

/// @brief How long each change of shape takes, seconds: by what is entered.
struct TransitionTimes {
    double landing = .07; ///< Out of the air to the ground.
    double roll = .07;
    double pushOff = .07;
    double leap = .05; ///< Off one wall to the next.
    double tuck = .1;
    double rise = .12;
    double run = .13;
    double cartwheel = .14;
    double wall = .2;
    double idle = .16;
    double fall = .18;                                       ///< The top of a jump and the way down.
    double windUp = .06, contact = .045, followThrough = .1; ///< The three shapes of a strike,
    double afterSwing = .18;                                 ///< and back out of it.
    bool operator==(const TransitionTimes&) const = default;
};

struct Animation {
    LayerSettings layers;
    Shapes shapes;
    AirRules air;
    SpinRules spin;
    LeapRules leap;
    FacingRules facing;
    BatArcs arcs;
    StrikeRules strike;
    SwingShapes swings;
    SwingBodyRules swingBody;
    ContactRules contacts;
    HairRules hair;
    LimitRules limits;
    TransitionTimes transitions;
    InertiaRules inertia;
    AliveRules alive;
    BalanceRules balance;
    bool operator==(const Animation&) const = default;
};

/// @brief One number of an animation as a file names it and a slider shows it.
struct Number {
    double* value;
    std::string_view section;    ///< "shapes": a panel of its own.
    std::string_view group;      ///< "rise", or empty.
    std::string_view groupLabel; ///< "Going up".
    std::string_view key;        ///< "nearThigh".
    std::string_view label;      ///< "Near thigh".
    std::string_view unit;
    double minimum, maximum, step; ///< In the unit shown.
    double shownPer = 1;           ///< The shown value for each of the number's own unit.
};
/// @return Every number of the animation, by section and group, in a tool's order.
std::vector<Number> numbersOf(Animation& animation);
/// @return What a tool calls a section of the numbers ("Shapes in the air").
std::string_view sectionLabel(std::string_view section);

inline constexpr int animationFileVersion = 1;

/// @return The text of the file.
std::string toJson(const Animation& animation);
/// @param origin Names the text in an error. @throws std::runtime_error naming what is wrong.
Animation animationFromJson(std::string_view text, std::string_view origin = "text");

/// @brief Write the file in one go. @throws std::runtime_error when it cannot be written.
void save(const Animation& animation, const std::filesystem::path& path);
/// @throws std::runtime_error as `animationFromJson`, and when the file cannot be read.
Animation load(const std::filesystem::path& path);

} // namespace prkos::layers
