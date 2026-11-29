#include "riot/localSeed.hpp"
#include "riot/rockComposition.hpp"
#include "roomPlanning.hpp"
#include <algorithm>
#include <cmath>

namespace riot::architecture::enclosure {
namespace {
// Metre-space cubic Beziers. Two joined segments share a vertical tangent at the shoulder.
// Separate horizontal controls at the sill and crown let the casting flow into both slabs.
void cubic(Ring& line, WorldPoint a, WorldPoint b, WorldPoint c, WorldPoint d) {
    if (line.empty()) {
        line.push_back(a);
    }
    for (int i = 1; i <= 12; ++i) {
        const double t = i / 12., u = 1. - t;
        auto axis = [&](double p, double q, double r, double s) {
            return u * u * u * p + 3 * t * u * u * q + 3 * t * t * u * r + t * t * t * s;
        };
        line.push_back({axis(a.x, b.x, c.x, d.x), axis(a.y, b.y, c.y, d.y)});
    }
}
Ring flank(WorldPoint top, WorldPoint foot, double upper, double waist, double lower, double spring) {
    const double height = foot.y - top.y;
    WorldPoint mid{std::lerp(top.x, foot.x, spring) + waist, top.y + height * spring};
    Ring line;
    cubic(line, top, {top.x + upper, top.y}, {mid.x, mid.y - .24 * height}, mid);
    cubic(line, mid, {mid.x, mid.y + .19 * height}, {foot.x + lower, foot.y}, foot);
    return line;
}
bool freeVolume(const Room& room, const Site& site, Bounds sweep) {
    auto hits = [&](Bounds box) {
        return overlaps(sweep.left, sweep.right, box.left, box.right) &&
               overlaps(sweep.top, sweep.bottom, box.top, box.bottom);
    };
    // The same conservative sweep protects partial neighbours, mixed geology and authored voids.
    return std::ranges::none_of(
               site.regions,
               [&](const auto& peer) {
                   if (peer.id == room.mark->id) {
                       return false;
                   }
                   auto bounds = peer.bounds;
                   const auto own = room.mark->bounds;
                   if (peer.envelope && peer.envelope->organicContours &&
                       (bounds.right < own.left - jointM || bounds.left > own.right + jointM)) {
                       bounds.left -= organicReachM;
                       bounds.right += organicReachM;
                   }
                   return hits(bounds);
               }) &&
           std::ranges::none_of(site.rock, [&](const auto& rock) { return hits(rock.second->bounds); }) &&
           std::ranges::none_of(site.protectedSpace, [&](const auto& space) { return hits(space.bounds); });
}
bool automatic(const Room& room, const std::string& side) {
    const auto& edit = choice(*room.mark, side);
    return edit.lockedProfile.empty() && edit.riseM == 0. && edit.bowM == 0.;
}
} // namespace

double slabDepth(const Room& room, const std::string& side) {
    const double specified = choice(*room.mark, side).thicknessM;
    const auto& line = room.building.profiles.at(side);
    return specified > 0. ? specified : std::clamp(.16 + .014 * (line.back().x - line.front().x), .19, .54);
}
void fitOrganicEnvelope(Room& room, const Site& site) {
    const auto b = room.mark->bounds;
    const double width = b.right - b.left, height = b.bottom - b.top;
    if (width < 3.2 || height < 2.75 || room.mark->envelope->excavate) {
        return;
    }
    auto& profiles = room.building.profiles;
    auto& roof = profiles.at("roof");
    const bool wing = room.mark->purpose == "wing", hall = room.mark->purpose == "hall";
    const double rise = std::min({height * (wing ? .36 : hall ? .32 : .24), width * .20, 2.4});
    const double crest = wing ? .72 : hall ? .50 : .34;
    const Bounds crown{roof.front().x, roof.back().x, b.top - rise, b.top + jointM};
    auto crossesCrown = [&](const organic::Path& route) {
        const auto above = profileSpan(route.points, false, crown.left, crown.right);
        return !above.empty() && std::ranges::max(above, {}, &WorldPoint::y).y >= crown.top - .55 &&
               std::ranges::min(above, {}, &WorldPoint::y).y <= b.top + .16;
    };
    if (room.roofOwner.empty() && automatic(room, "roof") && freeVolume(room, site, crown) &&
        std::ranges::none_of(site.fitSurfaces, crossesCrown)) {
        const auto a = roof.front(), z = roof.back();
        const WorldPoint ridge{std::lerp(a.x, z.x, crest), b.top - rise};
        roof.clear();
        cubic(roof, a, {std::lerp(a.x, ridge.x, .38), a.y}, {std::lerp(a.x, ridge.x, .61), ridge.y}, ridge);
        cubic(roof, ridge, {std::lerp(ridge.x, z.x, .48), ridge.y}, {std::lerp(ridge.x, z.x, .74), z.y}, z);
    }
    for (bool west : {true, false}) {
        const std::string side = west ? "left" : "right";
        auto& line = profiles.at(side);
        const auto top = line.front(), foot = line.back();
        const double sign = west ? -1. : 1.;
        // Exclude the neighbouring storey's shared slab from the lateral sweep.
        const double edge = west ? b.left : b.right;
        Bounds sweep{std::min(edge - sign * .86, edge + sign * organicReachM),
                     std::max(edge - sign * .86, edge + sign * organicReachM), b.top + jointM,
                     b.bottom - jointM};
        if (!freeVolume(room, site, sweep) || top.y + personM + slabDepth(room, "roof") >= foot.y ||
            std::abs(top.x - foot.x) > 2.) {
            continue;
        }
        // A nearby platform needs a face within socket reach. Keep this flank closer to the
        // authored endpoint while allowing the opposite wall its full sweep.
        const bool landing = std::ranges::any_of(site.fitSurfaces, [&](const auto& path) {
            const auto end = west ? path.points.front() : path.points.back();
            return std::abs(end.x - edge) < .85 && end.y > top.y && end.y < foot.y - .45;
        });
        const double scale = std::min({height * .34, width * .15, 1.75});
        const double reach = landing ? std::min(.42, scale) : scale * (west == wing ? .62 : 1.);
        const auto& edit = choice(*room.mark, side);
        const double stock = edit.thicknessM > 0 ? edit.thicknessM : std::clamp(.11 * height, .34, .80);
        const double waist = reach * .70 - edit.bowM;
        if (std::abs(waist) + stock > organicReachM || std::abs(waist) > width * .22) {
            continue;
        }
        // The shoulder and shoe have independent control points. On the inside they terminate
        // at the soffit and tread. On the outside they reach the upper roof and underside of the floor.
        const double spring = west ? .35 : .58;
        auto soffit = top, underside = foot;
        soffit.y += slabDepth(room, "roof");
        underside.y += slabDepth(room, "floor");
        auto inner = flank(soffit, foot, sign * reach * 1.12, sign * waist, sign * reach * .46, spring);
        inner.insert(inner.begin(), top);
        auto outer = flank(top, underside, sign * (reach * 1.12 + stock * 1.50), sign * (waist + stock),
                           sign * (reach * .46 + stock * 1.55), spring - .06);
        // Both curves are monotone in Y. Checking the union of their knot heights proves that
        // no linear segment reverses the section under an extreme local bow or a thin wall edit.
        auto ordered = [&](WorldPoint p) {
            const auto nominal = crossCoordinate(inner, true, p.y);
            const auto exterior = crossCoordinate(outer, true, p.y);
            return !nominal || !exterior || sign * (*exterior - *nominal) >= 0.;
        };
        auto withinReach = [&](WorldPoint p) { return std::abs(p.x - edge) <= organicReachM; };
        if (!std::ranges::all_of(inner, ordered) || !std::ranges::all_of(outer, ordered) ||
            !std::ranges::all_of(outer, withinReach) || (!edit.lockedProfile.empty() && line != inner)) {
            continue;
        }
        line = std::move(inner);
        room.outerFaces[side] = std::move(outer);
    }
}

Ring castWallInterval(const Room& room, const std::string& side, double top, double bottom,
                      const Site& site) {
    const auto& face = room.building.profiles.at(side);
    const auto& outer = room.outerFaces.at(side);
    auto inner = profileSpan(face, true, top, bottom);
    auto exterior = profileSpan(outer, true, top, bottom == face.back().y ? outer.back().y : bottom);
    const int inward = side == "left" ? 1 : -1;
    const Id boundary(side.begin(), side.end());
    for (const auto& route : site.routes) {
        const auto socket =
            compositeId({u"face", room.mark->id, boundary, route.path.id, std::int64_t(inward)});
        if (!route.carriedByWall || std::ranges::find(route.roots, socket) == route.roots.end()) {
            continue;
        }
        // Broaden only the metal below a verified deck into its shoulder. Sample the same
        // solid interval at the return's spring, belly and toe so short landings also resolve.
        const auto tip = inward > 0 ? route.path.points.front() : route.path.points.back();
        const double span = route.path.points.back().x - route.path.points.front().x;
        const double start = tip.y + .18, length = std::min(1.55, .36 * span);
        if (inner.size() < 2 || bottom <= start || top >= start + length || length <= .05) {
            continue;
        }
        const double swell = std::min(.85, .18 * span);
        const auto interval = profileSpan(inner, true, start, start + length);
        if (interval.empty()) {
            continue;
        }
        const double left = std::ranges::min(interval, {}, &WorldPoint::x).x - (inward < 0 ? swell : 0.);
        const double right = std::ranges::max(interval, {}, &WorldPoint::x).x + (inward > 0 ? swell : 0.);
        auto obstructs = [&](const organic::Path& path) {
            const auto walk = profileSpan(path.points, false, left, right);
            return !walk.empty() && std::ranges::max(walk, {}, &WorldPoint::y).y + .05 >= start &&
                   std::ranges::min(walk, {}, &WorldPoint::y).y - 2.05 <= start + length;
        };
        if (std::ranges::any_of(site.fitSurfaces, obstructs) ||
            std::ranges::any_of(site.protectedSpace, [&](const auto& volume) {
                const auto b = volume.bounds;
                return overlaps(left, right, b.left, b.right) &&
                       overlaps(start, start + length, b.top, b.bottom);
            })) {
            continue;
        }
        for (int i = 0; i <= 12; ++i) {
            const double y = start + length * i / 12.;
            const auto x = crossCoordinate(inner, true, y);
            const auto pos = std::ranges::lower_bound(inner, y, {}, &WorldPoint::y);
            if (x && pos != inner.end() && pos->y != y) {
                inner.insert(pos, {*x, y});
            }
        }
        for (auto& point : inner) {
            const double t = std::clamp((point.y - start) / length, 0., 1.);
            // Quartic with zero displacement and slope at both joins.
            point.x += inward * swell * 16. * t * t * (1. - t) * (1. - t);
        }
    }
    inner.insert(inner.end(), exterior.rbegin(), exterior.rend());
    if (inner.size() > 1 && inner.front() == inner.back()) {
        inner.pop_back();
    }
    return inner;
}
} // namespace riot::architecture::enclosure
