#include "tunnels.hpp"
#include "prkos/core/localSeed.hpp"
#include "prkos/geometry/solidCuts.hpp"
#include "prkos/procgen/architecture/roomBoundary.hpp"
#include "prkos/procgen/architecture/tunnelShape.hpp"
#include <algorithm>
#include <cmath>
#include <numeric>
#include <set>

namespace prkos::tunnels {
namespace {
constexpr double doorwayHeightM = 2.13; // the doorway every tunnel keeps clear
constexpr double stepM = .25;           // resolution along a tunnel
constexpr double longestM = 24.;        // the longest tunnel dug
constexpr double gradient = .5;         // rise per metre of a tunnel climbing to the surface
constexpr double jointM = .025;         // rooms closer than this share a wall
constexpr double roofClearanceM = .18;  // as for rooms (excavation.cpp)
constexpr double mouthM = .3;           // a mouth runs at least this far past the rock, to the ground

bool rock(const GroundSurvey& ground, Bounds box) {
    return std::ranges::any_of(ground.solids,
                               [&](const auto& entry) { return geometry::overlaps(*entry.second, box); });
}
// The doorway beside a wall between two stations, over a floor at the given height. Ground up to a
// step (.35 m) above the floor leaves it usable, as for a room's own doorways (roomBoundaries.cpp).
Bounds doorway(double a, double b, double floor) {
    return {std::min(a, b), std::max(a, b), floor - doorwayHeightM + .05, floor - .40};
}
bool overlapping(Bounds a, Bounds b) {
    return std::min(a.right, b.right) - std::max(a.left, b.left) > jointM &&
           std::min(a.bottom, b.bottom) - std::max(a.top, b.top) > jointM;
}
bool tunnellable(const architecture::Region& room, bool west) {
    const auto& edits = room.envelope->boundaries;
    const auto edit = edits.find(west ? "left" : "right");
    return edit == edits.end() || edit->second.opening == "auto" || edit->second.opening == "passage";
}
bool closed(const architecture::Region& room, bool west) {
    const auto& edits = room.envelope->boundaries;
    const auto edit = edits.find(west ? "left" : "right");
    return edit != edits.end() && edit->second.opening == "closed";
}

struct Scan {
    double end{};               // where the tunnel leaves the rock, or meets the other room
    std::optional<size_t> peer; // the room it reaches, if any
};
// Follow a doorway from one side of a room through the rock, level or climbing.
std::optional<Scan> scan(const std::vector<Installed>& rooms, size_t i, bool west, double climb,
                         const GroundSurvey& ground) {
    const auto& room = rooms[i];
    const double direction = west ? -1. : 1., start = west ? room.box.left : room.box.right;
    const double floor = room.region->bounds.bottom;
    for (double run = stepM; run <= longestM + 1e-9; run += stepM) {
        const double x = start + direction * run;
        const auto band = doorway(x - direction * stepM, x, floor - climb * run);
        for (size_t j = 0; j < rooms.size(); ++j) {
            const auto box = rooms[j].box;
            if (j == i || box.right <= band.left || box.left >= band.right || box.bottom <= band.top ||
                box.top >= band.bottom) {
                continue;
            }
            // Another room stands in the way. A level tunnel joins it if a ramp can reach its floor.
            const auto& peer = *rooms[j].region;
            const double gap = west ? room.region->bounds.left - peer.bounds.right
                                    : peer.bounds.left - room.region->bounds.right;
            if (climb == 0. && gap > 0. && std::abs(peer.bounds.bottom - floor) <= gradient * gap &&
                tunnellable(peer, !west)) {
                return Scan{west ? peer.bounds.right : peer.bounds.left, j};
            }
            return std::nullopt;
        }
        if (!rock(ground, band)) {
            return Scan{x, std::nullopt};
        }
    }
    return std::nullopt;
}

// Where the floor of a tunnel leaving the rock at `mouth` should end: on the ground outside, if
// there is ground it can reach without steepening past the tunnel's gradient, else level a little
// way out into the air.
WorldPoint landfall(WorldPoint mouth, double direction, const GroundSurvey& ground) {
    for (double run = mouthM; run <= 1.5 + 1e-9; run += stepM) {
        const double x = mouth.x + direction * run;
        std::optional<double> best;
        for (const auto& walk : ground.walks) {
            const auto y = sampleSurface(walk.points, x);
            if (y && (!best || std::abs(*y - mouth.y) < std::abs(*best - mouth.y))) {
                best = y;
            }
        }
        if (best && std::abs(*best - mouth.y) <= gradient * run) {
            return {x, *best};
        }
    }
    return {mouth.x + direction * mouthM, mouth.y};
}

// A passage room along a path (increasing X), shaped by the designer's settings, and the ground to
// dig for it.
Tunnel passage(Id id, const Ring& path, const TunnelEdit& edit) {
    const double length = path.back().x - path.front().x;
    const double slab = architecture::roomThickness(0., length, false, false);
    const auto lines = architecture::tunnelLines(path, edit.geometry, slab);
    const auto &floor = lines.floor, &roof = lines.roof; // the roof slab hangs inside the bounds
    Bounds b{floor.front().x, floor.back().x, INFINITY, -INFINITY};
    for (size_t i = 0; i < floor.size(); ++i) {
        b.top = std::min(b.top, roof[i].y);
        b.bottom = std::max(b.bottom, floor[i].y);
    }
    Tunnel tunnel;
    auto& region = tunnel.region;
    region.id = std::move(id);
    region.bounds = b;
    region.purpose = "passage";
    auto& design = region.envelope.emplace();
    design.tunnel = edit.geometry;
    design.frame = edit.frame;
    design.infill = edit.infill;
    // The floor and the ceiling are the tunnel's own lines, not a room's.
    for (const auto& [side, line] : {std::pair{"floor", &floor}, std::pair{"roof", &roof}}) {
        auto& lock = design.boundaries[side];
        lock.lockedProfile = *line;
        lock.lockOrigin = WorldPoint{b.left, b.top};
    }
    // Dig in strips, so that a ramp removes a staircase around itself rather than its bounding box.
    auto at = [&](const Ring& line, double x) {
        return *sampleSurface(line, std::clamp(x, b.left, b.right));
    };
    for (double x = b.left; x < b.right - 1e-9; x += stepM) {
        const double z = std::min(b.right, x + stepM);
        const Bounds strip{x, z, std::min(at(roof, x), at(roof, z)) - roofClearanceM,
                           std::max(at(floor, x), at(floor, z)) + slab};
        auto& boxes = tunnel.boxes;
        if (!boxes.empty() && boxes.back().top == strip.top && boxes.back().bottom == strip.bottom) {
            boxes.back().right = z;
        } else {
            boxes.push_back(strip);
        }
    }
    return tunnel;
}
// Whether a walkable surface crosses the ground a tunnel digs at `x`.
bool breaks(const Tunnel& tunnel, double x, const GroundSurvey& ground) {
    return std::ranges::any_of(tunnel.boxes, [&](Bounds box) {
        return x > box.left && x < box.right &&
               std::ranges::any_of(
                   ground.walks,
                   [&](const auto& walk) {
                       const auto y = sampleSurface(walk.points, x);
                       return y && *y > box.top && *y < box.bottom;
                   });
    });
}
// Whether one tunnel breaks through ground where another, along the same path, does not.
bool breaksMore(const Tunnel& tunnel, const Tunnel& other, const GroundSurvey& ground) {
    const auto b = tunnel.region.bounds;
    for (double x = b.left + stepM * .5; x < b.right; x += stepM) {
        if (breaks(tunnel, x, ground) && !breaks(other, x, ground)) {
            return true;
        }
    }
    return false;
}
} // namespace

std::vector<Tunnel> plan(const std::vector<Installed>& rooms, const GroundSurvey& ground,
                         const std::map<Id, TunnelEdit>& edits) {
    const size_t count = rooms.size();
    std::vector<size_t> group(count);
    std::iota(group.begin(), group.end(), size_t{});
    auto root = [&](size_t i) {
        while (group[i] != i) {
            i = group[i] = group[group[i]];
        }
        return i;
    };
    // Rooms that share a wall, or stand one in another, reach each other without a tunnel.
    std::set<std::pair<size_t, bool>> taken; // sides (room, west) that meet a neighbour or a tunnel
    for (size_t i = 0; i < count; ++i) {
        for (size_t j = 0; j < count; ++j) {
            const auto a = rooms[i].region->bounds, b = rooms[j].region->bounds;
            if (i == j) {
                continue;
            }
            if (std::abs(a.right - b.left) < jointM &&
                std::min(a.bottom, b.bottom) - std::max(a.top, b.top) > jointM) {
                taken.insert({i, false});
                taken.insert({j, true});
                group[root(i)] = root(j);
            }
            if (b.left <= a.left && b.right >= a.right && b.top <= a.top && b.bottom >= a.bottom) {
                group[root(i)] = root(j);
            }
        }
    }
    auto sealed = [&](size_t i, bool west) {
        const auto& room = rooms[i];
        const double x = west ? room.box.left : room.box.right;
        return rock(ground, doorway(x, x + (west ? -mouthM : mouthM), room.region->bounds.bottom));
    };
    std::vector<bool> airy(count); // a side of the room opens to the air
    for (size_t i = 0; i < count; ++i) {
        for (const bool west : {true, false}) {
            airy[i] = airy[i] ||
                      (!taken.contains({i, west}) && !closed(*rooms[i].region, west) && !sealed(i, west));
        }
    }

    std::vector<Tunnel> result;
    auto fits = [&](const Tunnel& tunnel, size_t from, std::optional<size_t> to) {
        for (size_t j = 0; j < count; ++j) {
            if (j != from && j != to && overlapping(tunnel.region.bounds, rooms[j].box)) {
                return false;
            }
        }
        return std::ranges::none_of(result, [&](const auto& other) {
            return overlapping(tunnel.region.bounds, other.region.bounds);
        });
    };
    // A tunnel as the designer set it up, or plain (its ceiling following its floor, without flares) if
    // that would run into another room or tunnel, or break through ground the plain one stays under.
    auto dig = [&](Id id, const Ring& path, size_t from, std::optional<size_t> to) -> std::optional<Tunnel> {
        const auto found = edits.find(id);
        auto edit = found == edits.end() ? TunnelEdit{} : found->second;
        auto designed = passage(id, path, edit);
        auto& geometry = edit.geometry;
        geometry.ceilingProfile = "follow";
        geometry.ceilingRiseM = geometry.entranceFlareM = geometry.exitFlareM = 0.;
        auto plain = passage(std::move(id), path, edit);
        if (fits(designed, from, to) && !breaksMore(designed, plain, ground)) {
            return designed;
        }
        return fits(plain, from, to) ? std::optional(std::move(plain)) : std::nullopt;
    };
    // Rooms facing each other through rock are joined, by a ramp if their floors differ.
    for (size_t i = 0; i < count; ++i) {
        for (const bool west : {true, false}) {
            if (taken.contains({i, west}) || !tunnellable(*rooms[i].region, west) || !sealed(i, west)) {
                continue;
            }
            const auto found = scan(rooms, i, west, 0., ground);
            if (!found || !found->peer || taken.contains({*found->peer, !west})) {
                continue;
            }
            const size_t j = *found->peer;
            const auto &a = *rooms[i].region, &b = *rooms[j].region;
            WorldPoint near{west ? a.bounds.left : a.bounds.right, a.bounds.bottom},
                far{found->end, b.bounds.bottom};
            auto tunnel = dig(compositeId({u"tunnel", std::min(a.id, b.id), std::max(a.id, b.id)}),
                              west ? Ring{far, near} : Ring{near, far}, i, j);
            if (tunnel) {
                taken.insert({i, west});
                taken.insert({j, !west});
                group[root(i)] = root(j);
                result.push_back(std::move(*tunnel));
            }
        }
    }
    // A group of rooms closed in by rock gets one way out: the shortest of a level tunnel and one
    // climbing to the surface, on any free side of any of its rooms.
    std::set<size_t> open;
    for (size_t i = 0; i < count; ++i) {
        if (airy[i]) {
            open.insert(root(i));
        }
    }
    struct Exit {
        double cost;
        size_t room;
        bool west;
        Tunnel tunnel;
    };
    std::vector<Exit> exits;
    for (size_t i = 0; i < count; ++i) {
        for (const bool west : {true, false}) {
            if (open.contains(root(i)) || taken.contains({i, west}) || !tunnellable(*rooms[i].region, west) ||
                !sealed(i, west)) {
                continue;
            }
            const auto& room = *rooms[i].region;
            const double door = west ? room.bounds.left : room.bounds.right;
            const double start = west ? rooms[i].box.left : rooms[i].box.right, floor = room.bounds.bottom;
            for (const double climb : {0., gradient}) {
                const auto found = scan(rooms, i, west, climb, ground);
                if (!found || found->peer) {
                    continue;
                }
                const double run = std::abs(found->end - start);
                const WorldPoint threshold{door, floor}, foot{start, floor},
                    mouth{found->end, floor - climb * run};
                const auto end = landfall(mouth, west ? -1. : 1., ground);
                Ring line = climb == 0. ? Ring{threshold, mouth, end} : Ring{threshold, foot, mouth, end};
                if (west) {
                    std::ranges::reverse(line);
                }
                auto tunnel =
                    dig(compositeId({u"tunnel", room.id, west ? u"left" : u"right"}), line, i, std::nullopt);
                if (tunnel) {
                    exits.push_back({run, i, west, std::move(*tunnel)});
                }
            }
        }
    }
    std::ranges::stable_sort(exits, {}, &Exit::cost);
    for (auto& exit : exits) {
        if (!open.contains(root(exit.room)) && fits(exit.tunnel, exit.room, std::nullopt)) {
            open.insert(root(exit.room));
            result.push_back(std::move(exit.tunnel));
        }
    }
    return result;
}
} // namespace prkos::tunnels
