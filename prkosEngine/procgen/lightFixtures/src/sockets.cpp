#include "prkos/procgen/lightFixtures/sockets.hpp"
#include "planar.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace prkos::lightFixtures {
using namespace detail;
namespace {
constexpr double lookM = 3;      // how far through a wall the other side is looked for
constexpr double deepestM = .25; // the supply lies no deeper in a thick one
constexpr double coverM = .06;   // of the wall on either side of the supply

WorldPoint unit(WorldPoint v) {
    return v * (1 / std::max(length(v), 1e-12));
}
WorldPoint across(WorldPoint v) {
    return {-v.y, v.x};
}

/// The names of the branches: the mount and the contacts that lie beyond.
std::vector<std::string> branchNames(const Lamp& lamp, const LampPlan& plan) {
    std::vector<std::string> contacts; // by the number of their tip
    for (const auto& balloon : lamp.balloons) {
        for (const auto& contact : balloon.contacts) {
            contacts.push_back(idText(contact.id));
        }
    }
    const auto& branches = plan.branches;
    std::vector<std::set<std::string>> beyond(branches.size());
    for (std::size_t k = branches.size();
         k-- > 0;) { // each tree from its mount outwards: what follows is done
        if (branches[k].tip) {
            beyond[k].insert(contacts[*branches[k].tip]);
            continue;
        }
        for (std::size_t next = k + 1; next < branches.size() && branches[next].mount == branches[k].mount;
             ++next) {
            if (!branches[next].root && branches[next].points.front() == branches[k].points.back()) {
                beyond[k].insert(beyond[next].begin(), beyond[next].end());
            }
        }
    }
    std::vector<std::string> names;
    for (std::size_t k = 0; k < branches.size(); ++k) {
        auto& name = names.emplace_back(idText(lamp.mounts[branches[k].mount].id) + ">");
        for (const auto& contact : beyond[k]) {
            name += (name.ends_with('>') ? "" : "+") + contact;
        }
    }
    return names;
}
} // namespace

std::vector<Socket> socketsOf(const Lamp& lamp, const CastLamp& cast) {
    std::vector<Socket> sockets;
    if (!cast.surfaces) {
        return sockets;
    }
    const auto add = [&](Socket::Kind kind, std::string key, WorldPoint at, WorldPoint normal) {
        sockets.push_back({kind, std::move(key), at, cast.depthM, normal, across(normal)});
    };
    const auto& plan = cast.plan;
    const auto names = branchNames(lamp, plan);
    for (std::size_t m = 0; m < cast.feet.size(); ++m) {
        add(Socket::Kind::Mount, "mount/" + idText(lamp.mounts[m].id), cast.feet[m].at, cast.feet[m].inward);
    }
    for (std::size_t k = 0; k < plan.branches.size(); ++k) {
        const auto& points = plan.branches[k].points;
        if (!plan.branches[k].tip) {
            const WorldPoint along = unit(points.back() - points[points.size() - 2]);
            add(Socket::Kind::Junction, "junction/" + names[k], points.back(), across(along) * -1);
        }
    }
    std::map<std::string, int> met;
    for (const auto& crossing : plan.crossings) {
        const auto [first, second] = std::minmax(names[crossing.a], names[crossing.b]);
        std::string key = "junction/" + first + "&" + second;
        if (const int times = ++met[key]; times > 1) {
            key += "#" + std::to_string(times);
        }
        add(Socket::Kind::Junction, std::move(key), crossing.at, crossing.across);
    }
    for (std::size_t b = 0; b < plan.glass.size(); ++b) {
        for (std::size_t c = 0; c < plan.glass[b].contacts.size(); ++c) {
            const auto& contact = plan.glass[b].contacts[c];
            add(Socket::Kind::Contact, "contact/" + idText(lamp.balloons[b].contacts[c].id), contact.point,
                contact.normal);
        }
    }
    return sockets;
}

std::optional<PowerPort> powerPortOf(const Lamp& lamp, const CastLamp& cast,
                                     std::span<const buildings::Building> built,
                                     const buildings::Room& room) {
    const auto mount = std::ranges::find(lamp.mounts, lamp.supply, &Mount::id);
    const auto m = std::size_t(mount - lamp.mounts.begin());
    if (!cast.building || m >= cast.feet.size() || !cast.feet[m].stands) {
        return {};
    }
    const Foot& foot = cast.feet[m];
    const auto& building = built[*cast.building];
    PowerPort port{.id = idText(lamp.id) + "/power_input",
                   .lamp = lamp.id,
                   .mount = mount->id,
                   .host = room.id,
                   .surface = mount->side,
                   .hostLocalM = {},
                   .intoSolid = foot.inward * -1,
                   .tangent = across(foot.inward),
                   .depthM = cast.depthM,
                   .wallM = lookM,
                   .resolved = true};
    // To where the wall ends on its other side.
    const WorldPoint ray = port.intoSolid;
    for (const auto& part : building.section) {
        for (std::size_t k = 0; k < part.ring.size(); ++k) {
            const WorldPoint a = part.ring[k] - foot.at, b = part.ring[(k + 1) % part.ring.size()] - foot.at;
            const double sideA = cross(ray, a), sideB = cross(ray, b);
            if ((sideA > 0) != (sideB > 0)) {
                const double far = dot(lerp(a, b, sideA / (sideA - sideB)), ray);
                if (far > .01) {
                    port.wallM = std::min(port.wallM, far);
                }
            }
        }
    }
    const WorldPoint at = foot.at + ray * std::min(port.wallM / 2, deepestM);
    port.hostLocalM = {at.x - room.bounds.left, at.y - room.bounds.top};
    port.resolved = port.wallM >= 3 * coverM && std::ranges::none_of(building.openings, [&](const auto& cut) {
                        const Bounds& box = cut.box;
                        return !cut.opening.closed && at.x > box.left - coverM && at.x < box.right + coverM &&
                               at.y > box.top - coverM && at.y < box.bottom + coverM;
                    });
    return port;
}
} // namespace prkos::lightFixtures
