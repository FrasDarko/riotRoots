// Where the windows of finished buildings go: the rear wall of each room and tunnel, what stands before it,
// in it and behind it.
#include "prkos/geometry/perspective.hpp"
#include "prkos/geometry/planeField.hpp"
#include "windows.hpp"
#include <algorithm>
#include <cmath>

namespace prkos::buildings::detail {
namespace {
using geometry::contoursOf;
using geometry::distanceField;
using geometry::gridOver;
/// Behind a window this much space must be free, metres.
constexpr double freeBehindM = .25;
/// A window keeps this far from the edge of its wall beyond the cove there, but at least `leastMarginM`.
constexpr double pastCoveM = .05, leastMarginM = .25;
/// ... this far from what hides the wall behind it: a ceiling, the front of a deck, seen from above ...
constexpr double pastHiddenM = .1;
/// ... and this far from a support that comes nearer to the wall than `touchesM`.
constexpr double supportMarginM = .3, touchesM = .35;

double depthOf(const Interior& inside) {
    return inside.depthM;
}
bool overlap(const Bounds& a, const Bounds& b) {
    return a.left < b.right && b.left < a.right && a.top < b.bottom && b.top < a.bottom;
}
Bounds around(std::span<const Ring> rings, double margin) {
    Bounds b{1e300, -1e300, 1e300, -1e300};
    for (const auto& ring : rings) {
        for (const auto p : ring) {
            b = {std::min(b.left, p.x - margin), std::max(b.right, p.x + margin),
                 std::min(b.top, p.y - margin), std::max(b.bottom, p.y + margin)};
        }
    }
    return b;
}
std::vector<Ring> lowered(std::span<const Ring> rings, double by) {
    std::vector<Ring> moved(rings.begin(), rings.end());
    for (auto& ring : moved) {
        for (auto& p : ring) {
            p.y += by;
        }
    }
    return moved;
}
/// The part of a support that comes as far back as the wall: where its outline holds a disc so large that the
/// support is that thick there (supportHalfThickness()), as at its roots and forks.
std::vector<Ring> touching(const Support& support, double faceM) {
    const double thick = faceM - touchesM - support.depth.middleM;
    if (support.outline.empty() || thick >= support.depth.limitM) {
        return {};
    }
    double low = 0, high = 8;
    for (int step = 0; step < 24; ++step) {
        const double r = (low + high) / 2;
        (supportHalfThickness(r, support.depth.limitM) < thick ? low : high) = r;
    }
    if (high > 7.9) {
        return {};
    }
    const auto grid = gridOver(around(support.outline, 0), .08, .2);
    const auto core = contoursOf(distanceField(support.outline, grid, high + .2), grid, -high);
    return contoursOf(distanceField(core, grid, high + .2), grid, high);
}
} // namespace

void addWindows(std::vector<Building>& built, std::span<const Room> rooms, std::span<const Bounds> hollows,
                std::span<const Tunnel> tunnels, const Style& style, const Surroundings& surroundings) {
    // The layout must not change with the view: what hides a wall is taken as the default view shows it.
    const double rise = Perspective{}.rise;
    std::vector<const CastWindow*> previous;
    for (const auto& building : surroundings.previous) {
        for (const auto& window : building.windows) {
            if (window.key != 0) {
                previous.push_back(&window);
            }
        }
    }
    for (auto& building : built) {
        // One wall: the rear wall at `faceM`, for the windows of a room or of a tunnel.
        const auto cast = [&](const Id& owner, std::span<const Window> windows, double faceM, double wallM,
                              std::optional<Bounds> within) {
            if (windows.empty()) {
                return;
            }
            WindowSite site{owner, faceM, wallM, false, {}, 0, within, {}, {}};
            for (const auto& inside : building.interior) {
                if (std::abs(depthOf(inside) - faceM) < 1e-9) {
                    site.wall.insert(site.wall.end(), inside.rings.begin(), inside.rings.end());
                }
            }
            if (site.wall.empty()) {
                return;
            }
            const double cove = style.rounded ? std::min(style.rearCoveM, .45 * faceM) : 0.;
            site.marginM = std::max(cove + pastCoveM, leastMarginM);
            const auto wallBox = around(site.wall, .5);
            // The structure in front: decks and platforms in a room reach back to the wall, and their fronts
            // and the ceiling's hide what lies a little lower on it.
            std::vector<Ring> section;
            for (const auto& part : building.section) {
                section.push_back(part.ring);
            }
            for (const double share : {0., .4, .7, 1.}) {
                site.obstacles.push_back(
                    {lowered(section, share * rise * faceM), share > 0 ? pastHiddenM : site.marginM, true});
            }
            for (const auto& other : built) {
                for (const auto& support : other.supports) {
                    if (!overlap(around(support.outline, .5), wallBox)) {
                        continue;
                    }
                    if (auto rings = touching(support, faceM); !rings.empty()) {
                        site.obstacles.push_back({std::move(rings), supportMarginM, true});
                    }
                    site.obstacles.push_back(
                        {lowered(support.outline, rise * (faceM - support.depth.middleM)), 0, false});
                }
                // A space that reaches further back closes the wall off from outside.
                for (const auto& inside : other.interior) {
                    if (depthOf(inside) > faceM + .05) {
                        site.obstacles.push_back({inside.rings, style.wallM + .1, true});
                    }
                }
            }
            if (!within) {
                for (const auto& hollow : building.hollows) {
                    site.obstacles.push_back({{hollow.box}, leastMarginM, true});
                }
            }
            if (surroundings.rock || surroundings.rockBehind) {
                site.blocked = [&, faceM, wallM](WorldPoint p) {
                    return (surroundings.rock && surroundings.rock(p)) ||
                           (surroundings.rockBehind &&
                            surroundings.rockBehind(p, faceM, faceM + wallM + freeBehindM));
                };
            }
            std::vector<CastWindow> done; // of this wall
            for (const auto& window : building.windows) {
                if (!window.roof && std::abs(window.faceM - faceM) < 1e-9) {
                    done.push_back(window);
                }
            }
            for (size_t w = 0; w < windows.size(); ++w) {
                if (windows[w].roof) {
                    continue; // addRoofWindows
                }
                done.push_back(castWindow(windows[w], w, site, done, previous));
                building.windows.push_back(done.back());
            }
        };
        for (size_t i = 0; i < rooms.size(); ++i) {
            if (std::ranges::find(building.rooms, rooms[i].id) != building.rooms.end()) {
                cast(rooms[i].id, rooms[i].windows, style.depthM, style.wallM, hollows[i]);
            }
        }
        for (const auto& tunnel : tunnels) {
            if (std::ranges::find(building.tunnels, tunnel.id) != building.tunnels.end()) {
                cast(tunnel.id, tunnel.windows, tunnel.depth(style), tunnel.wall(style), std::nullopt);
            }
        }
        for (size_t i = 0; i < rooms.size(); ++i) {
            if (std::ranges::find(building.rooms, rooms[i].id) != building.rooms.end()) {
                addRoofWindows(building, rooms[i], hollows[i], style, built, surroundings, previous);
            }
        }
    }
}
} // namespace prkos::buildings::detail
