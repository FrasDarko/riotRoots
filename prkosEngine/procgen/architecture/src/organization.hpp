/// @file
/// @brief Private data exchange between the spatial organizer and facade field selection.
#pragma once
#include "prkos/core/localSeed.hpp"
#include "prkos/procgen/architecture/architecture.hpp"
#include <algorithm>
#include <cmath>
namespace prkos::architecture {
/// @brief Effective, inherited room properties and occupied gameplay routes. Indices refer to this site's
/// rooms.
struct Room {
    Region mark;
    std::string profile;
    int parent = -1, depth{};
    bool blocked{};
    std::vector<const Route*> routes;
};
/// @brief Shared roof footprint with constituent rooms and possible internal partitions.
struct Volume {
    std::vector<size_t> members, children;
    size_t owner{};
    Bounds bounds{};
};
/// @brief Interpolate an ordered metric line, clamping to its endpoints.
inline double heightAt(const Ring& line, double x) {
    return sampleSurface(line, std::clamp(x, line.front().x, line.back().x)).value_or(line.back().y);
}
/// @brief Deterministic unit sample for acceptable shape variations.
inline double variation(std::uint32_t seed, const Id& owner, const Id& key) {
    return localSeed(seed, {owner, key}) / 4294967296.;
}
/// @brief Select fields and attach partitions using the accepted roof and real bearing columns.
void populate(Building& building, const Volume& volume, const std::vector<Room>& rooms, const Site& site,
              std::vector<Decision>& decisions);
/// @brief Resolve crossing decks, common physical bearings and correctly aligned landing overlaps.
void connectBuildings(Plan& plan, const Site& site);
} // namespace prkos::architecture
