#include "prkos/level/excavation.hpp"
#include "prkos/core/localSeed.hpp"
#include "prkos/geometry/solidCuts.hpp"
#include "prkos/procgen/architecture/roomBoundary.hpp"
#include "tunnels.hpp"
#include <algorithm>
#include <cmath>
#include <ranges>

namespace prkos {
namespace {
// Clearance between the outer face of a wall and the cut, and between the roof and the cut. The roof
// slab hangs inside the room's bounds, so only a little room is needed above it.
constexpr double wallClearanceM = .05, roofClearanceM = .18;
// Walk lines this far below the bottom of a cut are hidden under the floor slab, so they go too.
constexpr double floorReachM = .35;
// Ground this close under a room's floor slab takes the room down onto it; further down, the room stands
// on props or pedestals (architecture README, "Supports").
constexpr double settleM = .18;
constexpr double stripM = .25; // the width of the strips a room is dug in

// Depth of the automatic or authored section on one side of a room (see roomBoundaries.cpp).
double thickness(const architecture::Region& room, const std::string& side, double span, bool vertical) {
    const auto edit = room.envelope->boundaries.find(side);
    return architecture::roomThickness(edit == room.envelope->boundaries.end() ? 0. : edit->second.thicknessM,
                                       span, vertical, false);
}

// The parts of a walk line (strictly increasing X) that lie outside a box.
std::vector<Ring> outside(const Ring& line, Bounds box) {
    auto in = [&](WorldPoint p) {
        return p.x > box.left && p.x < box.right && p.y > box.top && p.y < box.bottom;
    };
    std::vector<Ring> parts;
    Ring current;
    auto keep = [&](WorldPoint a, WorldPoint b) {
        if (current.empty() || current.back() != a) {
            if (current.size() >= 2) {
                parts.push_back(std::move(current));
            }
            current = {a};
        }
        current.push_back(b);
    };
    for (size_t i = 1; i < line.size(); ++i) {
        const auto a = line[i - 1], b = line[i];
        std::vector<double> stations{0., 1.};
        for (const double x : {box.left, box.right}) {
            if ((a.x < x) != (b.x < x)) {
                stations.push_back((x - a.x) / (b.x - a.x));
            }
        }
        for (const double y : {box.top, box.bottom}) {
            if ((a.y < y) != (b.y < y)) {
                stations.push_back((y - a.y) / (b.y - a.y));
            }
        }
        std::ranges::sort(stations);
        auto at = [&](double t) { return WorldPoint{std::lerp(a.x, b.x, t), std::lerp(a.y, b.y, t)}; };
        for (size_t k = 1; k < stations.size(); ++k) {
            const auto p = at(stations[k - 1]), q = at(stations[k]);
            if (q.x > p.x && !in(at((stations[k - 1] + stations[k]) * .5))) {
                keep(k == 1 ? a : p, k + 1 == stations.size() ? b : q);
            }
        }
    }
    if (current.size() >= 2) {
        parts.push_back(std::move(current));
    }
    // A cut along the shared side of two strips leaves nothing a runner could stand on.
    std::erase_if(parts, [](const Ring& part) { return part.back().x - part.front().x < 1e-3; });
    return parts;
}
} // namespace

std::optional<Installation> installation(const architecture::Region& region, std::uint32_t seed,
                                         double scale) {
    const auto b = region.bounds;
    if (!region.envelope || region.reservationOnly || region.purpose == "exterior" ||
        !(region.layer.empty() || region.layer == "gameplay") ||
        std::ranges::find(region.constraints, "keep-empty") != region.constraints.end() ||
        b.right <= b.left || b.bottom <= b.top) {
        return std::nullopt;
    }
    // The shell at its fullest, as if nothing stood beside it. A wall stands outside its inner face
    // and is 32 % thicker at its sill (plateOutline); the roof slab hangs under the roof line; the
    // floor slab hangs below the floor line, so the cut goes down to the slab's underside.
    const auto outline = architecture::roomOutline(region, seed, {}, scale);
    const double height = b.bottom - b.top, width = b.right - b.left;
    auto wall = [&](const char* side) {
        return 1.32 * thickness(region, side, height, true) + wallClearanceM;
    };
    Ring top;
    for (auto it = outline.left.rbegin(); it != outline.left.rend(); ++it) {
        top.push_back({it->x - wall("left"), it->y - roofClearanceM});
    }
    for (const auto p : outline.roof) {
        top.push_back({p.x, p.y - roofClearanceM});
    }
    for (const auto p : outline.right) {
        top.push_back({p.x + wall("right"), p.y - roofClearanceM});
    }
    const auto shape = architecture::effectiveShape(region, seed);
    const double dip = std::max({0., -shape.floorRiseM, -shape.floorBowM});
    const double bottom = b.bottom + dip + thickness(region, "floor", width, false);
    const auto [low, high] = std::ranges::minmax(top | std::views::transform(&WorldPoint::x));
    Installation result{{low, high, INFINITY, bottom}, {}};
    // Dig in strips that follow the shell's top, so a vault or a pitched roof keeps rock close over it.
    for (double x = low; x < high - 1e-9; x += stripM) {
        const double z = std::min(high, x + stripM);
        double highest = INFINITY;
        for (size_t i = 1; i < top.size(); ++i) {
            auto a = top[i - 1], c = top[i];
            if (a.x > c.x) {
                std::swap(a, c);
            }
            const double l = std::max(x, a.x), r = std::min(z, c.x);
            if (r < l) {
                continue;
            }
            auto at = [&](double u) {
                return c.x > a.x ? std::lerp(a.y, c.y, (u - a.x) / (c.x - a.x)) : std::min(a.y, c.y);
            };
            highest = std::min({highest, at(l), at(r)});
        }
        if (!std::isfinite(highest)) {
            continue;
        }
        auto& strips = result.strips;
        if (!strips.empty() && std::abs(strips.back().top - highest) < 1e-9 && strips.back().right == x) {
            strips.back().right = z;
        } else {
            strips.push_back({x, z, highest, bottom});
        }
        result.box.top = std::min(result.box.top, highest);
    }
    return result;
}

namespace {
// Whether digging a room's shape keeps the ground whole: every strip it adds to the plain box leaves
// rock over it, or lies in the open, and no walk line runs through it. A vault would otherwise break
// through the thin rock over the room, or cut the walk on top of it.
bool keepsCover(const Installation& shaped, const Installation& plain, const GroundSurvey& ground) {
    auto rock = [&](WorldPoint p) {
        return std::ranges::any_of(ground.solids,
                                   [&](const auto& entry) { return entry.second->contains(p); });
    };
    for (const auto strip : shaped.strips) {
        const double mid = (strip.left + strip.right) * .5;
        double floor = strip.bottom; // the plain box's top under this strip, if it reaches here
        for (const auto box : plain.strips) {
            if (mid > box.left && mid < box.right) {
                floor = box.top;
            }
        }
        if (strip.top >= floor - 1e-6) {
            continue;
        }
        bool inRock = false;
        for (double y = strip.top + .05; y < floor; y += .2) {
            inRock |= rock({mid, y});
        }
        if (inRock && !rock({mid, strip.top - .4})) {
            return false;
        }
        for (const auto& walk : ground.walks) {
            const auto y = sampleSurface(walk.points, mid);
            if (y && *y > strip.top && *y < floor) {
                return false;
            }
        }
    }
    return true;
}
} // namespace

const Excavation& Excavator::dig(const LevelDocument& document, const GroundSurvey& ground) {
    // A room is dug in when its interior or its floor slab reaches into a solid, or the ground lies
    // just under the slab: a room standing on the ground is set into it and lies on its own floor. A
    // room only touching the ground with a wall is left alone.
    std::vector<tunnels::Installed> installed;
    std::map<Id, architecture::Cavity> cavities;
    std::vector<std::pair<Id, Bounds>> digs; // in a stable order, so cuts always apply alike
    std::map<Id, std::vector<Bounds>> strips;
    std::map<Id, double> scales;
    for (const auto& region : document.regions) {
        auto room = installation(region, document.authored.seed);
        if (!room) {
            continue;
        }
        // A shape that would break the ground over the room is dug at half its departure, or none.
        const auto plain = *installation(region, document.authored.seed, 0.);
        double scale = 1.;
        for (const double fallback : {.5, 0.}) {
            if (keepsCover(*room, plain, ground)) {
                break;
            }
            scale = fallback;
            room = installation(region, document.authored.seed, scale);
        }
        scales[region.id] = scale;
        const auto box = room->box;
        installed.push_back({&region, box});
        strips[region.id] = std::move(room->strips);
        const auto b = region.bounds;
        const Bounds interior{b.left + .04, b.right - .04, b.top + .04, box.bottom + settleM};
        if (interior.right > interior.left && interior.bottom > interior.top &&
            std::ranges::any_of(ground.solids, [&](const auto& entry) {
                return geometry::overlaps(*entry.second, interior);
            })) {
            // Rock behind the middle of the room, where a rear window would be, buries it.
            const double quarter = (b.bottom - b.top) * .25;
            const Bounds middle{interior.left, interior.right, b.top + quarter, b.bottom - quarter};
            const bool buried = std::ranges::any_of(
                ground.solids, [&](const auto& entry) { return geometry::overlaps(*entry.second, middle); });
            cavities[region.id] = {box, buried, scales.at(region.id)};
        }
    }
    std::ranges::sort(installed, {}, [](const auto& room) { return room.region->id; });
    for (const auto& [room, cavity] : cavities) {
        for (const auto strip : strips.at(room)) {
            digs.emplace_back(room, strip);
        }
    }
    Excavation result;
    // Passages through the rock, so that every room can be reached (tunnels.hpp).
    for (auto& tunnel : tunnels::plan(installed, ground, document.tunnels)) {
        Bounds extent = tunnel.boxes.front();
        for (const auto box : tunnel.boxes) {
            digs.emplace_back(tunnel.region.id, box);
            extent = {std::min(extent.left, box.left), std::max(extent.right, box.right),
                      std::min(extent.top, box.top), std::max(extent.bottom, box.bottom)};
        }
        cavities[tunnel.region.id] = {extent, true};
        result.passages.push_back(std::move(tunnel.region));
    }

    std::map<Id, Cut> next;
    for (const auto& [id, solid] : ground.solids) {
        std::vector<Bounds> boxes;
        for (const auto& [owner, box] : digs) {
            if (geometry::overlaps(*solid, box)) {
                boxes.push_back(box);
                result.cuts[owner] = cavities.at(owner);
            }
        }
        if (boxes.empty()) {
            result.ground.solids.emplace(id, solid);
            continue;
        }
        const auto old = previous.find(id);
        Cut cut;
        if (old != previous.end() && old->second.source == solid && old->second.boxes == boxes) {
            cut = old->second;
        } else {
            std::vector<SolidRegion> pieces{*solid};
            for (const auto box : boxes) {
                std::vector<SolidRegion> remaining;
                for (auto& piece : pieces) {
                    const auto parts =
                        geometry::overlaps(piece, box) ? geometry::cutBox(piece, box) : std::nullopt;
                    if (!parts) {
                        remaining.push_back(std::move(piece)); // untouched, or too degenerate to cut
                        continue;
                    }
                    remaining.insert(remaining.end(), parts->begin(), parts->end());
                }
                pieces = std::move(remaining);
            }
            cut = {solid, boxes, {}};
            for (size_t i = 0; i < pieces.size(); ++i) {
                // The first piece keeps the solid's identity; the rest are numbered after it.
                cut.pieces.emplace_back(i == 0 ? id : compositeId({id, u"part", std::int64_t(i)}),
                                        std::make_shared<const SolidRegion>(std::move(pieces[i])));
            }
        }
        for (const auto& [pieceId, piece] : cut.pieces) {
            result.ground.solids.emplace(pieceId, piece);
        }
        next.emplace(id, std::move(cut));
    }

    // A room standing a little above the ground is set into it without taking any rock away: it still
    // stands on the rock under its slab.
    for (const auto& [room, cavity] : cavities) {
        result.cuts.try_emplace(room, cavity);
    }

    // Walk lines end at the sides of a cut. The room's own floor slab is the floor inside it.
    for (const auto& walk : ground.walks) {
        std::vector<Ring> parts{walk.points};
        for (const auto& [owner, box] : digs) {
            std::vector<Ring> remaining;
            for (const auto& part : parts) {
                auto pieces = outside(part, {box.left, box.right, box.top, box.bottom + floorReachM});
                remaining.insert(remaining.end(), pieces.begin(), pieces.end());
            }
            parts = std::move(remaining);
        }
        for (size_t i = 0; i < parts.size(); ++i) {
            result.ground.walks.push_back(
                {i == 0 ? walk.id : compositeId({walk.id, u"part", std::int64_t(i)}), std::move(parts[i])});
        }
    }
    previous = std::move(next);
    latest = std::move(result);
    return latest;
}
} // namespace prkos
