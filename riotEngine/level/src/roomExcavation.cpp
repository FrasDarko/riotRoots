#include "riot/procgen/legacyTerrain/contourChecks.hpp"
#include "riot/level/geologicalPlan.hpp"
#include "riot/procgen/legacyTerrain/stemContour.hpp"
#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace riot::legacyTerrain {
namespace {
using organic::Bounds;
using organic::Id;
using organic::Ring;
using Edge = std::pair<WorldPoint, WorldPoint>;
using Key = std::pair<std::int64_t, std::int64_t>;
constexpr double epsilon = 1e-8;
bool solid(const RockSurface& r, WorldPoint p) {
    return insidePolygon(p, r.exterior) &&
           std::ranges::none_of(r.holes, [&](const auto& h) { return insidePolygon(p, h); });
}
bool inside(Bounds b, WorldPoint p) {
    return p.x > b.left && p.x < b.right && p.y > b.top && p.y < b.bottom;
}
Bounds installation(Bounds room) {
    return {room.left - .42, room.right + .42, room.top - .18, room.bottom + .20};
}
std::array<WorldPoint, 4> corners(Bounds b) {
    return {{{b.left, b.top}, {b.right, b.top}, {b.right, b.bottom}, {b.left, b.bottom}}};
}
bool crosses(const Ring& line, Bounds box) {
    const auto rect = corners(box);
    for (size_t i = 1; i < line.size(); ++i) {
        if (inside(box, line[i])) {
            return true;
        }
        for (size_t j = 0; j < 4; ++j) {
            if (detail::intersects(line[i - 1], line[i], rect[j], rect[(j + 1) % 4])) {
                return true;
            }
        }
    }
    return false;
}
bool touches(const RockSurface& rock, Bounds b) {
    const auto r = rock.bounds;
    if (b.left >= r.right || b.right <= r.left || b.top >= r.bottom || b.bottom <= r.top) {
        return false;
    }
    for (auto p : corners(b)) {
        if (solid(rock, p)) {
            return true;
        }
    }
    auto hits = [&](const Ring& ring) {
        if (ring.empty()) {
            return false;
        }
        return crosses(ring, b) || crosses({ring.back(), ring.front()}, b);
    };
    return hits(rock.exterior) || std::ranges::any_of(rock.holes, hits);
}
WorldPoint at(Edge e, double t) {
    return {std::lerp(e.first.x, e.second.x, t), std::lerp(e.first.y, e.second.y, t)};
}
// Split both contours at identical intersection events. Midpoint membership chooses which
// original edges survive and which edges of the excavation become new exposed rock faces.
std::shared_ptr<const RockSurface> subtractBox(const RockSurface& original, Bounds box) {
    std::vector<Edge> edges;
    auto collect = [&](const Ring& r) {
        auto prev = r.back();
        for (auto p : r) {
            edges.emplace_back(prev, p);
            prev = p;
        }
    };
    collect(original.exterior);
    for (const auto& hole : original.holes) {
        collect(hole);
    }
    const auto rect = corners(box);
    std::array<std::vector<double>, 4> breaks;
    for (auto& values : breaks) {
        values = {0., 1.};
    }
    std::vector<Edge> kept;
    auto split = [&](Edge e, std::vector<double>& values, auto keep) {
        std::ranges::sort(values);
        for (size_t i = 1; i < values.size(); ++i) {
            const double a = values[i - 1], b = values[i];
            if (b - a > 1e-11 && keep(at(e, (a + b) * .5))) {
                kept.emplace_back(at(e, a), at(e, b));
            }
        }
    };
    for (auto edge : edges) {
        std::vector<double> t{0., 1.};
        for (size_t j = 0; j < 4; ++j) {
            const auto a = rect[j], b = rect[(j + 1) % 4];
            const bool vertical = a.x == b.x;
            const double d = vertical ? edge.second.x - edge.first.x : edge.second.y - edge.first.y;
            if (std::abs(d) < epsilon) {
                continue;
            }
            const double u = vertical ? (a.x - edge.first.x) / d : (a.y - edge.first.y) / d;
            if (u < -epsilon || u > 1. + epsilon) {
                continue;
            }
            const auto p = at(edge, std::clamp(u, 0., 1.));
            const double v = vertical ? (p.y - a.y) / (b.y - a.y) : (p.x - a.x) / (b.x - a.x);
            if (v >= -epsilon && v <= 1. + epsilon) {
                t.push_back(std::clamp(u, 0., 1.));
                breaks[j].push_back(std::clamp(v, 0., 1.));
            }
        }
        split(edge, t, [&](WorldPoint p) { return !inside(box, p); });
    }
    for (size_t j = 0; j < 4; ++j) {
        split({rect[j], rect[(j + 1) % 4]}, breaks[j], [&](WorldPoint p) { return solid(original, p); });
    }
    // Quantize only endpoint lookup, never the published world coordinates. A non-manifold
    // tangent or a disconnected island rejects this local cut without disturbing the source.
    auto key = [](WorldPoint p) -> Key { return {std::llround(p.x * 1e7), std::llround(p.y * 1e7)}; };
    std::map<Key, WorldPoint> points;
    std::map<Key, std::vector<Key>> links;
    for (auto [a, b] : kept) {
        const auto x = key(a), y = key(b);
        if (x == y) {
            continue;
        }
        points.try_emplace(x, a);
        points.try_emplace(y, b);
        links[x].push_back(y);
        links[y].push_back(x);
    }
    if (std::ranges::any_of(links, [](const auto& entry) { return entry.second.size() != 2; })) {
        return {};
    }
    std::set<Key> visited;
    std::vector<Ring> rings;
    for (const auto& [start, neighbors] : links) {
        if (visited.contains(start)) {
            continue;
        }
        Ring ring;
        Key p = start, last = start;
        do {
            if (!visited.insert(p).second) {
                return {};
            }
            ring.push_back(points.at(p));
            const auto& n = links.at(p);
            const auto next = n.front() == last ? n.back() : n.front();
            last = p;
            p = next;
        } while (p != start);
        if (ring.size() < 3) {
            return {};
        }
        rings.push_back(std::move(ring));
    }
    if (rings.empty()) {
        return {};
    }
    auto area = [](const Ring& ring) {
        double sum = 0;
        auto a = ring.back();
        for (auto b : ring) {
            sum += detail::turn(ring.front(), a, b);
            a = b;
        }
        return std::abs(sum);
    };
    std::ranges::sort(rings, [&](const Ring& a, const Ring& b) { return area(a) > area(b); });
    auto result = std::make_shared<RockSurface>();
    result->exterior = std::move(rings.front());
    for (size_t i = 1; i < rings.size(); ++i) {
        if (!insidePolygon(rings[i].front(), result->exterior)) {
            return {};
        }
        result->holes.push_back(std::move(rings[i]));
    }
    result->bounds = original.bounds;
    std::vector<const Ring*> outlines{&result->exterior};
    for (const auto& hole : result->holes) {
        outlines.push_back(&hole);
    }
    result->triangles = detail::rockTriangles(outlines);
    return result->triangles.empty() ? nullptr : result;
}
} // namespace
size_t GeologicalPlan::excavateRooms(const LevelDocument& document) {
    if (std::ranges::none_of(document.regions, [](const auto& region) {
            return region.envelope && region.envelope->excavate;
        })) {
        const auto restored = cuts.size();
        cuts.clear();
        excavated.clear();
        cavities.clear();
        failedCuts.clear();
        return restored;
    }
    std::map<Id, std::vector<std::pair<Id, Bounds>>> requests;
    std::map<Id, Bounds> acceptedCuts;
    std::set<Id> rejected;
    for (const auto& region : document.regions) {
        if (!region.envelope || !region.envelope->excavate || region.reservationOnly ||
            region.purpose == "exterior") {
            continue;
        }
        // Reserve a small installation joint around the structural plates. An authored route,
        // a narrow severed neck or a cut spanning separate owners rejects the entire room operation.
        const auto b = region.bounds;
        const auto box = installation(b);
        Id target;
        for (const auto& [id, surface] : geometry.surfaces()) {
            if (touches(*surface, box)) {
                if (!target.empty()) {
                    rejected.insert(region.id);
                    break;
                }
                target = id;
            }
        }
        if (target.empty() || rejected.contains(region.id)) {
            continue;
        }
        // Excavation currently has a rectangular installation envelope. Reject incompatible
        // shape locks, protected routes and intersecting room claims before changing any geology.
        bool compatible = b.right - b.left >= .8 && b.bottom - b.top >= 1.75 &&
                          (region.layer.empty() || region.layer == "gameplay") &&
                          std::ranges::find(region.constraints, "keep-empty") == region.constraints.end();
        for (const auto& [side, edit] : region.envelope->boundaries) {
            if (edit.riseM != 0 || edit.bowM != 0 || edit.thicknessM > .4 || !edit.lockedProfile.empty()) {
                compatible = false;
            }
        }
        if (region.purpose == "wing") {
            compatible = false;
        }
        for (const auto& other : document.regions) {
            if (other.id == region.id || other.reservationOnly || other.purpose == "exterior" ||
                (!other.layer.empty() && other.layer != "gameplay")) {
                continue;
            }
            auto o = other.bounds;
            if (other.envelope && other.envelope->excavate) {
                // Two installation cuts need independent surviving feet. Keep their joints clear
                // as well as the authored volumes so the second subtraction cannot unseat the first.
                o = installation(o);
                o.bottom += .04;
            }
            if (std::min(box.right, o.right) > std::max(box.left, o.left) &&
                std::min(box.bottom + .04, o.bottom) > std::max(box.top, o.top)) {
                compatible = false;
            }
        }
        if (!compatible) {
            rejected.insert(region.id);
            continue;
        }
        const auto& source = *geometry.surfaces().at(target);
        bool valid = false;
        for (double f : {.06, .25}) {
            const double x = std::lerp(b.left, b.right, f), other = b.left + b.right - x;
            valid |=
                solid(source, {x, b.bottom + .24}) && solid(source, {other, b.bottom + .24}) && x < other;
        }
        for (const auto& line : document.authored.paths) {
            if (crosses(line.points, box)) {
                valid = false;
                break;
            }
        }
        if (!valid) {
            rejected.insert(region.id);
            continue;
        }
        requests[target].push_back({region.id, box});
    }
    decltype(cuts) next;
    RockComposition::Surfaces effective = geometry.surfaces();
    size_t rebuilt = 0;
    for (auto& [id, orders] : requests) {
        std::ranges::sort(orders, {}, &std::pair<Id, Bounds>::first);
        const auto& original = geometry.surfaces().at(id);
        const auto old = cuts.find(id);
        if (old != cuts.end() && old->second.source == original && old->second.orders == orders) {
            next.emplace(id, old->second);
        } else {
            Cut entry{original, orders, original, {}};
            for (const auto& [owner, b] : orders) {
                if (!touches(*entry.result, b)) {
                    entry.applied.insert(owner);
                    continue;
                }
                if (auto result = subtractBox(*entry.result, b)) {
                    entry.result = std::move(result);
                    entry.applied.insert(owner);
                }
            }
            next.emplace(id, std::move(entry));
            ++rebuilt;
        }
        const auto& cut = next.at(id);
        effective[id] = cut.result;
        for (const auto& [owner, b] : orders) {
            if (cut.applied.contains(owner)) {
                acceptedCuts[owner] = b;
            } else {
                rejected.insert(owner);
            }
        }
    }
    cuts = std::move(next);
    excavated = std::move(effective);
    cavities = std::move(acceptedCuts);
    failedCuts = std::move(rejected);
    return rebuilt;
}
} // namespace riot::legacyTerrain
