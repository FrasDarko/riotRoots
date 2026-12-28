#include "atlas/rhizome/plannedWay.hpp"
#include <algorithm>
#include <cstdio>
#include <set>

namespace atlas::rhizome {
namespace {
using prkos::math::length;
/// Whether one gets from one thing to another over those that touch.
bool touch(const rz::Surfaces& surfaces, rz::Instance from, rz::Instance to) {
    std::vector<rz::Instance> met{from};
    for (std::size_t k = 0; k < met.size(); ++k) {
        if (met[k] == to) {
            return true;
        }
        for (const auto& contact : surfaces.contacts()) {
            if (!contact.touching || !(contact.a == met[k] || contact.b == met[k])) {
                continue;
            }
            const auto other = contact.a == met[k] ? contact.b : contact.a;
            if (std::ranges::find(met, other) == met.end()) {
                met.push_back(other);
            }
        }
    }
    return false;
}
std::string quoted(const std::string& name) {
    return "\"" + name + "\"";
}
} // namespace

PlannedWay plannedWay(const Experiment& experiment) {
    PlannedWay way;
    const auto& scene = experiment.scene();
    const auto& growth = experiment.growth();
    const auto& tip = growth.tip();
    if (growth.state() == rz::GrowthState::Empty || !scene.surfaces.valid(tip.instance)) {
        return way;
    }
    way.room = scene.roomAt(tip);
    if (experiment.origin() && scene.surfaces.valid(experiment.origin()->at.instance)) {
        way.startRoom = scene.roomAt(experiment.origin()->at);
    }
    if (!experiment.goal() || !scene.surfaces.valid(experiment.goal()->instance)) {
        return way;
    }
    const auto& goal = *experiment.goal();
    way.hasGoal = true;
    way.goalRoom = scene.roomAt(goal);
    const auto& d = growth.decision();
    const auto keep = d.at.instance == tip.instance && d.at.patch == tip.patch ? d.gate : rz::none;
    if (!growth.route().from(scene.surfaces, tip, keep).reachable) {
        return way;
    }
    std::vector<rz::Route::Stop> stops;
    growth.route().plan(scene.surfaces, tip, stops, keep);
    way.stops.push_back({tip.instance, evaluate(scene.surfaces, tip).at});
    for (const auto& stop : stops) {
        way.stops.push_back({stop.instance, stop.at, stop.gate});
    }
    way.stops.push_back({goal.instance, evaluate(scene.surfaces, goal).at});
    // Where the room changes between two stops: halved until the place is known to a centimetre.
    std::string room = way.room;
    for (std::size_t k = 1; k < way.stops.size(); ++k) {
        const auto &from = way.stops[k - 1], &to = way.stops[k];
        const auto next = k + 1 == way.stops.size() ? way.goalRoom : scene.roomAt(to.instance, to.at);
        if (next.empty() || next == room) {
            continue;
        }
        auto a = from.instance == to.instance ? from.at : to.at, b = to.at;
        while (length(b - a) > .01) {
            const auto middle = (a + b) * .5;
            (scene.roomAt(to.instance, middle) == next ? b : a) = middle;
        }
        way.crossings.push_back({to.instance, b, room, next});
        room = next;
    }
    return way;
}

std::string whyNot(const Experiment& experiment) {
    const auto& scene = experiment.scene();
    const auto& surfaces = scene.surfaces;
    const auto& growth = experiment.growth();
    const auto& tip = growth.tip();
    char text[256];
    switch (growth.state()) {
    case rz::GrowthState::Empty:
    case rz::GrowthState::Growing:
    case rz::GrowthState::Paused:
    case rz::GrowthState::Reached:
        return "";
    case rz::GrowthState::NoRoute: {
        if (!experiment.goal() || !surfaces.valid(experiment.goal()->instance)) {
            return "What the goal is on is gone.";
        }
        const auto& goal = *experiment.goal();
        if (!touch(surfaces, tip.instance, goal.instance)) {
            return "The buildings of " + quoted(scene.roomAt(tip)) + " and " + quoted(scene.roomAt(goal)) +
                   " do not touch: no surface leads from one to the other.";
        }
        std::size_t shut = 0;
        for (std::uint32_t p = 0; p < surfaces.shape(tip.instance).portals.size(); ++p) {
            shut += !surfaces.isOpen(tip.instance, p);
        }
        if (shut > 0) {
            std::snprintf(text, sizeof text, "Every way there is shut (%zu crossings are).", shut);
            return text;
        }
        return "Nothing leads from " + scene.describe(tip.instance, tip.patch) + " to this part of " +
               scene.describe(goal.instance, goal.patch) +
               ": an opening or what stands there cuts one of them off.";
    }
    case rz::GrowthState::Dormant: {
        const auto& trouble = growth.trouble();
        if (trouble.gate == rz::none || !surfaces.valid(trouble.instance)) {
            std::snprintf(text, sizeof text,
                          "It did not get nearer in %d attempts, with nothing but its own surface between it "
                          "and the goal, %.2f m on.",
                          growth.attempts(), growth.decision().distanceM);
            return text;
        }
        const auto& shape = surfaces.shape(trouble.instance);
        const auto& gate = shape.gates[trouble.gate];
        const auto side = [&](int k) {
            return std::string(
                rz::nameOf(shape.patches[shape.borders[gate.border[std::size_t(k)]].patch].role));
        };
        const auto what =
            gate.portal == rz::none ? "round a corner of the " + side(0) : side(0) + " > " + side(1);
        std::snprintf(text, sizeof text,
                      "Gate %u (%s) at %.2f %.2f %.2f could not be got through, and no other way led on: %d "
                      "attempts.",
                      trouble.gate, what.c_str(), trouble.at.x, trouble.at.y, trouble.at.z,
                      growth.attempts());
        return text;
    }
    case rz::GrowthState::Blocked:
        return "Every direction from here is closed: " + std::string(rz::nameOf(growth.closed())) + ".";
    case rz::GrowthState::Suspended:
    case rz::GrowthState::CapacityReached:
    case rz::GrowthState::InvalidSurface:
        return "It waits: " + std::string(rz::nameOf(growth.cause())) + ".";
    }
    return "";
}
} // namespace atlas::rhizome
