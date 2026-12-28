/// @file
/// @brief The way a tip means to take to its goal, as a picture and in words: over which gates and through
/// which rooms, what it heads for now, and why it does not get there.
/// @code
///   const auto way = atlas::rhizome::plannedWay(experiment);
///   for (const auto& crossing : way.crossings) { ... }        // from one room into the next
///   const auto reason = atlas::rhizome::whyNot(experiment);   // empty: nothing is wrong
/// @endcode
#pragma once
#include "atlas/rhizome/experiment.hpp"

namespace atlas::rhizome {
struct PlannedWay {
    struct Stop {
        rz::Instance instance{};
        Vec3 at{};                     ///< In the instance's frame.
        std::uint32_t gate = rz::none; ///< none: the tip, a contact or the goal.
    };
    /// @brief Where the way passes from one room into the next.
    struct Crossing {
        rz::Instance instance{};
        Vec3 at{};
        std::string from, to;
    };
    std::vector<Stop> stops; ///< The tip first, the goal last. Empty: no way leads there.
    std::vector<Crossing> crossings;
    std::string startRoom, room, goalRoom; ///< Where it was planted, where the tip is now, and the goal.
    bool hasGoal{};
    /// @return What the tip heads for: the next gate, or the goal. @pre There is a way.
    const Stop& next() const {
        return stops[1];
    }
};
/// @brief Costs one look at the gates of the tip's patch and what the way is long; no search.
PlannedWay plannedWay(const Experiment& experiment);
/// @return Why the tip does not get to its goal, or does not grow. Empty: it does.
std::string whyNot(const Experiment& experiment);
} // namespace atlas::rhizome
