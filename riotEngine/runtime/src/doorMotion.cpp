#include "riot/runtime/doorMotion.hpp"

#include <algorithm>
#include <cmath>
#include <set>

namespace riot::paint {
namespace {
bool near(const architecture::SlidingDoor& door, std::span<const WorldPoint> actors) {
    const auto& a = door.aperture;
    const double middle = (a.left + a.right) * .5;
    // An actor is measured anywhere from a little above the head to just below the threshold, so a
    // point at the feet, the waist or the head of someone in the doorway all count.
    return std::ranges::any_of(actors, [&](WorldPoint p) {
        return std::abs(p.x - middle) <= DoorMotion::reachM && p.y >= a.top - 1. && p.y <= a.bottom + .5;
    });
}
} // namespace

bool DoorMotion::update(std::span<Instance> scene, std::span<const WorldPoint> actors, double seconds) {
    using Key = std::tuple<organic::Id, std::string, organic::Id>;
    std::set<Key> seen;
    bool moved = false;
    for (auto& instance : scene) {
        if (!instance.door || !instance.facade) {
            continue;
        }
        const auto& door = *instance.door;
        Key key{instance.facade->owner, door.boundary, door.peer};
        auto& phase = phases[key];
        if (seconds > 0 && seen.insert(key).second) {
            const bool open = near(door, actors);
            phase = std::clamp(phase + (open ? seconds / openSeconds : -seconds / closeSeconds), 0., 1.);
        }
        seen.insert(key);
        // Smoothstep: the drive takes up the load, runs, and brakes before the end stop.
        const double travel = phase * phase * (3 - 2 * phase);
        const auto& leaf = door.leaves.at(instance.leaf);
        const WorldPoint offset{leaf.travel.x * travel, leaf.travel.y * travel};
        moved |= offset.x != instance.offset.x || offset.y != instance.offset.y;
        instance.offset = offset;
    }
    std::erase_if(phases, [&](const auto& item) { return !seen.contains(item.first); });
    return moved;
}
} // namespace riot::paint
