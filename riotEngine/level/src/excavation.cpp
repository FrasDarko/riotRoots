#include "riot/level/excavation.hpp"
#include "riot/core/localSeed.hpp"
#include "riot/geometry/solidCuts.hpp"
#include "riot/procgen/architecture/roomBoundary.hpp"
#include "tunnels.hpp"
#include <algorithm>
#include <cmath>

namespace riot {
namespace {
// Clearance between the outer face of a wall and the cut, and between the roof and the cut. The roof
// slab hangs inside the room's bounds, so only a little room is needed above it.
constexpr double wallClearanceM = .05, roofClearanceM = .18;
// Walk lines this far below the bottom of a cut are hidden under the floor slab, so they go too.
constexpr double floorReachM = .35;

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
    return parts;
}
} // namespace

std::optional<Bounds> installationBox(const architecture::Region& region) {
    const auto b = region.bounds;
    if (!region.envelope || region.reservationOnly || region.purpose == "exterior" ||
        !(region.layer.empty() || region.layer == "gameplay") ||
        std::ranges::find(region.constraints, "keep-empty") != region.constraints.end() ||
        b.right <= b.left || b.bottom <= b.top) {
        return std::nullopt;
    }
    // A wall stands outside the room and is 32 % thicker at its sill (plateOutline); the floor slab
    // hangs below the floor line, so the cut goes down to the slab's underside.
    const double height = b.bottom - b.top, width = b.right - b.left;
    auto wall = [&](const char* side) {
        return 1.32 * thickness(region, side, height, true) + wallClearanceM;
    };
    return Bounds{b.left - wall("left"), b.right + wall("right"), b.top - roofClearanceM,
                  b.bottom + thickness(region, "floor", width, false)};
}

const Excavation& Excavator::dig(const LevelDocument& document, const GroundSurvey& ground) {
    // A room is dug in when its interior reaches into a solid. A room standing on the ground, or
    // touching it with a wall, is left alone: it keeps the walk line under it as its floor.
    std::vector<tunnels::Installed> installed;
    std::map<Id, architecture::Cavity> cavities;
    std::vector<std::pair<Id, Bounds>> digs; // in a stable order, so cuts always apply alike
    for (const auto& region : document.regions) {
        const auto box = installationBox(region);
        if (!box) {
            continue;
        }
        installed.push_back({&region, *box});
        const auto b = region.bounds;
        const Bounds interior{b.left + .04, b.right - .04, b.top + .04, b.bottom - .04};
        if (interior.right > interior.left && interior.bottom > interior.top &&
            std::ranges::any_of(ground.solids, [&](const auto& entry) {
                return geometry::overlaps(*entry.second, interior);
            })) {
            // Rock behind the middle of the room, where a rear window would be, buries it.
            const double quarter = (b.bottom - b.top) * .25;
            const Bounds middle{interior.left, interior.right, b.top + quarter, b.bottom - quarter};
            const bool buried = std::ranges::any_of(
                ground.solids, [&](const auto& entry) { return geometry::overlaps(*entry.second, middle); });
            cavities[region.id] = {*box, buried};
        }
    }
    std::ranges::sort(installed, {}, [](const auto& room) { return room.region->id; });
    for (const auto& [room, cavity] : cavities) {
        digs.emplace_back(room, cavity.box);
    }
    Excavation result;
    // Passages through the rock, so that every room can be reached (tunnels.hpp).
    for (auto& tunnel : tunnels::plan(installed, ground)) {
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
} // namespace riot
