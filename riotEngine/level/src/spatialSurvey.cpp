#include "riot/geometry/polygonSlabs.hpp"
#include "spatialEvidence.hpp"
#include "riot/procgen/legacyTerrain/profile.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <nlohmann/json.hpp>
namespace riot {
namespace {
using Json = nlohmann::json;
using Cell = std::array<WorldPoint, 4>;
constexpr double epsilon = 1e-8;
struct Strip {
    std::string id, part, key;
    organic::Ring line;
    double depth;
    organic::Ring lower;
};
struct Edge {
    size_t strip;
    WorldPoint a, b;
};
struct Passage {
    size_t index;
    double low, high;
};
double ordinate(WorldPoint a, WorldPoint b, double x) {
    return std::lerp(a.y, b.y, (x - a.x) / (b.x - a.x));
}
std::vector<Strip> collect(const LevelDocument& doc, const ConstructionIslands& islands) {
    std::vector<Strip> strips;
    auto add = [&](const auto& id, std::string part, organic::Ring points, double depth) {
        const auto owner = idText(id);
        auto lower = points;
        for (auto& p : lower) {
            p.y += depth;
        }
        strips.push_back(
            {owner, part, Json::array({owner, part, 0}).dump(), std::move(points), depth, std::move(lower)});
    };
    // The organic reference's static tread uses the 0.55 m section. Rear and unseated
    // paths are visible intent and cannot close an interval in the gameplay plane.
    for (const auto& [key, island] : islands.assemblies()) {
        for (size_t i = 0; i < island.world->gameplay.size(); ++i) {
            const auto& path = island.world->gameplay[i];
            const auto setting = doc.settings.find(path.id);
            if (island.world->decisions[i].rejection.empty() &&
                (setting == doc.settings.end() || !setting->second.rear)) {
                add(path.id, "tread", path.points, .55);
            }
        }
    }
    // A geological bridge is solid above a hole and solid below it. Preserve both
    // intervals in the shared sweep. Join adjacent trapezoids with matching endpoints
    // so ordinary contour stations do not split a room or create internal walls.
    auto collectSolid = [&](const std::string& owner, const std::string& part,
                            const std::vector<const organic::Ring*>& rings) {
        const size_t first = strips.size();
        geometry::ringSlabs(rings, [&](const organic::Ring& slab) {
            if (slab[1].x - slab[0].x <= epsilon) {
                return;
            }
            for (size_t index = first; index < strips.size(); ++index) {
                auto& run = strips[index];
                if (run.line.back().x == slab[0].x && std::abs(run.line.back().y - slab[0].y) <= epsilon &&
                    std::abs(run.lower.back().y - slab[3].y) <= epsilon) {
                    run.line.push_back(slab[1]);
                    run.lower.push_back(slab[2]);
                    return;
                }
            }
            strips.push_back({owner,
                              part,
                              Json::array({owner, part, strips.size() - first}).dump(),
                              {slab[0], slab[1]},
                              0.,
                              {slab[3], slab[2]}});
        });
    };
    for (const auto& [id, rock] : islands.geology().surfaces()) {
        std::vector<const organic::Ring*> rings{&rock->exterior};
        for (const auto& hole : rock->holes) {
            rings.push_back(&hole);
        }
        collectSolid(idText(id), "rock", rings);
    }
    for (const auto& [key, site] : islands.architectureSites()) {
        for (const auto& building : site.plan->buildings) {
            for (const auto& piece : building.shell) {
                if (!piece.properties.physical) {
                    continue;
                }
                std::vector<const organic::Ring*> rings{&piece.outline};
                for (const auto& hole : piece.holes) {
                    rings.push_back(&hole);
                }
                collectSolid(idText(piece.id), piece.boundary, rings);
            }
        }
    }
    std::set<organic::Id> visibleBeds;
    for (const auto& [key, site] : islands.architectureSites()) {
        for (const auto& building : site.plan->buildings) {
            for (const auto& piece : building.shell) {
                if (piece.boundary == "footing") {
                    visibleBeds.insert(piece.peer);
                }
            }
        }
    }
    for (const auto& bed : doc.beds) {
        if (visibleBeds.contains(bed.id)) {
            add(bed.id, "foundation", {{bed.left, bed.top}, {bed.right, bed.top}}, bed.depth);
        }
    }
    for (const auto& solid : doc.surveyedSolids()) {
        const auto b = solid.bounds;
        add(solid.id, solid.kind, {{b.left, b.top}, {b.right, b.top}}, b.bottom - b.top);
    }
    std::sort(strips.begin(), strips.end(), [](const auto& a, const auto& b) { return a.key < b.key; });
    return strips;
}
std::vector<double> stations(const std::vector<Strip>& strips) {
    std::vector<double> xs;
    std::vector<Edge> edges;
    for (size_t i = 0; i < strips.size(); ++i) {
        const auto& s = strips[i];
        for (auto p : s.line) {
            xs.push_back(p.x);
        }
        for (size_t j = 1; j < s.line.size(); ++j) {
            for (const auto* line : {&s.line, &s.lower}) {
                auto a = (*line)[j - 1], b = (*line)[j];
                edges.push_back({i, a, b});
            }
        }
    }
    std::sort(edges.begin(), edges.end(), [](auto a, auto b) { return a.a.x < b.a.x; });
    // Intersections of sloping upper or lower faces change the vertical solid order.
    for (size_t i = 0; i < edges.size(); ++i) {
        const auto p = edges[i];
        for (size_t j = i + 1; j < edges.size() && edges[j].a.x < p.b.x; ++j) {
            const auto q = edges[j];
            if (q.strip == p.strip) {
                continue;
            }
            const double l = q.a.x, r = std::min(p.b.x, q.b.x);
            const double dl = ordinate(p.a, p.b, l) - q.a.y,
                         dr = ordinate(p.a, p.b, r) - ordinate(q.a, q.b, r);
            if (dl * dr < 0) {
                xs.push_back(l + (r - l) * dl / (dl - dr));
            }
        }
    }
    std::sort(xs.begin(), xs.end());
    xs.erase(std::unique(xs.begin(), xs.end(), [](double a, double b) { return b - a <= epsilon; }),
             xs.end());
    return xs;
}
Json ends(const std::vector<Strip>& strips, WorldPoint top, WorldPoint bottom) {
    Json result = Json::array();
    for (const auto& s : strips) {
        for (bool start : {true, false}) {
            auto p = start ? s.line.front() : s.line.back();
            if (std::abs(p.x - top.x) <= epsilon && p.y <= bottom.y + epsilon &&
                (start ? s.lower.front().y : s.lower.back().y) >= top.y - epsilon) {
                result.push_back({s.key, start ? "start" : "end"});
            }
        }
    }
    return result;
}
double cross(WorldPoint a, WorldPoint b) {
    return a.x * b.y - a.y * b.x;
}
void addFace(SpatialSurvey& result, const std::vector<Strip>& strips, const Strip& owner, const char* role,
             WorldPoint a, WorldPoint b, WorldPoint normal) {
    if (owner.part == "soil" || owner.part == "rock") {
        result.naturalFaces.push_back({owner.id, role, "gameplay", a, b, normal, 0});
        return;
    }
    const WorldPoint center{(a.x + b.x) / 2, (a.y + b.y) / 2};
    double reach = 6;
    // Intersect the outward ray with the closed strip boundary. Ignore the starting face.
    auto probe = [&](WorldPoint p, WorldPoint q) {
        const WorldPoint delta{q.x - p.x, q.y - p.y}, offset{p.x - center.x, p.y - center.y};
        const double det = cross(normal, delta);
        if (std::abs(det) <= epsilon) {
            return;
        }
        const double t = cross(offset, delta) / det, u = cross(offset, normal) / det;
        if (t > epsilon && u >= 0 && u <= 1) {
            reach = std::min(reach, t);
        }
    };
    for (const auto& s : strips) {
        if (s.line.back().x < center.x - 6 || s.line.front().x > center.x + 6) {
            continue;
        }
        for (size_t i = 1; i < s.line.size(); ++i) {
            auto p = s.line[i - 1], q = s.line[i];
            probe(p, q);
            probe(s.lower[i - 1], s.lower[i]);
        }
        probe(s.line.front(), s.lower.front());
        probe(s.line.back(), s.lower.back());
    }
    result.faces.push_back({owner.id, role, "gameplay", a, b, normal, reach});
}
void growthSites(SpatialSurvey& result, const MeasuredSpace& space, double depth) {
    const auto b = space.bounds;
    std::vector<double> cuts{b.left, b.right};
    std::vector<organic::Bounds> excluded;
    auto exclude = [&](const auto box) {
        if (box.left < b.right && box.right > b.left && box.top < b.bottom && box.bottom > b.top) {
            cuts.push_back(std::max(box.left, b.left));
            cuts.push_back(std::min(box.right, b.right));
            excluded.push_back(box);
        }
    };
    // Use the same fitted and inherited reservation volumes displayed by the inspector.
    for (const auto& zone : result.zones) {
        if (zone.layer == "gameplay" && zone.kind != "GrowthSpace" && zone.kind != "DecorationExclusion") {
            exclude(zone.bounds);
        }
    }
    std::sort(cuts.begin(), cuts.end());
    for (size_t i = 1; i < cuts.size(); ++i) {
        const double l = cuts[i - 1], r = cuts[i], width = r - l;
        if (width < .3 || depth < .1) {
            continue;
        }
        double top = b.top;
        for (const auto& cell : space.cells) {
            const double left = std::max(l, cell[0].x), right = std::min(r, cell[1].x);
            if (right > left) {
                top = std::max({top, ordinate(cell[0], cell[1], left), ordinate(cell[0], cell[1], right)});
            }
        }
        for (auto box : excluded) {
            if (box.left < r && box.right > l) {
                top = std::max(top, box.bottom);
            }
        }
        const double height = b.bottom - top;
        if (height < .3) {
            continue;
        }
        GrowthSite site{space.floor, {l, r, top, b.bottom}, {"grass"}, depth};
        if (width >= 1.5 && height >= 1.3 && depth >= .4) {
            site.compatible.push_back("shrub");
        }
        if (space.sky == "direct" && space.inferred != "VerticalShaft" && width >= 4 && height >= 5 &&
            depth >= 1.2) {
            site.compatible.push_back("tree");
        }
        result.growth.push_back(std::move(site));
    }
}
void measureExposure(SpatialSurvey& result, const LevelDocument& doc) {
    std::vector<const SurveyMark*> infill;
    for (const auto& m : doc.surveyMarks()) {
        if (m.kind != "GrowthSpace" && m.kind != "MountingSpace") {
            infill.push_back(&m);
        }
    }
    // First measure the physical air and surveyed screens. Author-provided infill can shelter
    // or screen a volume without becoming solid collision. A later pass samples built architecture.
    for (auto& s : result.spaces) {
        std::set<std::string> skies, shelters, views;
        for (const auto& cell : s.cells) {
            std::vector<double> cuts{cell[0].x, cell[1].x};
            for (const auto* m : infill) {
                for (double x : {m->bounds.left, m->bounds.right}) {
                    if (x > cell[0].x && x < cell[1].x) {
                        cuts.push_back(x);
                    }
                }
            }
            std::sort(cuts.begin(), cuts.end());
            for (size_t i = 1; i < cuts.size(); ++i) {
                if (cuts[i] <= cuts[i - 1]) {
                    continue;
                }
                const auto x = (cuts[i] + cuts[i - 1]) / 2;
                const auto top = ordinate(cell[0], cell[1], x), bottom = ordinate(cell[3], cell[2], x);
                std::vector<double> levels{top, bottom};
                for (const auto* m : infill) {
                    for (double y : {m->bounds.top, m->bounds.bottom}) {
                        if (y > top && y < bottom) {
                            levels.push_back(y);
                        }
                    }
                }
                std::sort(levels.begin(), levels.end());
                for (size_t k = 1; k < levels.size(); ++k) {
                    if (levels[k] <= levels[k - 1]) {
                        continue;
                    }
                    const auto y = (levels[k] + levels[k - 1]) / 2;
                    bool covered = !s.ceiling.empty(), left = s.leftOpening < epsilon,
                         right = s.rightOpening < epsilon, screen = false;
                    for (const auto* m : infill) {
                        const auto b = m->bounds;
                        if (b.right < s.bounds.left || b.left > s.bounds.right) {
                            continue;
                        }
                        const bool inX = x >= b.left && x <= b.right, inY = y >= b.top && y <= b.bottom;
                        covered |= m->shelters && (m->kind == "roof" || m->kind == "ceiling") && inX &&
                                   y >= b.bottom;
                        screen |= m->blocksView && inX && inY;
                        if (m->shelters && inY &&
                            (m->kind == "side-wall" || m->kind == "partition" || m->kind == "door" ||
                             m->kind == "window")) {
                            left |= b.right <= x;
                            right |= b.left >= x;
                        }
                    }
                    skies.insert(covered ? "blocked" : "direct");
                    views.insert(screen ? "screened" : "unverified");
                    shelters.insert(!covered        ? "exposed"
                                    : left && right ? "enclosed"
                                    : left || right ? "semi-enclosed"
                                                    : "covered");
                }
            }
        }
        auto combined = [](const auto& values) {
            return values.empty() ? "unknown" : values.size() > 1 ? "mixed" : *values.begin();
        };
        s.sky = combined(skies);
        s.visual = combined(views);
        s.shelter = combined(shelters);
        const bool sealed = s.inferred == "EnclosedArea";
        s.wind = sealed || (!infill.empty() && s.shelter == "enclosed") ? "sheltered"
                 : s.ceiling.empty()                                    ? "exposed"
                                                                        : "side-dependent";
        s.daylight = !infill.empty() && s.sky != "direct"                  ? "unknown"
                     : sealed                                              ? "low"
                     : !s.ceiling.empty() || s.inferred == "VerticalShaft" ? "indirect"
                                                                           : "high";
        s.rain = s.sky == "blocked" ? "sheltered" : s.sky == "mixed" ? "partial" : "direct";
    }
}
} // namespace
SpatialSurvey SpatialSurvey::measure(const LevelDocument& document, const ConstructionIslands& islands) {
    SpatialSurvey result;
    const auto strips = collect(document, islands);
    const auto xs = stations(strips);
    for (const auto& strip : strips) {
        result.bodies.push_back({idFromText(strip.id), strip.part, strip.line, strip.depth, false,
                                 strip.depth == 0. ? strip.lower : organic::Ring{}});
    }
    for (const auto& [id, island] : islands.assemblies()) {
        for (size_t i = 0; i < island.world->gameplay.size(); ++i) {
            const auto& path = island.world->gameplay[i];
            const auto setting = document.settings.find(path.id);
            if (!island.world->decisions[i].rejection.empty() &&
                (setting == document.settings.end() || !setting->second.rear)) {
                result.bodies.push_back({path.id, "tread", path.points, .55, true});
            }
        }
    }
    double sky = document.foundationY, base = sky;
    for (const auto& s : strips) {
        for (auto p : s.line) {
            sky = std::min(sky, p.y);
        }
        for (auto p : s.lower) {
            base = std::max(base, p.y);
        }
    }
    sky -= 6;
    std::vector<Passage> previous;
    std::vector<std::pair<const Strip*, const Strip*>> boundaries;
    // Sweep free intervals between the union of occupied strips. Continue a volume through a cut
    // only when the opening and both of its owners survive. Record other overlaps as portals.
    for (size_t i = 1; i < xs.size(); ++i) {
        const double l = xs[i - 1], r = xs[i], x = (l + r) / 2;
        std::vector<std::pair<double, const Strip*>> stacked;
        for (const auto& s : strips) {
            if (auto y = sampleSurface(s.line, x)) {
                stacked.emplace_back(*y, &s);
            }
        }
        std::stable_sort(stacked.begin(), stacked.end(), [](auto a, auto b) { return a.first < b.first; });
        std::vector<Passage> current;
        const Strip* roof = nullptr;
        double low = sky;
        auto interval = [&](const Strip* floor) {
            auto corners = [&](double at) {
                return std::pair{roof ? legacyTerrain::profileHeight(roof->lower, at) : sky,
                                 floor ? legacyTerrain::profileHeight(floor->line, at) : base};
            };
            const auto [tl, bl] = corners(l);
            const auto [tr, br] = corners(r);
            size_t group = result.spaces.size();
            for (auto p : previous) {
                if (std::min(p.high, bl) - std::max(p.low, tl) > epsilon &&
                    boundaries[p.index] == std::pair{floor, roof}) {
                    group = p.index;
                    break;
                }
            }
            if (group == result.spaces.size()) {
                result.spaces.emplace_back();
                boundaries.emplace_back(floor, roof);
                auto& s = result.spaces.back();
                s.floor = floor ? floor->id : "";
                s.ceiling = roof ? roof->id : "";
                s.substrate = floor ? floor->part : "";
                s.headroom = std::numeric_limits<double>::infinity();
                s.bounds = {l, r, tl, bl};
                s.leftSill = bl - tl;
            }
            auto& s = result.spaces[group];
            s.cells.push_back(Cell{{{l, tl}, {r, tr}, {r, br}, {l, bl}}});
            s.bounds.right = r;
            s.bounds.top = std::min({s.bounds.top, tl, tr});
            s.bounds.bottom = std::max({s.bounds.bottom, bl, br});
            s.headroom = std::min({s.headroom, bl - tl, br - tr});
            s.rightSill = br - tr;
            current.push_back({group, tr, br});
            for (auto p : previous) {
                const double a = std::max(p.low, tl), b = std::min(p.high, bl);
                if (p.index == group || b - a <= epsilon) {
                    continue;
                }
                auto& other = result.spaces[p.index];
                s.neighbors.push_back(p.index);
                other.neighbors.push_back(group);
                s.leftOpening += b - a;
                other.rightOpening += b - a;
                s.leftSill = std::min(s.leftSill, bl - b);
                other.rightSill = std::min(other.rightSill, p.high - b);
            }
        };
        for (const auto& [y, s] : stacked) {
            if (y > low + epsilon) {
                interval(s);
            }
            const auto underside = *sampleSurface(s->lower, x);
            if (underside > low) {
                low = underside;
                roof = s;
            }
        }
        if (base - low > epsilon) {
            interval(nullptr);
        }
        previous = std::move(current);
    }
    std::map<std::string, size_t> counts;
    for (auto& s : result.spaces) {
        const auto& a = s.cells.front();
        const auto& b = s.cells.back();
        s.key = Json::array({"space", s.floor.empty() ? Json(nullptr) : Json(s.floor),
                             s.ceiling.empty() ? Json(nullptr) : Json(s.ceiling), ends(strips, a[0], a[3]),
                             ends(strips, b[1], b[2])})
                    .dump();
        ++counts[s.key];
        if (a[0].x == xs.front()) {
            s.leftOpening = a[3].y - a[0].y;
            s.leftSill = 0;
        }
        if (b[1].x == xs.back()) {
            s.rightOpening = b[2].y - b[1].y;
            s.rightSill = 0;
        }
        // The survey domain opens to the exterior, including a slope tapering to zero
        // height at the domain edge. The opening length alone cannot identify that side.
        const bool closedLeft = a[0].x != xs.front() && s.leftOpening < epsilon,
                   closedRight = b[1].x != xs.back() && s.rightOpening < epsilon;
        const bool roof = !s.ceiling.empty(), floor = !s.floor.empty();
        const double width = s.bounds.right - s.bounds.left;
        const double sill = std::min(s.leftSill, s.rightSill);
        s.inferred = roof && floor && closedLeft && closedRight ? "EnclosedArea"
                     : sill > width * 1.5 && sill > 2           ? "VerticalShaft"
                     : roof && (closedLeft || closedRight || std::max(s.leftSill, s.rightSill) >= 1)
                         ? "SemiEnclosedArea"
                     : roof && !floor                                   ? "Understructure"
                     : roof && width > s.headroom * 3 && s.headroom < 4 ? "Corridor"
                     : roof                                             ? "CoveredArea"
                     : floor                                            ? "OpenArea"
                                                                        : "UndefinedArea";
        std::sort(s.neighbors.begin(), s.neighbors.end());
        s.neighbors.erase(std::unique(s.neighbors.begin(), s.neighbors.end()), s.neighbors.end());
    }
    for (size_t index = 0; index < result.spaces.size(); ++index) {
        auto& s = result.spaces[index];
        s.ambiguous = counts[s.key] > 1;
        bool left = false, right = false;
        for (auto n : s.neighbors) {
            const auto& other = result.spaces[n];
            if (other.floor == s.floor && !other.ceiling.empty()) {
                left |= other.bounds.right == s.bounds.left;
                right |= other.bounds.left == s.bounds.right;
            }
        }
        if (left && right && s.inferred == "OpenArea") {
            s.inferred = "TransitionArea";
        }
        auto it = document.spatialOverrides.find(s.key);
        s.classification = !s.ambiguous && it != document.spatialOverrides.end() ? it->second : s.inferred;
        for (bool floor : {true, false}) {
            const auto* owner = floor ? boundaries[index].first : boundaries[index].second;
            if (!owner) {
                continue;
            }
            organic::Ring line{s.cells.front()[floor ? 3 : 0]};
            for (const auto& cell : s.cells) {
                line.push_back(cell[floor ? 2 : 1]);
            }
            line = mergeCollinear(line);
            for (size_t j = 1; j < line.size(); ++j) {
                auto a = line[j - 1], b = line[j];
                const double length = std::hypot(b.x - a.x, b.y - a.y), sign = floor ? 1. : -1.;
                addFace(result, strips, *owner, floor ? "floor" : "ceiling", a, b,
                        {sign * (b.y - a.y) / length, sign * (a.x - b.x) / length});
            }
        }
    }
    // Clip terminal faces against adjacent free intervals. Buried ends cannot accept attachments.
    for (const auto& strip : strips) {
        for (bool start : {true, false}) {
            const auto p = start ? strip.line.front() : strip.line.back();
            const double dir = start ? -1. : 1.;
            auto face = [&](double a, double b) {
                if (b - a > epsilon) {
                    addFace(result, strips, strip, "wall", {p.x, a}, {p.x, b}, {dir, 0});
                }
            };
            if (p.x == (start ? xs.front() : xs.back())) {
                face(p.y, (start ? strip.lower.front().y : strip.lower.back().y));
                continue;
            }
            for (const auto& space : result.spaces) {
                for (const auto& cell : space.cells) {
                    if (std::abs(cell[start ? 1 : 0].x - p.x) < epsilon) {
                        face(std::max(p.y, cell[start ? 1 : 0].y),
                             std::min((start ? strip.lower.front().y : strip.lower.back().y),
                                      cell[start ? 2 : 3].y));
                    }
                }
            }
        }
    }
    measureExposure(result, document);
    // Frame supports and rear beams offer attachment surfaces without becoming solid gameplay bodies.
    for (const auto& [key, island] : islands.assemblies()) {
        for (size_t i = 0; i < island.world->gameplay.size(); ++i) {
            const auto& decision = island.world->decisions[i];
            const auto& route = island.world->gameplay[i];
            if (!decision.rejection.empty()) {
                continue;
            }
            const auto setting = document.settings.find(route.id);
            const bool rear = setting != document.settings.end() && setting->second.rear;
            if (rear) {
                for (size_t j = 1; j < route.points.size(); ++j) {
                    const auto a = route.points[j - 1], b = route.points[j];
                    const double length = std::hypot(b.x - a.x, b.y - a.y);
                    result.faces.push_back({idText(route.id),
                                            "beam",
                                            "background",
                                            a,
                                            b,
                                            {(b.y - a.y) / length, (a.x - b.x) / length},
                                            0});
                }
            }
            for (const auto& id : decision.anchors) {
                auto root = std::find_if(island.input.anchors.begin(), island.input.anchors.end(),
                                         [&](const auto& mount) { return mount.id == id; });
                if (root == island.input.anchors.end()) {
                    continue;
                }
                const auto foot = root->position;
                if (auto y = sampleSurface(route.points, foot.x); y && *y < foot.y) {
                    result.faces.push_back({idText(route.id),
                                            "column",
                                            rear ? "background" : "frame",
                                            {foot.x, *y},
                                            foot,
                                            {1, 0},
                                            0});
                }
            }
        }
    }
    for (const auto& r : document.authored.reservations) {
        const auto layer = document.reservationLayers.find(r.id);
        result.zones.push_back({r.id, r.bounds, std::string(document.reservationUse(r.id)),
                                layer == document.reservationLayers.end() ? "gameplay" : layer->second});
    }
    for (const auto& mark : document.surveyMarks()) {
        if (mark.kind == "GrowthSpace" || mark.kind == "MountingSpace") {
            result.zones.push_back(mark);
        }
    }
    for (const auto& r : document.regions) {
        auto bounds = r.bounds;
        auto purpose = r.purpose;
        auto layer = r.layer.empty() ? "gameplay" : r.layer;
        for (const auto& [id, site] : islands.architectureSites()) {
            for (const auto& space : site.plan->spaces) {
                if (space.owner == r.id) {
                    bounds = space.fittedBounds;
                    purpose = space.profile;
                    layer = space.layer;
                }
            }
        }
        result.design.push_back({r.id, bounds, purpose, layer});
        for (const auto& rule : r.constraints) {
            static const std::map<std::string, std::string> uses{{"route", "GameplayClearance"},
                                                                 {"keep-open", "OpenSpace"},
                                                                 {"keep-empty", "EmptySpace"},
                                                                 {"mechanism", "MechanismReservedSpace"},
                                                                 {"no-vegetation", "VegetationExclusion"},
                                                                 {"no-decoration", "DecorationExclusion"}};
            const auto found = uses.find(rule);
            if (found != uses.end()) {
                result.zones.push_back({r.id, bounds, found->second, layer});
            }
        }
    }
    for (size_t i = 0; i < result.spaces.size(); ++i) {
        const auto& s = result.spaces[i];
        if (s.substrate == "soil") {
            growthSites(result, s, boundaries[i].first->depth);
        }
    }
    auto overlaps = [](const auto& a, const auto& b) {
        return a.left < b.right && a.right > b.left && a.top < b.bottom && a.bottom > b.top;
    };
    const auto count = result.growth.size();
    for (size_t i = 0; i < count; ++i) {
        const auto site = result.growth[i];
        const auto b = site.bounds;
        for (const auto& face : result.faces) {
            if (face.use != "wall" || face.layer != "gameplay") {
                continue;
            }
            const auto edge = face.normal.x < 0 ? b.left : b.right;
            if (std::abs(face.a.x - edge) > .05 || face.a.y < b.bottom - .05 || face.b.y - b.bottom < 1) {
                continue;
            }
            const auto soil = std::find_if(strips.begin(), strips.end(),
                                           [&](const auto& strip) { return strip.id == site.owner; });
            if (soil == strips.end() || face.a.y - b.bottom > soil->depth + .05) {
                continue;
            }
            const double inner = edge + face.normal.x * .025, outer = edge + face.normal.x * .65;
            const organic::Bounds hanging{std::min(inner, outer), std::max(inner, outer), b.bottom, face.b.y};
            const bool reserved =
                std::any_of(result.zones.begin(), result.zones.end(), [&](const auto& zone) {
                    return zone.layer == "gameplay" && zone.kind != "GrowthSpace" &&
                           zone.kind != "DecorationExclusion" && overlaps(hanging, zone.bounds);
                });
            bool occupied = false;
            for (const auto& strip : strips) {
                for (size_t j = 1; j < strip.line.size(); ++j) {
                    auto a = strip.line[j - 1], z = strip.line[j];
                    occupied |=
                        overlaps(hanging, organic::Bounds{a.x, z.x, std::min(a.y, z.y),
                                                          std::max(strip.lower[j - 1].y, strip.lower[j].y)});
                }
            }
            if (!reserved && !occupied) {
                result.growth.push_back(
                    {site.owner, hanging, {"hangingVine"}, site.rootDepth, {face.owner}, {}});
            }
        }
    }
    for (const auto& [key, type] : document.spatialOverrides) {
        if (counts[key] != 1) {
            result.unresolved.push_back(key);
        }
    }
    addSpatialEvidence(result, document, islands);
    // Check both sides of a walk terminal against the actual occupied intervals. Shared
    // floors and continuous authored treads therefore do not create false ledge candidates.
    for (const auto& [key, site] : islands.architectureSites()) {
        for (const auto& building : site.plan->buildings) {
            for (const auto& piece : building.shell) {
                if (!piece.properties.traversable || piece.walk.empty()) {
                    continue;
                }
                for (int side : {-1, 1}) {
                    const auto p = side < 0 ? piece.walk.front() : piece.walk.back();
                    const double x = p.x + side * .025;
                    bool clear = true;
                    double headroom = 6.;
                    for (const auto& strip : strips) {
                        if (strip.id == idText(piece.id)) {
                            continue;
                        }
                        auto top = sampleSurface(strip.line, x), bottom = sampleSurface(strip.lower, x);
                        if (!top || !bottom) {
                            continue;
                        }
                        if (*top <= p.y + .025 && *bottom >= p.y - .025) {
                            clear = false;
                            break;
                        }
                        if (*bottom < p.y) {
                            headroom = std::min(headroom, p.y - *bottom);
                        }
                    }
                    if (clear) {
                        result.roomLedges.push_back({piece.id, p, side, headroom});
                    }
                }
            }
        }
    }
    return result;
}
std::optional<std::array<WorldPoint, 4>> MeasuredSpace::treadClearance(std::array<WorldPoint, 4> cell) const {
    if (floor.empty() || substrate == "soil" || substrate == "rock") {
        return std::nullopt;
    }
    cell[0].y = std::max(cell[0].y, cell[3].y - 1);
    cell[1].y = std::max(cell[1].y, cell[2].y - 1);
    return cell;
}
std::string SpatialSurvey::report() const {
    Json report = {{"units", "m"},
                   {"yAxis", "down"},
                   {"regions", Json::array()},
                   {"mountingSurfaces", Json::array()},
                   {"growthSites", Json::array()},
                   {"unresolvedOverrides", unresolved}};
    auto point = [](WorldPoint p) { return Json::array({p.x, p.y}); };
    for (const auto& s : spaces) {
        Json cells = Json::array(), neighbors = Json::array();
        for (const auto& cell : s.cells) {
            cells.push_back({point(cell[0]), point(cell[1]), point(cell[2]), point(cell[3])});
        }
        for (auto i : s.neighbors) {
            neighbors.push_back(spaces[i].key);
        }
        report["regions"].push_back({{"id", s.key},
                                     {"inferredType", s.inferred},
                                     {"spatialType", s.classification},
                                     {"canOverride", !s.ambiguous},
                                     {"floor", s.floor},
                                     {"ceiling", s.ceiling},
                                     {"minHeadroomM", s.headroom},
                                     {"leftOpeningM", s.leftOpening},
                                     {"rightOpeningM", s.rightOpening},
                                     {"skyExposure", s.sky},
                                     {"rainExposure", s.rain},
                                     {"windExposure", s.wind},
                                     {"naturalLightPotential", s.daylight},
                                     {"visual", s.visual},
                                     {"shelter", s.shelter},
                                     {"substrate", s.substrate},
                                     {"leftSillM", s.leftSill},
                                     {"rightSillM", s.rightSill},
                                     {"cells", cells},
                                     {"neighbors", neighbors}});
    }
    for (const auto& f : faces) {
        report["mountingSurfaces"].push_back(
            {{"owner", f.owner},
             {"use", f.use},
             {"segment", {point(f.a), point(f.b)}},
             {"normal", point(f.normal)},
             {"layer", f.layer},
             {"clearanceM", f.layer == "gameplay" ? Json(f.clearance) : Json(nullptr)}});
    }
    report["surfaceSemantics"] = Json::array();
    auto semantics = [&](const auto& items, bool natural) {
        for (const auto& f : items) {
            auto body = std::find_if(bodies.begin(), bodies.end(),
                                     [&](const auto& b) { return idText(b.id) == f.owner; });
            const bool soil = natural && body != bodies.end() && body->kind == "soil";
            const bool walkable = f.layer == "gameplay" && f.use == "floor";
            report["surfaceSemantics"].push_back({{"owner", f.owner},
                                                  {"layer", f.layer},
                                                  {"role", f.use},
                                                  {"points", {point(f.a), point(f.b)}},
                                                  {"normal", point(f.normal)},
                                                  {"collision", f.layer == "gameplay"},
                                                  {"walkable", walkable},
                                                  {"substrate", soil      ? "soil"
                                                                : natural ? "rock"
                                                                          : "structural"},
                                                  {"rootable", soil && walkable},
                                                  {"attachment", !natural}});
        }
    };
    semantics(faces, false);
    semantics(naturalFaces, true);
    for (const auto& site : growth) {
        const auto b = site.bounds;
        report["growthSites"].push_back({{"owner", site.owner},
                                         {"bounds", {b.left, b.right, b.top, b.bottom}},
                                         {"compatible", site.compatible},
                                         {"rootDepthM", site.rootDepth},
                                         {"heightM", b.bottom - b.top},
                                         {"widthM", b.right - b.left},
                                         {"attachments", site.attachments},
                                         {"nearbyObstacles", site.obstacles}});
    }
    auto marks = [&](const char* label, const auto& values) {
        report[label] = Json::array();
        for (const auto& mark : values) {
            const auto b = mark.bounds;
            report[label].push_back({{"owner", idText(mark.id)},
                                     {"kind", mark.kind},
                                     {"layer", mark.layer},
                                     {"bounds", {b.left, b.right, b.top, b.bottom}}});
        }
    };
    report["conflicts"] = Json::array();
    for (const auto& c : conflicts) {
        const auto b = c.bounds;
        report["conflicts"].push_back({{"object", idText(c.object)},
                                       {"reservation", idText(c.reservation)},
                                       {"code", c.effect},
                                       {"bounds", {b.left, b.right, b.top, b.bottom}},
                                       {"planned", c.planned}});
    }
    if (!roomLedges.empty()) {
        for (const auto& ledge : roomLedges) {
            report["roomLedgeCandidates"].push_back({{"owner", idText(ledge.owner)},
                                                     {"position", point(ledge.position)},
                                                     {"side", ledge.side},
                                                     {"overheadClearanceM", ledge.clearanceM}});
        }
    }
    report["transitionSuggestions"] = Json::array();
    for (const auto& transition : transitions) {
        Json openings = Json::array();
        for (const auto& segment : transition.openings) {
            openings.push_back({point(segment[0]), point(segment[1])});
        }
        report["transitionSuggestions"].push_back({{"from", idText(transition.from)},
                                                   {"to", idText(transition.to)},
                                                   {"interface", transition.interfaceKind},
                                                   {"openings", openings}});
    }
    report["architecturalSpaces"] = Json::array();
    for (const auto& group : groups) {
        report["architecturalSpaces"].push_back({{"kind", group.kind}, {"members", group.members}});
    }
    report["occupiedSpaces"] = Json::array();
    for (const auto& body : bodies) {
        if (!body.planned) {
            Json polygon = Json::array();
            for (auto p : body.profile) {
                polygon.push_back(point(p));
            }
            for (size_t i = body.profile.size(); i > 0; --i) {
                polygon.push_back(point(body.lowerAt(i - 1)));
            }
            report["occupiedSpaces"].push_back(
                {{"owner", idText(body.id)}, {"kind", body.kind}, {"polygon", polygon}});
        }
    }
    report["unsupported"] = Json::array();
    for (const auto& [id, reason] : unsupported) {
        report["unsupported"].push_back({{"id", idText(id)}, {"code", reason}});
    }
    marks("reservedSpaces", zones);
    for (const auto& space : spaces) {
        for (const auto& cell : space.cells) {
            if (auto c = space.treadClearance(cell)) {
                report["reservedSpaces"].push_back(
                    {{"owner", space.floor},
                     {"kind", "GameplayClearance"},
                     {"layer", "gameplay"},
                     {"polygon", {point((*c)[0]), point((*c)[1]), point((*c)[2]), point((*c)[3])}}});
            }
        }
    }
    marks("designRegions", design);
    return report.dump(2) + "\n";
}
} // namespace riot
