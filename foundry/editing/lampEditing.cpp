#include "editing/lampEditing.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace foundry {
using namespace prkos::lightFixtures;
using prkos::Id;
using prkos::WorldPoint;

namespace {
/// A new name for a part: one more than the highest number any part of that kind has.
Id fresh(const Lamp& lamp, char kind) {
    unsigned long last = 0;
    const auto look = [&](const Id& id) {
        const auto text = prkos::idText(id);
        if (text.size() > 1 && text.size() < 10 && text[0] == kind &&
            text.find_first_not_of("0123456789", 1) == std::string::npos) {
            last = std::max(last, std::stoul(text.substr(1)));
        }
    };
    for (const auto& mount : lamp.mounts) {
        look(mount.id);
    }
    for (const auto& balloon : lamp.balloons) {
        look(balloon.id);
        for (const auto& contact : balloon.contacts) {
            look(contact.id);
        }
    }
    return prkos::idFromText(kind + std::to_string(last + 1));
}
void addBalloon(Lamp& lamp) {
    auto& balloon = lamp.balloons.emplace_back(Balloon{fresh(lamp, 'b'), {}});
    for (int k = 0; k < 2; ++k) {
        balloon.contacts.push_back({.id = fresh(lamp, 'c')});
    }
}
double distance(WorldPoint a, WorldPoint b) {
    return std::hypot(a.x - b.x, a.y - b.y);
}
double fromSegment(WorldPoint p, WorldPoint a, WorldPoint b) {
    const WorldPoint side{b.x - a.x, b.y - a.y};
    const double t = std::clamp(((p.x - a.x) * side.x + (p.y - a.y) * side.y) /
                                    std::max(side.x * side.x + side.y * side.y, 1e-18),
                                0., 1.);
    return distance(p, {a.x + side.x * t, a.y + side.y * t});
}
bool within(const Glass& glass, WorldPoint p) {
    for (std::size_t k = 0; k < glass.rim.size(); ++k) { // it is convex
        const auto a = glass.rim[k], b = glass.rim[(k + 1) % glass.rim.size()];
        const double side = (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x);
        const double middle = (b.x - a.x) * (glass.center.y - a.y) - (b.y - a.y) * (glass.center.x - a.x);
        if (side * middle < 0) {
            return false;
        }
    }
    return true;
}
WorldPoint moved(WorldPoint from, WorldPoint by) {
    return {std::clamp(from.x + by.x, -mostMoveM, mostMoveM),
            std::clamp(from.y + by.y, -mostMoveM, mostMoveM)};
}
} // namespace

Lamp newLamp(const Id& room, MountPlace place, std::uint32_t seed) {
    Lamp lamp{.id = {}, .room = room, .seed = seed};
    lamp.mounts = {{u"m1", place.side, place.at}};
    lamp.supply = u"m1";
    addBalloon(lamp);
    return lamp;
}

Id addMount(Lamp& lamp, MountPlace place) {
    if (lamp.mounts.size() >= mostMounts) {
        throw std::invalid_argument("A lamp has at most four mounts.");
    }
    return lamp.mounts.emplace_back(Mount{fresh(lamp, 'm'), place.side, place.at}).id;
}
std::vector<Id> heldByHand(const Lamp& lamp, const Id& mount) {
    std::vector<Id> held;
    for (const auto& balloon : lamp.balloons) {
        for (const auto& contact : balloon.contacts) {
            if (contact.mount == mount) {
                held.push_back(contact.id);
            }
        }
    }
    return held;
}
void removeMount(Lamp& lamp, const Id& mount, const std::optional<Id>& instead) {
    const auto at = std::ranges::find(lamp.mounts, mount, &Mount::id);
    if (at == lamp.mounts.end() || lamp.mounts.size() == 1) {
        throw std::invalid_argument("A lamp needs a mount.");
    }
    if (instead &&
        (*instead == mount || std::ranges::find(lamp.mounts, *instead, &Mount::id) == lamp.mounts.end())) {
        throw std::invalid_argument("Choose another mount of this lamp.");
    }
    const Id gone = mount; // it may be the mount's own
    lamp.mounts.erase(at);
    for (auto& balloon : lamp.balloons) {
        for (auto& contact : balloon.contacts) {
            if (contact.mount == gone) {
                contact.mount = instead;
            }
        }
    }
    if (lamp.supply == gone) {
        lamp.supply = instead.value_or(lamp.mounts.front().id);
    }
}

void setBalloonCount(Lamp& lamp, std::size_t count) {
    count = std::clamp<std::size_t>(count, 1, mostBalloons);
    while (lamp.balloons.size() < count) {
        addBalloon(lamp);
    }
    lamp.balloons.resize(count);
}
bool byHand(const Balloon& balloon) {
    return std::ranges::any_of(balloon.contacts, [](const Contact& contact) {
        return contact.mount || contact.moveM != WorldPoint{};
    });
}
std::size_t lostByHand(const Lamp& lamp, std::size_t count) {
    return std::size_t(
        std::count_if(lamp.balloons.begin() + std::ptrdiff_t(std::min(count, lamp.balloons.size())),
                      lamp.balloons.end(), byHand));
}
void removeBalloon(Lamp& lamp, const Id& balloon) {
    const auto at = std::ranges::find(lamp.balloons, balloon, &Balloon::id);
    if (at == lamp.balloons.end() || lamp.balloons.size() == 1) {
        throw std::invalid_argument("A lamp needs a balloon.");
    }
    lamp.balloons.erase(at);
}
void setContactCount(Balloon& balloon, const Lamp& of, std::size_t count) {
    count = std::clamp<std::size_t>(count, 1, mostContacts);
    if (balloon.contacts.size() > count) {
        balloon.contacts.resize(count);
    }
    Lamp names = of; // with those added here, so that no name is given twice
    while (balloon.contacts.size() < count) {
        const auto id = fresh(names, 'c');
        names.balloons.front().contacts.push_back({.id = id});
        balloon.contacts.push_back({.id = id});
    }
}
void setHolder(Lamp& lamp, const Id& contact, const std::optional<Id>& mount) {
    for (auto& balloon : lamp.balloons) {
        for (auto& held : balloon.contacts) {
            if (held.id == contact) {
                held.mount = mount;
            }
        }
    }
}
void resetMoves(Lamp& lamp) {
    for (auto& balloon : lamp.balloons) {
        for (auto& contact : balloon.contacts) {
            contact.moveM = {};
        }
    }
}
void resetHolders(Lamp& lamp) {
    for (auto& balloon : lamp.balloons) {
        for (auto& contact : balloon.contacts) {
            contact.mount.reset();
        }
    }
}
Lamp copyFor(const Lamp& lamp, const Id& room) {
    Lamp copy = lamp;
    copy.id.clear();
    copy.room = room;
    return copy;
}

std::optional<LampPart> lampPartAt(const Lamp& lamp, const CastLamp& cast, WorldPoint point, double reach) {
    std::optional<LampPart> nearest;
    double least = reach;
    const auto look = [&](WorldPoint at, LampPart part) {
        if (const double far = distance(at, point); far <= least) {
            least = far;
            nearest = std::move(part);
        }
    };
    const auto& glass = cast.plan.glass;
    for (std::size_t b = 0; b < glass.size(); ++b) {
        for (std::size_t c = 0; c < glass[b].contacts.size(); ++c) {
            look(glass[b].contacts[c].point, {LampPart::Contact, lamp.balloons[b].contacts[c].id});
        }
    }
    for (std::size_t m = 0; m < cast.feet.size(); ++m) {
        look(cast.feet[m].at, {LampPart::Mount, lamp.mounts[m].id});
    }
    if (nearest) {
        return nearest;
    }
    for (std::size_t b = 0; b < glass.size(); ++b) {
        if (within(glass[b], point)) {
            return LampPart{LampPart::Balloon, lamp.balloons[b].id};
        }
    }
    return {};
}
bool liesOn(const CastLamp& cast, WorldPoint point, double reach) {
    return std::ranges::any_of(cast.plan.glass, [&](const Glass& glass) { return within(glass, point); }) ||
           std::ranges::any_of(cast.plan.branches, [&](const Branch& branch) {
               for (std::size_t k = 0; k + 1 < branch.points.size(); ++k) {
                   if (fromSegment(point, branch.points[k], branch.points[k + 1]) <=
                       reach + branch.radii[k]) {
                       return true;
                   }
               }
               return false;
           });
}
Lamp withMountAt(const Lamp& lamp, const Id& mount, MountPlace place) {
    Lamp next = lamp;
    for (auto& moved : next.mounts) {
        if (moved.id == mount) {
            moved.side = place.side;
            moved.at = place.at;
        }
    }
    return next;
}
Lamp dragged(const Lamp& lamp, const LampPart& part, WorldPoint by) {
    Lamp next = lamp;
    for (auto& balloon : next.balloons) {
        for (auto& contact : balloon.contacts) {
            if (part.kind == LampPart::Contact ? contact.id == part.id : balloon.id == part.id) {
                contact.moveM = moved(contact.moveM, by);
            }
        }
    }
    return next;
}

std::optional<LampProblem> newProblem(const CastLamp& before, const CastLamp& after) {
    if (after.problems.size() < before.problems.size()) {
        return {};
    }
    for (const auto& problem : after.problems) {
        if (std::ranges::find(before.problems, problem) == before.problems.end()) {
            return problem;
        }
    }
    return {};
}
WorldPoint placeOf(const LampProblem& problem, const Lamp& lamp, const CastLamp& cast) {
    const auto balloon = std::ranges::find(lamp.balloons, problem.balloon, &Balloon::id);
    if (const auto b = std::size_t(balloon - lamp.balloons.begin()); b < cast.plan.glass.size()) {
        return cast.plan.glass[b].center;
    }
    const auto mount = std::ranges::find(lamp.mounts, problem.mount, &Mount::id);
    if (const auto m = std::size_t(mount - lamp.mounts.begin()); m < cast.feet.size()) {
        return cast.feet[m].at;
    }
    WorldPoint middle{};
    for (const auto& foot : cast.feet) {
        middle.x += foot.at.x / double(cast.feet.size());
        middle.y += foot.at.y / double(cast.feet.size());
    }
    return middle;
}
std::string nameOf(const Id& part) {
    auto text = prkos::idText(part);
    for (char& c : text) {
        c = c >= 'a' && c <= 'z' ? char(c - 'a' + 'A') : c;
    }
    return text;
}
std::string inWords(const LampProblem& problem) {
    std::string about = nameOf(problem.mount);
    if (!problem.balloon.empty()) {
        about += (about.empty() ? "" : ", ") + nameOf(problem.balloon);
    }
    return (about.empty() ? "" : about + ": ") + describe(problem.kind);
}
} // namespace foundry
