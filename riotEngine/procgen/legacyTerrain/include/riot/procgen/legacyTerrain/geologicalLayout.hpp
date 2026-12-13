#pragma once
/// @file
/// @brief Internal metric profiles and bearing intervals shared by the geological planners.
#include "riot/procgen/legacyTerrain/profile.hpp"
#include "riot/procgen/legacyTerrain/rockComposition.hpp"
#include <numeric>
#include <set>
namespace riot::legacyTerrain::layout {
using organic::Id;
using organic::Path;
/// @brief Horizontal world interval in metres.
struct Span {
    double left, right;
    double width() const {
        return right - left;
    }
    double middle() const {
        return std::midpoint(left, right);
    }
};
inline Span footprint(const Path& route) {
    return {route.points.front().x, route.points.back().x};
}
inline Span overlap(Span a, Span b) {
    return {std::max(a.left, b.left), std::min(a.right, b.right)};
}
inline double height(const Path& p, double x) {
    return profileHeight(p.points, x);
}

/// @brief Candidate bearing and optional local interpretation for one borrowed crest.
struct Walk {
    const Path* cap;
    const Path* receiver;
    double cost;
    bool separate;
    std::optional<std::uint32_t> seed;
    TerrainMorphology morphology;
};

/// @return Original document ID of a planner-namespaced walk.
Id authoredId(const Id& key);
/// @return Largest continuous bearing clear of authored air between the cap and receiver.
Span availableSeat(Span span, const Path& cap, const Path& receiver,
                   const std::vector<organic::Reservation>& spaces);
/// @brief Locate springs, webs and openings from depth extrema along a continuous crest.
void planMouths(RockPart& part, const Path& cap, const Path& receiver,
                const std::vector<organic::Reservation>& spaces);
/// @brief Fit a G2 flank within the free bearing. Replaces bank openings and preserves crest ownership.
/// @pre The contextual planner set the spatial seed. Span covers all carried walks in metres.
void fitRootedFlank(RockPart& part, const Path& crest, const Path& receiver, Span span,
                    const std::vector<organic::Reservation>& spaces);
/// @brief Compose the neighbours sharing a receiver. All path pointers borrow this proposal's walks.
void composeSiblings(CompositionInput& input, std::span<const Walk* const> children,
                     const std::set<Id>& loaded);
} // namespace riot::legacyTerrain::layout
