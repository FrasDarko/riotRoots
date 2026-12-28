#include "prkos/procgen/interiors/survey.hpp"

#include <algorithm>
#include <cmath>
#include <map>

namespace prkos::interiors {
namespace {
/// Two places next to each other belong to one platform when their heights differ by no more than this.
constexpr double levelM = .5;
/// Nothing hangs in less free height than this, and a run shorter than this is none.
constexpr double leastClearM = .6, leastRunM = 1;
/// A room lower than this and at least this many times as long as high is a passage.
constexpr double passageHeightM = 4, passageShare = 2;
/// How far up the sky over a roof is looked at.
constexpr double skyM = 20;

struct Free {
    double top, bottom;
};
/// The cast structure, for vertical lines through it.
class Structure {
public:
    explicit Structure(std::span<const buildings::Building> built) {
        double right = -1e300;
        left = 1e300;
        for (const auto& building : built) {
            left = std::min(left, building.bounds.left);
            right = std::max(right, building.bounds.right);
        }
        if (left > right) {
            return;
        }
        columns.resize(std::size_t(right - left) + 2);
        for (const auto& building : built) {
            for (const auto& part : building.section) {
                const auto& ring = part.ring;
                for (std::size_t k = 0; k < ring.size(); ++k) {
                    const WorldPoint a = ring[k], b = ring[(k + 1) % ring.size()];
                    if (a.x == b.x) {
                        continue;
                    }
                    const std::size_t last = columnAt(std::max(a.x, b.x));
                    for (std::size_t c = columnAt(std::min(a.x, b.x)); c <= last; ++c) {
                        columns[c].push_back({a, b});
                    }
                }
            }
        }
    }
    /// The free stretches of the vertical line at `x` between two heights, downwards.
    std::vector<Free> freeAt(double x, double top, double bottom) const {
        struct Crossing {
            double y;
            int into; ///< 1 into a solid, -1 out of one: solids lie on the right of their rings.
        };
        std::vector<Crossing> crossings;
        if (!columns.empty() && x >= left && x < left + double(columns.size())) {
            for (const auto& [a, b] : columns[columnAt(x)]) {
                if ((a.x <= x) != (b.x <= x)) {
                    crossings.push_back({a.y + (b.y - a.y) * (x - a.x) / (b.x - a.x), b.x > a.x ? 1 : -1});
                }
            }
        }
        std::ranges::sort(crossings, {}, &Crossing::y);
        std::vector<Free> free;
        int solids = 0; // buildings may touch
        double from = top;
        for (const auto& [y, into] : crossings) {
            const int before = solids;
            solids += into;
            if (before <= 0 && solids > 0 && std::min(y, bottom) > from) {
                free.push_back({from, std::min(y, bottom)});
            } else if (before > 0 && solids <= 0) {
                from = std::max(top, y);
            }
        }
        if (solids <= 0 && bottom > from) {
            free.push_back({from, bottom});
        }
        return free;
    }

private:
    std::size_t columnAt(double x) const {
        return std::min(columns.size() - 1, std::size_t(std::max(0., x - left)));
    }
    double left{};
    std::vector<std::vector<std::pair<WorldPoint, WorldPoint>>> columns; ///< The edges over each metre.
};

Bounds boundsOf(const Ring& ring) {
    Bounds box{ring.front().x, ring.front().x, ring.front().y, ring.front().y};
    for (const WorldPoint p : ring) {
        box = {std::min(box.left, p.x), std::max(box.right, p.x), std::min(box.top, p.y),
               std::max(box.bottom, p.y)};
    }
    return box;
}
bool inside(const Bounds& box, WorldPoint p) {
    return p.x > box.left && p.x < box.right && p.y > box.top && p.y < box.bottom;
}

class Surveyor {
public:
    explicit Surveyor(const Site& of) : site(of), structure(of.built) {}

    std::vector<Space> spaces() {
        std::vector<Space> made;
        for (const auto& room : site.rooms) {
            made.push_back(spaceOf(room));
        }
        for (const auto& tunnel : site.tunnels) {
            made.push_back(spaceOf(tunnel));
        }
        std::map<Id, Space*> byId;
        for (Space& space : made) {
            byId.emplace(space.id, &space);
        }
        const auto at = [&](const Id& id) {
            const auto found = byId.find(id);
            return found == byId.end() ? nullptr : found->second;
        };
        for (const auto& building : site.built) {
            for (const auto& window : building.windows) {
                if (Space* space = window.frames.empty() ? nullptr : at(window.owner)) {
                    addWindow(*space, building, window);
                }
            }
            for (const auto& cut : building.openings) {
                if (cut.opening.closed || cut.blocked) {
                    continue;
                }
                const bool upright = cut.opening.kind == buildings::OpeningKind::Passage ||
                                     (cut.opening.kind == buildings::OpeningKind::Entrance &&
                                      (cut.opening.wall == buildings::Wall::Left ||
                                       cut.opening.wall == buildings::Wall::Right));
                for (const Id& id : {cut.opening.room, cut.opening.other}) {
                    if (Space* space = at(id)) {
                        space->ways.push_back({wayCount, cut.box, upright});
                    }
                }
                ++wayCount;
            }
        }
        for (Space& space : made) {
            space.use = useOf(space);
        }
        for (const auto& [room, use] : site.uses) {
            if (Space* space = at(room)) {
                space->use = use;
            }
        }
        return made;
    }

private:
    Space spaceOf(const buildings::Room& room) const {
        const Bounds& b = room.bounds;
        Space space{.id = room.id,
                    .buried = underGround(site.rock, b),
                    .bounds = b,
                    .backM = site.style.depthM - site.view.gameplayDepthM()};
        Run ceiling{Along::Ceiling, {}}, floor{Along::Floor, {}};
        std::vector<Run> platforms;
        constexpr double past = .3; // under the floor's line: free there means a hatch
        for (double x = b.left + stepM / 2; x < b.right; x += stepM) {
            for (const auto& [top, bottom] : structure.freeAt(x, b.top, b.bottom + past)) {
                if (bottom - top < leastClearM) {
                    continue;
                }
                const bool covered = top > b.top + 1e-6;
                const double alongM = x - b.left, clearM = bottom - top;
                if (bottom < b.bottom + past - 1e-6 && bottom > b.bottom - 1) {
                    floor.spots.push_back({{x, bottom}, alongM, clearM});
                }
                if (!covered) {
                    continue; // a hatch in the ceiling
                }
                const Spot under{{x, top}, alongM, clearM};
                if (ceiling.spots.empty() || ceiling.spots.back().alongM < alongM) {
                    if (belongsToCeiling(b, top)) {
                        ceiling.spots.push_back(under);
                        continue;
                    }
                }
                const auto run = std::ranges::find_if(platforms, [&](const Run& r) {
                    return std::abs(r.spots.back().alongM - (alongM - stepM)) < 1e-6 &&
                           std::abs(r.spots.back().at.y - top) <= levelM;
                });
                (run == platforms.end() ? platforms.emplace_back(Run{Along::Platform, {}}) : *run)
                    .spots.push_back(under);
            }
        }
        keep(space, std::move(ceiling));
        for (Run& run : platforms) {
            keep(space, std::move(run));
        }
        keep(space, std::move(floor));
        return space;
    }
    /// The underside at `top` is the room's ceiling, not a platform's: it lies where the ceiling was drawn or
    /// in the round of a corner. Rooms are cast up to a third of their height round.
    bool belongsToCeiling(const Bounds& room, double top) const {
        return top < room.top + std::max(site.style.wallM + levelM, .35 * (room.bottom - room.top));
    }
    Space spaceOf(const buildings::Tunnel& tunnel) const {
        Space space{
            .id = tunnel.id, .tunnel = true, .backM = tunnel.depth(site.style) - site.view.gameplayDepthM()};
        Run ceiling{Along::Ceiling, {}}, floor{Along::Floor, {}}, shaft{Along::Shaft, {}};
        Ring line;
        double alongM = 0;
        int inRock = 0, looked = 0;
        for (std::size_t k = 0; k < tunnel.points.size(); ++k) {
            const WorldPoint a = tunnel.points[k].at;
            line.push_back(a);
            if (k + 1 == tunnel.points.size()) {
                break;
            }
            const WorldPoint b = tunnel.points[k + 1].at;
            const double length = std::hypot(b.x - a.x, b.y - a.y);
            const bool steep = buildings::isShaft(a, b);
            const int steps = std::max(1, int(length / stepM));
            for (int s = 0; s < steps; ++s) {
                const double share = (s + .5) / steps;
                const WorldPoint on{a.x + share * (b.x - a.x), a.y + share * (b.y - a.y)};
                const double here = alongM + share * length;
                const double wide = tunnel.widthAt(k) + share * (tunnel.widthAt(k + 1) - tunnel.widthAt(k));
                // (a tunnel is as wide square to its line, so higher where it is steep)
                const double high = steep ? 0 : wide * length / std::abs(b.x - a.x);
                const WorldPoint within{on.x, tunnel.line == buildings::TunnelLine::Centre ? on.y
                                                                                           : on.y - high / 2};
                ++looked;
                inRock += site.rock && site.rock(within);
                if (std::ranges::any_of(site.rooms,
                                        [&](const auto& room) { return inside(room.bounds, within); })) {
                    continue; // its end, in a room's wall
                }
                if (steep) {
                    shaft.spots.push_back({on, here, wide / 2});
                    continue;
                }
                for (const auto& [top, bottom] :
                     structure.freeAt(within.x, within.y - high, within.y + high)) {
                    if (top > within.y || bottom < within.y) {
                        continue;
                    }
                    // (elsewhere it opens into a room or a shaft)
                    if (std::abs(top - (within.y - high / 2)) < levelM) {
                        ceiling.spots.push_back({{on.x, top}, here, bottom - top});
                    }
                    if (std::abs(bottom - (within.y + high / 2)) < levelM) {
                        floor.spots.push_back({{on.x, bottom}, here, bottom - top});
                    }
                }
            }
            alongM += length;
        }
        space.bounds = boundsOf(line);
        space.buried = 2 * inRock > looked;
        keep(space, std::move(ceiling));
        keep(space, std::move(shaft));
        keep(space, std::move(floor));
        return space;
    }
    static void keep(Space& space, Run&& run) {
        if (!run.spots.empty() && run.spots.back().alongM - run.spots.front().alongM >= leastRunM - 1e-6) {
            space.runs.push_back(std::move(run));
        }
    }

    void addWindow(Space& space, const buildings::Building& building,
                   const buildings::CastWindow& window) const {
        Bounds box = boundsOf(window.frames.front().outer);
        for (const auto& frame : window.frames) {
            const Bounds b = boundsOf(frame.outer);
            box = {std::min(box.left, b.left), std::max(box.right, b.right), std::min(box.top, b.top),
                   std::max(box.bottom, b.bottom)};
        }
        space.windowed = space.windowed || !window.blind;
        if (!window.roof) {
            space.panels.push_back(box);
            return;
        }
        Run run{Along::Roof, {}};
        for (double x = box.left + stepM / 2; x < box.right; x += stepM) {
            for (const auto& roof : building.roofs) {
                const WorldPoint on{x, heightOn(roof.top, x)};
                // (of rooms over each other each has a roof here: this one's is the nearest to its room)
                if (x < roof.top.front().x || x > roof.top.back().x ||
                    std::abs(on.y - space.bounds.top) > 1.5) {
                    continue;
                }
                run.spots.push_back({on, x - space.bounds.left, skyOver(on)});
                break;
            }
        }
        keep(space, std::move(run));
    }
    /// How much is free over a place on a roof, of buildings and of rock.
    double skyOver(WorldPoint on) const {
        constexpr double lift = .05;
        const auto free = structure.freeAt(on.x, on.y - skyM, on.y - lift);
        double clear = free.empty() || free.back().bottom < on.y - lift - 1e-6 ? 0 : on.y - free.back().top;
        for (double up = lift; site.rock && up < clear; up += stepM) {
            if (site.rock({on.x, on.y - up})) {
                clear = up;
            }
        }
        return clear;
    }
    static Use useOf(const Space& space) {
        const double height = space.bounds.bottom - space.bounds.top;
        const bool open = std::ranges::any_of(space.runs, [](const Run& run) {
            return run.along == Along::Roof &&
                   std::ranges::any_of(run.spots, [](const Spot& s) { return s.clearM > 1; });
        });
        return open ? Use::Greenhouse
               : space.tunnel || (height < passageHeightM &&
                                  space.bounds.right - space.bounds.left >= passageShare * height)
                   ? Use::Passage
                   : Use::Room;
    }

    const Site& site;
    Structure structure;
    std::size_t wayCount = 0;
};
} // namespace

bool underGround(const std::function<bool(WorldPoint)>& rock, const Bounds& room) {
    constexpr int n = 7;
    int inRock = 0;
    for (int k = 0; rock && k < n * n; ++k) {
        const double x = (k % n + .5) / n, y = (k / n + .5) / n;
        inRock += rock({room.left + x * (room.right - room.left), room.top + y * (room.bottom - room.top)});
    }
    return 2 * inRock > n * n;
}

std::vector<Space> survey(const Site& site) {
    return Surveyor(site).spaces();
}
} // namespace prkos::interiors
