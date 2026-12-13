#include "spatialEvidence.hpp"
#include "riot/core/localSeed.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
namespace riot {
namespace {
using organic::Bounds;
using organic::Ring;
constexpr double epsilon = 1e-8;
Bounds extent(const auto& points) {
    Bounds b{points.front().x, points.front().x, points.front().y, points.front().y};
    for (auto p : points) {
        b.left = std::min(b.left, p.x);
        b.right = std::max(b.right, p.x);
        b.top = std::min(b.top, p.y);
        b.bottom = std::max(b.bottom, p.y);
    }
    return b;
}
Bounds intersection(Bounds a, Bounds b) {
    return {std::max(a.left, b.left), std::min(a.right, b.right), std::max(a.top, b.top),
            std::min(a.bottom, b.bottom)};
}
bool overlaps(Bounds a, Bounds b) {
    const auto c = intersection(a, b);
    return c.right > c.left && c.bottom > c.top;
}
Ring clip(Ring ring, Bounds b) {
    // Clip in world coordinates against four closed half-planes. A sloping tread's bounding
    // rectangle can overlap a corridor while the actual tread passes entirely above it.
    for (int side = 0; side < 4 && !ring.empty(); ++side) {
        auto distance = [&](auto p) {
            switch (side) {
            case 0:
                return p.x - b.left;
            case 1:
                return b.right - p.x;
            case 2:
                return p.y - b.top;
            default:
                return b.bottom - p.y;
            }
        };
        Ring next;
        auto p = ring.back();
        double dp = distance(p);
        for (auto q : ring) {
            const auto dq = distance(q);
            if ((dp >= 0) != (dq >= 0)) {
                const auto t = dp / (dp - dq);
                next.push_back({std::lerp(p.x, q.x, t), std::lerp(p.y, q.y, t)});
            }
            if (dq >= 0) {
                next.push_back(q);
            }
            p = q;
            dp = dq;
        }
        ring = std::move(next);
    }
    if (ring.size() < 3) {
        return {};
    }
    double twiceArea = 0;
    auto a = ring.back();
    for (auto p : ring) {
        twiceArea += (a.x - ring[0].x) * (p.y - ring[0].y) - (a.y - ring[0].y) * (p.x - ring[0].x);
        a = p;
    }
    if (std::abs(twiceArea) <= 2 * epsilon) {
        ring.clear();
    }
    return ring;
}
bool touch(const Ring& a, const Ring& b) {
    // The clipped pieces are convex. A shared edge is a connection between solids.
    for (const auto* shape : {&a, &b}) {
        auto p = shape->back();
        for (auto q : *shape) {
            auto projection = [&](const auto& vertices) {
                double low = 0, high = 0;
                bool first = true;
                for (auto v : vertices) {
                    double value = (v.x - p.x) * (p.y - q.y) + (v.y - p.y) * (q.x - p.x);
                    if (first) {
                        low = high = value;
                        first = false;
                    } else {
                        low = std::min(low, value);
                        high = std::max(high, value);
                    }
                }
                return std::pair{low, high};
            };
            const auto left = projection(a), right = projection(b);
            if (left.second < right.first - epsilon || right.second < left.first - epsilon) {
                return false;
            }
            p = q;
        }
    }
    return true;
}
struct Piece {
    size_t conflict;
    bool planned;
    Ring polygon;
};
void classifyBarrier(std::vector<SpatialConflict>& records, const std::vector<Piece>& pieces, Bounds zone) {
    const bool vertical = zone.bottom - zone.top >= zone.right - zone.left;
    std::vector<bool> visited(pieces.size());
    for (size_t i = 0; i < pieces.size(); ++i) {
        if (visited[i]) {
            continue;
        }
        std::vector<size_t> pending{i}, members;
        visited[i] = true;
        bool near = false, far = false;
        while (!pending.empty()) {
            auto n = pending.back();
            pending.pop_back();
            members.push_back(n);
            const auto& part = pieces[n];
            const auto b = extent(part.polygon);
            near |= vertical ? b.left <= zone.left + epsilon : b.top <= zone.top + epsilon;
            far |= vertical ? b.right >= zone.right - epsilon : b.bottom >= zone.bottom - epsilon;
            for (size_t j = 0; j < pieces.size(); ++j) {
                // Planned obstacles are evaluated alone by owner. They cannot complete a real blockade.
                if (!visited[j] && part.planned == pieces[j].planned &&
                    (!part.planned || part.conflict == pieces[j].conflict) &&
                    touch(part.polygon, pieces[j].polygon)) {
                    visited[j] = true;
                    pending.push_back(j);
                }
            }
        }
        if (near && far) {
            for (auto n : members) {
                records[pieces[n].conflict].effect = "passage";
            }
        }
    }
}
void volumes(SpatialSurvey& survey) {
    double left = std::numeric_limits<double>::infinity(), right = -left;
    for (const auto& space : survey.spaces) {
        left = std::min(left, space.bounds.left);
        right = std::max(right, space.bounds.right);
    }
    // Air can connect around an internal floor. Walk portal adjacency, retaining bounded components.
    std::vector<bool> visited(survey.spaces.size());
    for (size_t i = 0; i < visited.size(); ++i) {
        if (visited[i]) {
            continue;
        }
        bool enclosed = true;
        std::vector<size_t> pending{i};
        visited[i] = true;
        SurveyGroup group{"EnclosedVolume", {}};
        while (!pending.empty()) {
            const auto n = pending.back();
            pending.pop_back();
            const auto& space = survey.spaces[n];
            group.members.push_back(space.key);
            enclosed &= !space.floor.empty() && !space.ceiling.empty();
            if (((space.bounds.left == left && space.leftOpening > epsilon) ||
                 (space.bounds.right == right && space.rightOpening > epsilon))) {
                enclosed = false;
            }
            for (auto neighbor : space.neighbors) {
                if (!visited[neighbor]) {
                    visited[neighbor] = true;
                    pending.push_back(neighbor);
                }
            }
        }
        if (enclosed) {
            survey.groups.push_back(std::move(group));
        }
    }
}
void openSection(const std::vector<SurveyBody>& bodies, bool vertical, double at, double low, double high,
                 SurveyTransition& transition) {
    std::vector<std::pair<double, double>> blocked;
    for (const auto& body : bodies) {
        if (body.planned) {
            continue;
        }
        for (size_t i = 1; i < body.profile.size(); ++i) {
            const auto a = body.profile[i - 1], b = body.profile[i];
            if (vertical) {
                if (at < a.x || at > b.x) {
                    continue;
                }
                const auto y = std::lerp(a.y, b.y, (at - a.x) / (b.x - a.x));
                const auto lowerA = body.lowerAt(i - 1), lowerB = body.lowerAt(i);
                blocked.emplace_back(y, std::lerp(lowerA.y, lowerB.y, (at - a.x) / (b.x - a.x)));
            } else {
                double l = a.x, r = b.x;
                // Clip against each linear half-plane independently. An arch roof
                // and its lower face can slope in opposite directions.
                auto clipHeight = [&](double left, double right) {
                    if (left < 0 && right < 0) {
                        r = l - 1.;
                        return;
                    }
                    if ((left < 0) != (right < 0)) {
                        const double x = std::lerp(a.x, b.x, left / (left - right));
                        if (left < 0) {
                            l = std::max(l, x);
                        } else {
                            r = std::min(r, x);
                        }
                    }
                };
                clipHeight(at - a.y, at - b.y);
                clipHeight(body.lowerAt(i - 1).y - at, body.lowerAt(i).y - at);
                if (l <= r) {
                    blocked.emplace_back(l, r);
                }
            }
        }
    }
    std::sort(blocked.begin(), blocked.end());
    auto add = [&](double a, double b) {
        if (b - a > epsilon) {
            transition.openings.push_back({vertical ? WorldPoint{at, a} : WorldPoint{a, at},
                                           vertical ? WorldPoint{at, b} : WorldPoint{b, at}});
        }
    };
    double cursor = low;
    for (auto [a, b] : blocked) {
        add(cursor, std::min(high, a));
        cursor = std::max(cursor, b);
        if (cursor >= high) {
            break;
        }
    }
    add(cursor, high);
}
void transitions(SpatialSurvey& survey, const LevelDocument& doc, const ConstructionIslands& islands) {
    std::map<organic::Id, organic::Id> parents;
    for (const auto& [id, site] : islands.architectureSites()) {
        for (const auto& s : site.plan->spaces) {
            parents[s.owner] = s.parent;
        }
    }
    for (size_t i = 0; i < survey.design.size(); ++i) {
        for (size_t j = i + 1; j < survey.design.size(); ++j) {
            const auto& a = survey.design[i];
            const auto& b = survey.design[j];
            if (a.layer != b.layer || doc.regions[i].reservationOnly || doc.regions[j].reservationOnly) {
                continue;
            }
            const auto overlap = intersection(a.bounds, b.bounds);
            if (overlap.right < overlap.left || overlap.bottom < overlap.top) {
                continue;
            }
            const auto* nested = parents[a.id] == b.id ? &a : parents[b.id] == a.id ? &b : nullptr;
            SurveyTransition evidence{a.id, b.id, nested ? "nested" : "adjacent", {}};
            if (nested) {
                const auto box = nested->bounds;
                for (double x : {box.left, box.right}) {
                    openSection(survey.bodies, true, x, box.top, box.bottom, evidence);
                }
                for (double y : {box.top, box.bottom}) {
                    openSection(survey.bodies, false, y, box.left, box.right, evidence);
                }
            } else {
                const bool vertical = overlap.right - overlap.left <= overlap.bottom - overlap.top;
                if (vertical) {
                    openSection(survey.bodies, true, (overlap.left + overlap.right) / 2, overlap.top,
                                overlap.bottom, evidence);
                } else {
                    openSection(survey.bodies, false, (overlap.top + overlap.bottom) / 2, overlap.left,
                                overlap.right, evidence);
                }
            }
            if (!evidence.openings.empty()) {
                survey.transitions.push_back(std::move(evidence));
            }
        }
    }
}
void observeArchitecture(SpatialSurvey& survey, const ConstructionIslands& islands,
                         const std::vector<SurveyMark>& roofs) {
    for (auto& space : survey.spaces) {
        const auto bounds = space.bounds;
        std::vector<const architecture::Panel*> panels;
        std::vector<const architecture::RoomPiece*> rearWalls;
        for (const auto& [key, site] : islands.architectureSites()) {
            for (const auto& h : site.plan->buildings) {
                for (const auto& piece : h.shell) {
                    if (piece.role == architecture::RoomRole::Back &&
                        overlaps(extent(piece.outline), bounds)) {
                        rearWalls.push_back(&piece);
                    }
                }
                for (const auto& p : h.panels) {
                    if (!p.outline.empty() && overlaps(extent(p.outline), bounds)) {
                        panels.push_back(&p);
                    }
                }
            }
        }
        const bool nearby = std::any_of(roofs.begin(), roofs.end(), [&](const auto& e) {
            return e.bounds.left <= bounds.right && e.bounds.right >= bounds.left &&
                   e.bounds.top <= bounds.bottom;
        });
        if (!nearby && panels.empty() && rearWalls.empty()) {
            continue;
        }
        std::set<std::string> skies, shelters, views, lights, winds;
        for (const auto& cell : space.cells) {
            const double l = cell[0].x, r = cell[1].x;
            const WorldPoint p{(l + r) / 2, (cell[0].y + cell[1].y + cell[2].y + cell[3].y) / 4};
            bool covered = false;
            std::vector<std::pair<double, double>> intervals;
            for (const auto& roof : roofs) {
                const auto b = roof.bounds;
                if (b.bottom > p.y + .001 || b.right <= l || b.left >= r) {
                    continue;
                }
                intervals.emplace_back(std::max(l, b.left), std::min(r, b.right));
                covered |= b.left <= p.x && b.right >= p.x;
            }
            // Overlapping roof segments contribute once to rain/sky coverage of the actual air cell.
            std::sort(intervals.begin(), intervals.end());
            double coveredWidth = 0, end = l;
            for (auto [a, b] : intervals) {
                coveredWidth += std::max(0., b - std::max(end, a));
                end = std::max(end, b);
            }
            const auto fraction = coveredWidth / (r - l);
            skies.insert(!space.ceiling.empty() || space.sky == "blocked" || fraction > .999 ? "blocked"
                         : fraction > 0                                                      ? "mixed"
                                                                                             : space.sky);
            shelters.insert(covered ? "covered" : space.shelter);
            if (fraction > 0 && fraction < .999) {
                shelters.insert(space.shelter);
            }
            bool screen = false, opening = false;
            for (const auto* panel : panels) {
                if (insidePolygon(p, panel->outline)) {
                    const bool through = panel->role != "niche" && insidePolygon(p, panel->rim);
                    screen |= !through;
                    opening |= through;
                }
            }
            for (const auto* wall : rearWalls) {
                if (insidePolygon(p, wall->outline)) {
                    const bool through = std::ranges::any_of(
                        wall->holes, [&](const auto& hole) { return insidePolygon(p, hole); });
                    screen |= !through;
                    opening |= through;
                }
            }
            views.insert(screen ? "screened" : opening ? "through" : space.visual);
            lights.insert(covered ? "filtered" : space.daylight);
            winds.insert(covered ? "side-dependent" : space.wind);
        }
        auto combine = [](const auto& values) { return values.size() > 1 ? "mixed" : *values.begin(); };
        space.sky = combine(skies);
        space.shelter = combine(shelters);
        space.visual = combine(views);
        space.daylight = combine(lights);
        space.wind = combine(winds);
        space.rain = space.sky == "blocked" ? "sheltered" : space.sky == "mixed" ? "partial" : space.rain;
    }
}
} // namespace
void addSpatialEvidence(SpatialSurvey& survey, const LevelDocument& document,
                        const ConstructionIslands& islands) {
    volumes(survey);
    transitions(survey, document, islands);
    const auto bearings = confirmedBeds(document);
    for (const auto& solid : document.surveyedSolids()) {
        if (std::none_of(bearings.begin(), bearings.end(),
                         [&](const auto& bed) { return bed.id == solid.id; })) {
            survey.unsupported.emplace(solid.id, "survey-no-bearing");
        }
    }
    survey.unsupported.insert(islands.geology().rejections().begin(), islands.geology().rejections().end());
    for (const auto& [key, island] : islands.assemblies()) {
        for (const auto& route : island.world->decisions) {
            if (!route.rejection.empty()) {
                survey.unsupported.emplace(route.pathId, route.rejection);
            }
        }
    }
    std::vector<SurveyMark> elements = document.surveyMarks();
    std::vector<SurveyMark> coveringRoofs;
    for (const auto& [key, site] : islands.architectureSites()) {
        for (const auto& h : site.plan->buildings) {
            auto owner = std::find_if(site.plan->spaces.begin(), site.plan->spaces.end(),
                                      [&](const auto& s) { return s.owner == h.owner; });
            const std::string layer =
                owner == site.plan->spaces.end() || owner->layer == "gameplay" ? "frame" : "background";
            for (size_t j = 1; j < h.roof.size(); ++j) {
                const auto a = h.roof[j - 1], b = h.roof[j];
                const auto bounds = extent(std::array{a, b});
                const auto id = compositeId({h.id, u"roof", std::int64_t(j - 1)});
                elements.push_back({id, bounds, "roof", layer, false, true});
                if (layer != "background") {
                    coveringRoofs.push_back(elements.back());
                }
                const auto length = std::hypot(b.x - a.x, b.y - a.y);
                if (length > 0) {
                    survey.faces.push_back({idText(id),
                                            "roof",
                                            layer,
                                            {bounds.left, bounds.bottom},
                                            {bounds.right, bounds.bottom},
                                            {0, 1},
                                            0});
                }
            }
            for (const auto& divider : h.dividers) {
                // A crossbar bears on two verified columns. A hanging partition has one roof mount.
                if (divider.mounts.size() == 2) {
                    survey.faces.push_back(
                        {idText(divider.id), "beam", "background", divider.a, divider.b, {0, 1}, 0});
                }
            }
            for (const auto& p : h.panels) {
                if (p.outline.empty()) {
                    continue;
                }
                const auto b = extent(p.outline);
                elements.push_back(
                    {p.id, b, p.rim.empty() ? "plate" : "window", "background", p.rim.empty(), false});
                if (p.rim.empty()) {
                    survey.faces.push_back({idText(p.id),
                                            "wall",
                                            "background",
                                            {b.left, b.top},
                                            {b.left, b.bottom},
                                            {-1, 0},
                                            0});
                }
            }
        }
    }
    observeArchitecture(survey, islands, coveringRoofs);
    // Accepted architectural roofs limit vertical growth after physical soil qualification.
    // Rear facades can supply attachment evidence without shielding the gameplay plane from rain.
    for (auto& site : survey.growth) {
        auto& b = site.bounds;
        bool shadow = false;
        for (const auto& e : coveringRoofs) {
            if (!e.shelters || e.layer == "background" || (e.kind != "roof" && e.kind != "ceiling") ||
                e.bounds.right <= b.left || e.bounds.left >= b.right || e.bounds.bottom > b.bottom) {
                continue;
            }
            shadow = true;
            if (e.bounds.bottom > b.top) {
                b.top = e.bounds.bottom;
            }
        }
        const double height = b.bottom - b.top;
        std::erase_if(site.compatible, [&](const auto& type) {
            return height < .3 || (type == "tree" && (shadow || height < 5)) ||
                   (type == "shrub" && height < 1.3);
        });
        for (const auto& f : survey.faces) {
            const auto face = extent(std::array{f.a, f.b});
            if (f.layer != "gameplay" &&
                overlaps({b.left - .3, b.right + .3, b.top - .3, b.bottom + .3}, face)) {
                site.attachments.push_back(f.owner);
            }
        }
        for (const auto& body : survey.bodies) {
            if (body.planned || idText(body.id) == site.owner) {
                continue;
            }
            auto area = extent(body.profile);
            area.bottom = body.underside.empty() ? area.bottom + body.depth : extent(body.underside).bottom;
            if (overlaps({b.left - 1, b.right + 1, b.top - 1, b.bottom + 1}, area)) {
                site.obstacles.push_back(idText(body.id));
            }
        }
    }
    std::erase_if(survey.growth, [](const auto& site) { return site.compatible.empty(); });
    // A single authored reservation can conflict with several owners and several independent effects.
    for (const auto& zone : survey.zones) {
        const auto& k = zone.kind;
        const bool route = k == "GameplayClearance", empty = k == "EmptySpace", open = k == "OpenSpace",
                   mechanism = k == "MechanismReservedSpace";
        const bool physical =
            route || empty || open || mechanism || k == "MountingSpace" || k == "GrowthSpace";
        if (physical && zone.layer == "gameplay") {
            std::vector<Piece> pieces;
            for (const auto& body : survey.bodies) {
                if (body.id == zone.id) {
                    continue;
                }
                const auto first = pieces.size();
                for (size_t j = 1; j < body.profile.size(); ++j) {
                    const auto a = body.profile[j - 1], b = body.profile[j];
                    Ring strip{a, b, body.lowerAt(j), body.lowerAt(j - 1)};
                    if (!overlaps(zone.bounds, extent(strip))) {
                        continue;
                    }
                    auto p = clip(std::move(strip), zone.bounds);
                    if (!p.empty()) {
                        pieces.push_back({survey.conflicts.size(), body.planned, std::move(p)});
                    }
                }
                if (pieces.size() > first) {
                    Bounds bound = extent(pieces[first].polygon);
                    for (size_t j = first + 1; j < pieces.size(); ++j) {
                        const auto b = extent(pieces[j].polygon);
                        bound = {std::min(bound.left, b.left), std::max(bound.right, b.right),
                                 std::min(bound.top, b.top), std::max(bound.bottom, b.bottom)};
                    }
                    survey.conflicts.push_back({body.id, zone.id,
                                                mechanism ? "mechanism"
                                                : open    ? "passage"
                                                          : "physical",
                                                bound, body.planned});
                }
            }
            if (route) {
                classifyBarrier(survey.conflicts, pieces, zone.bounds);
            }
        }
        for (const auto& e : elements) {
            if (e.id == zone.id || e.kind == "MountingSpace" || e.kind == "GrowthSpace") {
                continue;
            }
            const bool contact = open && e.shelters &&
                                 std::abs(e.bounds.bottom - zone.bounds.top) <= epsilon &&
                                 e.bounds.left < zone.bounds.right && e.bounds.right > zone.bounds.left;
            if (!contact && !overlaps(e.bounds, zone.bounds)) {
                continue;
            }
            const auto bound = intersection(e.bounds, zone.bounds);
            if (!contact && e.layer == zone.layer && (route || empty || mechanism)) {
                survey.conflicts.push_back({e.id, zone.id, "architecture", bound});
            }
            if (!contact && route && e.blocksView &&
                (e.layer == zone.layer || (zone.layer == "gameplay" && e.layer == "foreground"))) {
                survey.conflicts.push_back({e.id, zone.id, "visibility", bound});
            }
            if (open && e.shelters && (e.kind == "roof" || e.kind == "ceiling") &&
                (zone.layer == e.layer || zone.layer == "gameplay")) {
                survey.conflicts.push_back({e.id, zone.id, "architecture", bound});
            }
        }
        if (route || empty || mechanism || k == "GrowthSpace" || k == "MountingSpace") {
            for (const auto& other : survey.zones) {
                if (other.kind != "MechanismReservedSpace" || other.layer != zone.layer ||
                    other.id == zone.id || (mechanism && other.id > zone.id) ||
                    !overlaps(other.bounds, zone.bounds)) {
                    continue;
                }
                survey.conflicts.push_back(
                    {other.id, zone.id, "mechanism", intersection(other.bounds, zone.bounds)});
            }
        }
    }
    // Link directly seated levels by actual receiver identities. Membership of a planning island alone
    // does not establish a vertical load path between its decks.
    std::map<organic::Id, std::set<organic::Id>> links;
    for (const auto& [key, island] : islands.assemblies()) {
        for (const auto& d : island.world->decisions) {
            if (!d.rejection.empty()) {
                continue;
            }
            auto setting = document.settings.find(d.pathId);
            if (setting != document.settings.end() && setting->second.rear) {
                continue;
            }
            for (const auto& root : d.anchors) {
                if (std::find(island.world->built.begin(), island.world->built.end(), root) !=
                    island.world->built.end()) {
                    links[d.pathId].insert(root);
                    links[root].insert(d.pathId);
                }
            }
        }
    }
    std::set<organic::Id> seen;
    for (const auto& [id, list] : links) {
        if (!seen.insert(id).second) {
            continue;
        }
        std::vector<organic::Id> pending{id};
        SurveyGroup group{"MultiLevelStructure", {}};
        while (!pending.empty()) {
            auto next = pending.back();
            pending.pop_back();
            group.members.push_back(idText(next));
            for (const auto& target : links.at(next)) {
                if (seen.insert(target).second) {
                    pending.push_back(target);
                }
            }
        }
        survey.groups.push_back(std::move(group));
    }
    std::sort(survey.conflicts.begin(), survey.conflicts.end(), [](const auto& a, const auto& b) {
        return std::tie(a.reservation, a.object, a.effect) < std::tie(b.reservation, b.object, b.effect);
    });
}
} // namespace riot
