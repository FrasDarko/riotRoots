#include "prkos/procgen/lightFixtures/lamp.hpp"

#include <algorithm>
#include <cmath>
#include <set>

namespace prkos::lightFixtures {
std::array<float, 3> linear(const Colour& colour) {
    std::array<float, 3> light{};
    for (std::size_t k = 0; k < 3; ++k) {
        const double shown = colour[k] / 255.;
        light[k] = float(shown <= .04045 ? shown / 12.92 : std::pow((shown + .055) / 1.055, 2.4));
    }
    return light;
}

bool Lamp::valid() const {
    const auto within = [](double value, double least, double most) {
        return std::isfinite(value) && value >= least && value <= most;
    };
    std::set<Id> mountIds, balloonIds, contactIds;
    for (const auto& mount : mounts) {
        if (mount.id.empty() || !mountIds.insert(mount.id).second || !within(mount.at, 0, 1) ||
            std::size_t(mount.side) >= sideCount) {
            return false;
        }
    }
    for (const auto& balloon : balloons) {
        if (balloon.id.empty() || !balloonIds.insert(balloon.id).second || balloon.contacts.empty() ||
            balloon.contacts.size() > mostContacts) {
            return false;
        }
        for (const auto& contact : balloon.contacts) {
            if (contact.id.empty() || !contactIds.insert(contact.id).second ||
                (contact.mount && !mountIds.contains(*contact.mount)) ||
                !within(contact.moveM.x, -mostMoveM, mostMoveM) ||
                !within(contact.moveM.y, -mostMoveM, mostMoveM)) {
                return false;
            }
        }
    }
    return !id.empty() && !room.empty() && generator == generatorVersion && !mounts.empty() &&
           mounts.size() <= mostMounts && !balloons.empty() && balloons.size() <= mostBalloons &&
           mountIds.contains(supply) && shape.valid() && within(glassM, leastGlassM, mostGlassM) &&
           within(beforeWallM, leastBeforeWallM, mostBeforeWallM) && within(metal.metallic, 0, 1) &&
           within(metal.roughness, 0, 1) && within(glass.roughness, 0, 1) && within(glass.fresnel, 0, 1) &&
           within(light.power, 0, 1) && within(light.strength, 0, 4);
}

std::size_t mountOf(const Lamp& lamp, std::size_t balloon, std::size_t contact) {
    if (const auto& named = lamp.balloons[balloon].contacts[contact].mount) {
        return std::size_t(std::ranges::find(lamp.mounts, *named, &Mount::id) - lamp.mounts.begin());
    }
    return (balloon + contact) % lamp.mounts.size();
}
} // namespace prkos::lightFixtures
