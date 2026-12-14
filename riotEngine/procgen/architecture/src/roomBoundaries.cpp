#include "riot/core/localSeed.hpp"
#include "riot/procgen/architecture/roomBoundary.hpp"
#include "roomPlanning.hpp"
#include <algorithm>
#include <cmath>

namespace riot::architecture::enclosure {
struct Interval {
    double lo, hi;
    Id peer;
    bool glazed{};
};
Id partId(const Room& r, const std::string& side, const Id& from, const Id& to) {
    return compositeId({r.mark->id, Id(side.begin(), side.end()), from, to});
}
void addPiece(Room& r, const std::string& side, RoomRole role, RoomProperties properties, Ring outline,
              Ring walk, Id peer, Id from, Id to) {
    if (outline.size() < 3) {
        return;
    }
    Id id = partId(r, side, from, to);
    const auto occurrence = r.pieceCounts[id]++;
    if (occurrence) {
        id = compositeId({id, static_cast<std::int64_t>(occurrence)});
    }
    r.building.shell.push_back(
        {std::move(id), std::move(peer), side, role, properties, std::move(outline), std::move(walk), {}});
}
Ring Room::outline() const {
    const auto& p = building.profiles;
    Ring face = p.at("roof");
    const auto& right = p.at("right");
    face.insert(face.end(), right.begin() + 1, right.end());
    const auto& floor = p.at("floor");
    face.insert(face.end(), floor.rbegin() + 1, floor.rend());
    const auto& left = p.at("left");
    face.insert(face.end(), left.rbegin() + 1, left.rend() - 1);
    return face;
}
void backWall(Room& r) {
    if (!r.parent.empty()) {
        return;
    }
    const auto& p = r.building.profiles;
    addPiece(r, "rear", RoomRole::Back, {true, false, false, true, true}, r.outline());
    const size_t rear = r.building.shell.size() - 1; // the shell grows below, so keep its place
    const auto& infill = r.mark->envelope->infill;
    const auto bounds = r.mark->bounds;
    const double width = bounds.right - bounds.left, height = bounds.bottom - bounds.top;
    windows(r, rear);
    // Where the infill does not cover the wall, the frame shows through in recessed bays, one at each
    // panel joint, clear of the windows.
    const double pitch = std::max(infill.panelSpacingM, .5), bay = (1. - infill.coverage) * pitch;
    if (bay < .05 || width < 2. || height < 1.5) {
        return;
    }
    const double slab = slabDepth(r, "roof");
    for (double x = std::ceil((bounds.left + .55) / pitch) * pitch; x < bounds.right - .55; x += pitch) {
        const double a = std::max(x - bay * .5, bounds.left + .3),
                     b = std::min(x + bay * .5, bounds.right - .3);
        const auto& holes = r.building.shell[rear].holes;
        if (b - a < .05 || std::ranges::any_of(
                               holes,
                               [&](const Ring& hole) {
                                   const auto [west, east] = std::ranges::minmax(hole, {}, &WorldPoint::x);
                                   return b > west.x - .1 && a < east.x + .1;
                               })) {
            continue;
        }
        const auto ceiling = profileSpan(p.at("roof"), false, a, b),
                   floor = profileSpan(p.at("floor"), false, a, b);
        if (ceiling.size() < 2 || floor.size() < 2) {
            continue;
        }
        Ring outline;
        for (const auto point : ceiling) {
            outline.push_back({point.x, point.y + slab});
        }
        outline.insert(outline.end(), floor.rbegin(), floor.rend());
        addPiece(r, "rear-reveal", RoomRole::Back, {false, false, false, true, true}, std::move(outline));
    }
}
void windows(Room& r, size_t rear) {
    const auto& p = r.building.profiles;
    const auto& edit = choice(*r.mark, "rear");
    const auto& infill = r.mark->envelope->infill;
    const bool airy = r.mark->openness == "open" || r.mark->openness == "covered" ||
                      r.mark->purpose == "hall" || r.mark->purpose == "passage";
    const bool automatic = edit.opening == "auto" && r.mark->purpose != "storage" &&
                           !(r.building.excavation && r.building.excavation->buried);
    if (!automatic && edit.opening != "glazed" && edit.opening != "open-window") {
        return;
    }
    const auto bounds = r.mark->bounds;
    const double width = bounds.right - bounds.left, height = bounds.bottom - bounds.top;
    if (width < 3.1 || height < 2.35 || (infill.windowDensity == 0. && edit.openingSizeM <= 0.)) {
        return;
    }
    // Service rooms admit light above equipment. Low, wide storeys use a horizontal light
    // below their slab. The forge takes its head from the sloping roof and its solid returns.
    const bool service = r.mark->purpose == "service", wing = r.mark->purpose == "wing";
    const bool ribbon = height < 3.4 && width > 2.2 * height;
    // Preserve the hall's broad quiet spandrels. Manual apertures retain their explicit clear width.
    const double proportion = infill.windowDensity > 0. ? std::min(infill.windowDensity, .8)
                              : airy                    ? .65
                              : ribbon                  ? .61
                              : (wing || service)       ? .55
                                                        : .43;
    // One window, or up to three spread along a wide enough wall, sharing the glazed width.
    int count = 1 + int(std::lround(2. * std::clamp(infill.openingSpread, 0., 1.)));
    while (count > 1 && width / count < 3.1) {
        --count;
    }
    const double share = width / count;
    const double w = std::clamp(edit.openingSizeM > 0 ? edit.openingSizeM : proportion * share, 1.1,
                                std::min(.80 * share, share - 1.10));
    const double middle = (bounds.left + bounds.right) * .5 + (wing ? .09 * width : 0.) + edit.openingOffsetM;
    const double pitch = std::lerp(w + .6, share, std::clamp(infill.openingSpread, 0., 1.));
    for (int i = 0; i < count; ++i) {
        const double center = std::clamp(middle + (i - (count - 1) * .5) * pitch, bounds.left + .55 + w * .5,
                                         bounds.right - .55 - w * .5);
        const double sill = bounds.bottom - (service ? .46 * height : std::clamp(.22 * height, .65, 1.55));
        const double lintel = std::clamp(.18 * height, .43, 1.15);
        const double head = bounds.top + lintel;
        const double arch = std::min(.42 * (sill - head), .26 * w);
        Ring aperture{{center - w * .5, sill}};
        if (wing || ribbon || service) {
            // Two clipped shoulders carry one continuous lintel. Include the roof's actual
            // interior stations so a curved or pitched wing window retains the metric clearance.
            const double x0 = center - .5 * w, x1 = center + .5 * w;
            const double shoulder = std::min(.19 * w, service ? .38 : .66);
            auto crown = profileSpan(p.at("roof"), false, x0 + shoulder, x1 - shoulder);
            if (crown.size() < 2) {
                continue;
            }
            for (auto& point : crown) {
                point.y += lintel;
            }
            aperture.push_back({x0, crown.front().y + shoulder});
            aperture.insert(aperture.end(), crown.begin(), crown.end());
            aperture.push_back({x1, crown.back().y + shoulder});
        } else {
            // A broad hall or workshop can spring a single arched head without an intermediate post.
            for (int j = 0; j <= 20; ++j) {
                const double angle = 3.141592653589793 * (1. - j / 20.);
                aperture.push_back({center + .5 * w * std::cos(angle), head + arch * (1. - std::sin(angle))});
            }
        }
        aperture.push_back({center + w * .5, sill});
        auto& back = r.building.shell[rear];
        if (std::ranges::any_of(aperture, [&](auto point) { return !insidePolygon(point, back.outline); }) ||
            std::ranges::any_of(std::span(aperture).subspan(1, aperture.size() - 2),
                                [&](auto point) { return point.y >= sill - .15; }) ||
            std::ranges::any_of(back.holes, [&](const Ring& hole) {
                const auto [west, east] = std::ranges::minmax(hole, {}, &WorldPoint::x);
                return center + w * .5 > west.x - .3 && center - w * .5 < east.x + .3;
            })) {
            continue;
        }
        back.holes.push_back(aperture);
        const auto headProfile = std::span(aperture).subspan(1, aperture.size() - 2);
        r.building.openings.push_back({r.mark->id,
                                       {},
                                       "rear",
                                       {center, sampleSurface(headProfile, center).value_or(head)},
                                       {center, sill},
                                       edit.opening == "glazed" || (edit.opening == "auto" && !airy),
                                       true});
        if (edit.opening == "glazed" || (edit.opening == "auto" && !airy)) {
            addPiece(r, "rear-glass", RoomRole::Glass, {false, false, false, true, true},
                     std::move(aperture));
        }
    }
}
// Shared ownership requires agreement of both sampled curves over their entire common span.
static bool commonProfile(const Ring& line, const Ring& peer, bool vertical, double low, double high) {
    if (high - low <= jointM) {
        return false;
    }
    auto agrees = [&](const Ring& first, const Ring& other) {
        const auto stations = profileSpan(first, vertical, low, high);
        return !stations.empty() && std::ranges::all_of(stations, [&](auto point) {
            const double station = vertical ? point.y : point.x, cross = vertical ? point.x : point.y;
            const auto mate = crossCoordinate(other, vertical, station);
            return mate && std::abs(*mate - cross) <= jointM;
        });
    };
    return agrees(line, peer) && agrees(peer, line);
}
namespace {
constexpr double doorM = 2.13;         ///< Clear height of an automatic door.
constexpr double doorLapM = .08;       ///< How far a door's drive housing laps each face of its wall.
constexpr double doorHousingM = .30;   ///< Height of the drive housing over a sliding door.
constexpr double doorThresholdM = .01; ///< How far a threshold stands proud of the floor line.
constexpr double landingRiseM = .5;    ///< The most a door's landing slopes to meet the ground outside.
constexpr double stairGrade = .6;      ///< Rise per metre of the ramp between floors of different height.

// Where the ground outside a side wall is examined: past the wall's thickened sill and the cut dug
// for it, so a dug room looks at the rock beyond its cavity.
double approachX(const Room& r, const std::string& side) {
    const auto& line = r.building.profiles.at(side);
    const bool west = side == "left";
    const double thickness =
        roomThickness(choice(*r.mark, side).thicknessM, line.back().y - line.front().y, true, false);
    const double reach = std::max(.65, 1.32 * thickness + .35);
    return line.back().x + (west ? -reach : reach);
}

// What a door at the foot of a side wall would open onto.
struct Approach {
    bool sealed{};          ///< Ground fills the doorway outside the wall.
    double drop = INFINITY; ///< From the threshold down to the nearest walkable line; zero when level.
};
Approach approach(const Room& r, const std::string& side, const std::vector<Room>& rooms, const Site& site) {
    const auto& line = r.building.profiles.at(side);
    const double lo = line.front().y, hi = line.back().y;
    const double x = approachX(r, side), face = side == "left" ? r.mark->bounds.left : r.mark->bounds.right;
    const double head = std::max(lo + .20, hi - doorM);
    Approach result;
    // Ground up to a step (.35 m) above the threshold leaves the doorway usable.
    for (const double probe : {x, (x + face) * .5}) {
        result.sealed |= std::ranges::any_of(site.ground, [&](const auto& entry) {
            return entry.second->contains({probe, head + .05}) || entry.second->contains({probe, hi - .40});
        });
    }
    auto level = [&](std::optional<double> y) {
        if (!y) {
            return;
        }
        const double d = *y - hi;
        if (std::abs(d) <= .35) {
            result.drop = 0.;
        } else if (d > 0.) {
            result.drop = std::min(result.drop, d);
        }
    };
    for (const auto& bed : site.beds) {
        level(sampleSurface(bed.points, x));
    }
    for (const auto& route : site.routes) {
        level(sampleSurface(route.path.points, x));
    }
    // The floor of a room this one stands in, and the roof of a lower neighbour, are walkable too.
    for (const auto& peer : rooms) {
        const auto b = peer.mark->bounds;
        if (peer.grounded && peer.mark != r.mark && x > b.left && x < b.right) {
            level(sampleSurface(peer.building.profiles.at("floor"), x));
            level(sampleSurface(peer.building.profiles.at("roof"), x));
        }
    }
    return result;
}

// Authored routes that run through a side wall, as head-to-sill intervals of the wall.
std::vector<Interval> crossings(const Room& r, const std::string& side, const Site& site) {
    const auto& line = r.building.profiles.at(side);
    const double lo = line.front().y, hi = line.back().y;
    const bool west = side == "left";
    const auto outer = std::ranges::minmax_element(line, {}, &WorldPoint::x);
    const auto& edit = choice(*r.mark, side);
    const double thickness = edit.thicknessM > 0 ? edit.thicknessM : .48;
    const double xLow = outer.min->x - (west ? 1.32 * thickness : 0.);
    const double xHigh = outer.max->x + (west ? 0. : 1.32 * thickness);
    std::vector<Interval> result;
    for (const auto& path : site.fitSurfaces) {
        // Project the entire wall footprint onto the actual route to protect sloping
        // approaches. An authored crossing takes precedence over optional glazing or closure.
        auto run = profileSpan(path.points, false, xLow - .02, xHigh + .02);
        if (run.empty()) {
            continue;
        }
        auto range = std::ranges::minmax_element(run, {}, &WorldPoint::y);
        const double head = std::max(lo, range.min->y - 2.05), sill = std::min(hi, range.max->y + .16);
        if (sill - head >= personM && range.max->y <= hi + .32) {
            result.push_back({head, sill, path.id});
        }
    }
    return result;
}

// A side without any wall: requested, implied by the room's openness, or a passage's through sides.
bool absentSide(const Room& r, const std::string& side, bool shared) {
    const auto& mark = *r.mark;
    return choice(mark, side).opening == "absent" ||
           (!shared && (mark.openness == "open" || mark.openness == "covered")) ||
           ((mark.openness == "semi-enclosed" || (mark.openness == "auto" && mark.purpose == "service")) &&
            side == "right" && !shared) ||
           mark.purpose == "passage";
}

// The grounded room whose wall this side shares, or that contains this room flush with the side.
const Room* sideNeighbour(const Room& r, const std::string& side, const std::vector<Room>& rooms) {
    const auto& line = r.building.profiles.at(side);
    const auto bounds = r.mark->bounds;
    for (const auto& p : rooms) {
        if (!p.grounded || p.mark == r.mark) {
            continue;
        }
        const auto other = p.mark->bounds;
        const bool flush =
            contains(other, bounds) &&
            std::abs(side == "left" ? other.left - bounds.left : other.right - bounds.right) < jointM;
        const bool adjacent = side == "right" ? std::abs(bounds.right - other.left) < jointM
                                              : std::abs(bounds.left - other.right) < jointM;
        if (flush || (adjacent && overlaps(line.front().y, line.back().y, other.top, other.bottom))) {
            return &p;
        }
    }
    return nullptr;
}

// The walkable line nearest to a height at x outside a room: ground, a bed, a route, or the floor or
// roof of another room. Only lines within `reach` of the height count.
std::optional<double> walkableNear(const Room& r, double x, double y, double reach,
                                   const std::vector<Room>& rooms, const Site& site) {
    std::optional<double> best;
    auto consider = [&](std::optional<double> found) {
        if (found && std::abs(*found - y) <= reach && (!best || std::abs(*found - y) < std::abs(*best - y))) {
            best = found;
        }
    };
    for (const auto* paths : {&site.beds, &site.groundWalks}) {
        for (const auto& path : *paths) {
            consider(sampleSurface(path.points, x));
        }
    }
    for (const auto& route : site.routes) {
        consider(sampleSurface(route.path.points, x));
    }
    for (const auto& peer : rooms) {
        const auto b = peer.mark->bounds;
        if (peer.grounded && peer.mark != r.mark && x > b.left && x < b.right) {
            consider(sampleSurface(peer.building.profiles.at("floor"), x));
            consider(sampleSurface(peer.building.profiles.at("roof"), x));
        }
    }
    return best;
}

// A doorway at floor level gets a powered split door: a drive housing over it and a threshold under
// it, both in the shell, and two sliding leaves published apart (Building::doors) so that a runtime
// can open them. None of that is ever met: the doorway stays clear for movement. A door to the
// outside also gets a landing: a walkable slab through the wall's section to the edge of the room's
// cut, sloping to the ground there when it is a little higher or lower, so a runner crosses the
// threshold without a gap or a jump.
void doorFittings(Room& r, const std::string& side, const std::vector<Room>& rooms, const Site& site) {
    const auto& line = r.building.profiles.at(side);
    const double lo = line.front().y, hi = line.back().y;
    const double inward = side == "left" ? 1. : -1.;
    std::vector<RoomOpening> doors;
    for (const auto& opening : r.building.openings) {
        if (opening.boundary == side && !opening.window && !opening.glazed && opening.b.y >= hi - .40 &&
            opening.b.y - opening.a.y >= personM) {
            doors.push_back(opening);
        }
    }
    for (const auto& door : doors) {
        const double head = door.a.y, sill = door.b.y;
        const bool partition =
            std::ranges::any_of(rooms, [&](const auto& peer) { return peer.mark->id == door.peer; });
        const double thickness = roomThickness(choice(*r.mark, side).thicknessM, hi - lo, true, partition);
        const double face = crossCoordinate(line, true, sill).value_or(door.b.x);
        // The section is 32 % deeper at the sill (plateOutline). The frame laps both faces of the wall.
        const double section = thickness * 1.32;
        const double outer = face - inward * (section + doorLapM), inner = face + inward * doorLapM;
        const double l = std::min(outer, inner), rgt = std::max(outer, inner);
        const RoomProperties seen{false, false, false, false, true};
        // The drive housing over the doorway, its lower corners chamfered, and a threshold whose
        // top stands no more than a centimetre proud of the floor line, so nothing trips a runner.
        constexpr double chamfer = .07;
        addPiece(r, side + "-door-head", RoomRole::Lining, seen,
                 {{l, head - doorHousingM},
                  {rgt, head - doorHousingM},
                  {rgt, head - chamfer},
                  {rgt - chamfer, head},
                  {l + chamfer, head},
                  {l, head - chamfer}},
                 {}, door.peer);
        const double tread = sill - doorThresholdM;
        if (door.peer == u"exterior") {
            // The landing ends where the walls' cut ends (installation in level/excavation.cpp),
            // which is where the ground outside it is clipped.
            const double floor = hi, end = face - inward * (section + .05);
            const double length = std::abs(end - face), slab = slabDepth(r, "floor");
            const double reach = std::min(landingRiseM, length * .75);
            const double ground =
                walkableNear(r, end - inward * .02, floor, reach, rooms, site).value_or(floor);
            const double low = std::max(floor + slab, ground + .08);
            addPiece(r, side + "-landing", RoomRole::Floor, {false, true, true, false, true},
                     inward > 0 ? Ring{{end, ground}, {face, floor}, {face, floor + slab}, {end, low}}
                                : Ring{{face, floor}, {end, ground}, {end, low}, {face, floor + slab}},
                     inward > 0 ? Ring{{end, ground}, {face, floor}} : Ring{{face, floor}, {end, ground}},
                     door.peer);
        }
        const auto peer = std::ranges::find_if(rooms, [&](const auto& p) { return p.mark->id == door.peer; });
        const auto other = peer == rooms.end()
                               ? std::nullopt
                               : sampleSurface(peer->building.profiles.at("floor"), face - inward * .05);
        if (other && std::abs(*other - hi) > .04) {
            // Rooms whose floors differ are joined by a ramp down into the lower one, level with the
            // higher floor at the wall. Where the lower room is too short for a ramp of 45 degrees
            // the step stays.
            const bool down = hi > *other; // this room's floor is the lower one
            const double top = std::min(hi, *other), bottom = std::max(hi, *other), rise = bottom - top;
            const double into = down ? inward : -inward, start = down ? face : face - inward * section;
            const auto lower = down ? r.mark->bounds : peer->mark->bounds;
            const double run = std::min(rise / stairGrade, lower.right - lower.left - 1.2);
            if (run > 0. && rise <= run) {
                Ring walk{{face, top}, {start, top}, {start + into * run, bottom}};
                if (start == face) {
                    walk.erase(walk.begin());
                }
                if (into < 0) {
                    std::ranges::reverse(walk);
                }
                Ring outline = walk;
                outline.push_back({face, bottom});
                addPiece(r, side + "-stair", RoomRole::Floor, {false, true, true, false, true},
                         std::move(outline), std::move(walk), door.peer);
            }
        }
        addPiece(r, side + "-door-sill", RoomRole::Lining, seen,
                 {{l + .08, tread},
                  {rgt - .08, tread},
                  {rgt - .04, tread + .04},
                  {rgt - .04, sill + .08},
                  {l + .04, sill + .08},
                  {l + .04, tread + .04}},
                 {}, door.peer);
        // Two heavy leaves fill the wall's section and meet at a stepped seam halfway up the doorway:
        // the room-side half of the upper leaf laps over the lower one. Each slides out of sight into
        // the housing or the threshold.
        const double leaf = std::clamp(section - .06, .10, .40), centre = face - inward * section * .5;
        const double out = centre - inward * leaf * .5, in = centre + inward * leaf * .5;
        const double seam = (head + tread) * .5, step = std::min(.045, (tread - head) * .03);
        auto span = [](double a, double b) { return std::pair{std::min(a, b), std::max(a, b)}; };
        const auto [la, ra] = span(out, in);
        const auto [ia, ib] = span(centre, in);  // the room-side half
        const auto [oa, ob] = span(out, centre); // the outside half
        // A doorway is as wide as a person needs, never wider than the shallower of the two rooms.
        double width = std::min(doorDepthM, r.building.wallDepth);
        if (peer != rooms.end()) {
            width = std::min(width, peer->building.wallDepth);
        }
        SlidingDoor sliding{door.peer, side, {l, rgt, head, tread}, width, {}};
        // Ring order starts at a top corner of the tongue so a fan from it covers the leaf.
        DoorLeaf upper{inward > 0 ? Ring{{ib, head},
                                         {ib, seam + step},
                                         {ia, seam + step},
                                         {ia, seam - step},
                                         {la, seam - step},
                                         {la, head}}
                                  : Ring{{ia, head},
                                         {ra, head},
                                         {ra, seam - step},
                                         {ib, seam - step},
                                         {ib, seam + step},
                                         {ia, seam + step}},
                       {0, head - (seam + step)}};
        DoorLeaf lower{inward > 0 ? Ring{{oa, tread},
                                         {oa, seam - step},
                                         {ob, seam - step},
                                         {ob, seam + step},
                                         {ra, seam + step},
                                         {ra, tread}}
                                  : Ring{{ob, tread},
                                         {la, tread},
                                         {la, seam + step},
                                         {oa, seam + step},
                                         {oa, seam - step},
                                         {ob, seam - step}},
                       {0, tread - (seam - step)}};
        sliding.leaves = {std::move(upper), std::move(lower)};
        r.building.doors.push_back(std::move(sliding));
    }
}
} // namespace

void chooseEntrances(std::vector<Room>& rooms, const Site& site) {
    // Rooms reach each other through a partition door in a shared wall, or by standing one in another.
    std::vector<size_t> group(rooms.size());
    for (size_t i = 0; i < rooms.size(); ++i) {
        group[i] = i;
    }
    auto root = [&](size_t i) {
        while (group[i] != i) {
            i = group[i] = group[group[i]];
        }
        return i;
    };
    for (size_t i = 0; i < rooms.size(); ++i) {
        for (size_t j = 0; j < rooms.size(); ++j) {
            const auto &a = rooms[i], &b = rooms[j];
            if (i == j || !a.grounded || !b.grounded) {
                continue;
            }
            const auto p = a.mark->bounds, q = b.mark->bounds;
            // The same choice of door as boundary() makes for a shared wall (a's right, b's left).
            const auto &own = choice(*a.mark, "right"), &adjacentEdit = choice(*b.mark, "left");
            const auto& door = adjacentEdit.opening == "closed" ||
                                       (own.opening != "closed" &&
                                        (adjacentEdit.opening == "passage" ||
                                         (own.opening == "auto" && adjacentEdit.opening != "auto")))
                                   ? adjacentEdit
                                   : own;
            const bool open = own.opening == "absent" || adjacentEdit.opening == "absent" ||
                              door.opening == "auto" || door.opening == "passage";
            const bool linked = std::abs(p.right - q.left) < jointM && open &&
                                std::min(p.bottom, q.bottom) - std::max(p.top, q.top) >= personM + .22 &&
                                std::abs(p.bottom - q.bottom) <= personM;
            if (linked || contains(p, q)) {
                group[root(i)] = root(j);
            }
        }
    }
    struct Candidate {
        double drop;
        size_t room;
        std::string side;
    };
    std::vector<Candidate> candidates;
    std::set<size_t> open;
    for (size_t i = 0; i < rooms.size(); ++i) {
        auto& r = rooms[i];
        if (!r.grounded) {
            continue;
        }
        for (const std::string side : {"left", "right"}) {
            const auto& line = r.building.profiles.at(side);
            const bool shared = sideNeighbour(r, side, rooms) != nullptr;
            const auto& opening = choice(*r.mark, side).opening;
            if (absentSide(r, side, shared) || (!shared && !crossings(r, side, site).empty())) {
                open.insert(root(i));
                continue;
            }
            if (shared || line.back().y - line.front().y <= personM + .45 ||
                (opening != "auto" && opening != "passage")) {
                continue;
            }
            const auto outside = approach(r, side, rooms, site);
            if (outside.sealed) {
                continue;
            }
            if (opening == "passage" || outside.drop == 0.) {
                if (opening == "auto") {
                    r.entrances.insert(side);
                }
                open.insert(root(i));
            } else {
                candidates.push_back({outside.drop, i, side});
            }
        }
    }
    // A closed group gets one door, where stepping out (or in) is easiest.
    std::ranges::sort(candidates, [&](const auto& a, const auto& b) {
        return std::tie(a.drop, rooms[a.room].mark->id, a.side) <
               std::tie(b.drop, rooms[b.room].mark->id, b.side);
    });
    for (const auto& c : candidates) {
        if (open.insert(root(c.room)).second) {
            rooms[c.room].entrances.insert(c.side);
        }
    }
    for (size_t i = 0; i < rooms.size(); ++i) {
        rooms[i].reachable = open.contains(root(i));
    }
}

void boundary(Room& r, const std::string& side, const std::vector<Room>& rooms, const Site& site,
              std::vector<organic::Reservation>* clearances) {
    auto& b = r.building;
    const auto& line = b.profiles.at(side);
    const bool vertical = side == "left" || side == "right", floor = side == "floor";
    const auto bounds = r.mark->bounds;
    const auto& edit = choice(*r.mark, side);
    if ((!vertical && !(floor ? r.floorOwner : r.roofOwner).empty())) {
        return;
    }
    const double lo = vertical ? line.front().y : line.front().x,
                 hi = vertical ? line.back().y : line.back().x;
    std::vector<Interval> cuts;
    std::vector<Interval> shared;
    for (const auto& p : rooms) {
        if (!p.grounded || p.mark == r.mark) {
            continue;
        }
        const auto other = p.mark->bounds;
        double requestedClearance = 0.;
        for (const auto& joint : r.mark->envelope->passages) {
            if (joint.side == side && joint.peer == p.mark->id) {
                requestedClearance = joint.clearanceM;
                break;
            }
        }
        if (vertical && contains(other, bounds) &&
            std::abs(side == "left" ? other.left - bounds.left : other.right - bounds.right) < jointM) {
            cuts.push_back({lo, hi, p.mark->id});
            continue;
        }
        if (!vertical && floor && contains(other, bounds) &&
            std::abs(other.bottom - bounds.bottom) < jointM) {
            cuts.push_back({lo, hi, p.mark->id});
            continue;
        }
        if (vertical) {
            const bool adjacent = side == "right" ? std::abs(bounds.right - other.left) < jointM
                                                  : std::abs(bounds.left - other.right) < jointM;
            if (!adjacent || !overlaps(lo, hi, other.top, other.bottom)) {
                continue;
            }
            const auto& opposing = p.building.profiles.at(side == "right" ? "left" : "right");
            const double begin = std::max(lo, opposing.front().y), end = std::min(hi, opposing.back().y);
            if (end <= begin) {
                continue;
            }
            if (!commonProfile(line, opposing, true, begin, end)) {
                continue;
            }
            // The wall between two rooms belongs to the left one (it is that room's right side),
            // unless that room has no wall there, as a tunnel has none: then this side owns it.
            const std::string facing = side == "right" ? "left" : "right";
            if (side == "left" && !absentSide(p, facing, true)) {
                cuts.push_back({begin, end, p.mark->id});
                continue;
            }
            shared.push_back({begin, end, p.mark->id});
            const auto& adjacentEdit = choice(*p.mark, facing);
            // A closed request seals the joint. Requested access takes precedence over daylight.
            const auto& door = adjacentEdit.opening == "closed" ||
                                       (edit.opening != "closed" &&
                                        (adjacentEdit.opening == "passage" ||
                                         (edit.opening == "auto" && adjacentEdit.opening != "auto")))
                                   ? adjacentEdit
                                   : edit;
            if (adjacentEdit.opening == "absent" || edit.opening == "absent") {
                cuts.push_back({begin, end, p.mark->id});
                continue;
            }
            if (door.opening != "closed" && end - begin >= personM + .22 &&
                std::abs(bounds.bottom - other.bottom) <= personM) {
                const bool window = door.opening == "open-window" || door.opening == "glazed";
                const double sill =
                    std::clamp(end - (window ? 1.05 : 0.) - door.openingOffsetM, begin + .16, end);
                const double head = std::max(
                    begin + .16,
                    sill - (door.openingSizeM > 0 ? door.openingSizeM
                                                  : (window ? 1.10 : std::max(2.13, requestedClearance))));
                if (sill - head >= (window ? .35 : personM)) {
                    cuts.push_back({head, sill, p.mark->id, door.opening == "glazed"});
                    const double x = side == "left" ? bounds.left : bounds.right;
                    b.openings.push_back({r.mark->id,
                                          p.mark->id,
                                          side,
                                          {crossCoordinate(line, true, head).value_or(x), head},
                                          {crossCoordinate(line, true, sill).value_or(x), sill},
                                          door.opening == "glazed",
                                          window});
                }
            }
        } else {
            const bool adjacent = floor ? std::abs(bounds.bottom - other.top) < jointM
                                        : std::abs(bounds.top - other.bottom) < jointM;
            if (!adjacent || !overlaps(lo, hi, other.left, other.right)) {
                continue;
            }
            const double a = std::max(lo, other.left), z = std::min(hi, other.right);
            const auto& opposite = p.building.profiles.at(floor ? "roof" : "floor");
            if (!commonProfile(line, opposite, false, a, z)) {
                continue;
            }
            if (!floor) {
                cuts.push_back({a, z, p.mark->id});
                continue;
            }
            shared.push_back({a, z, p.mark->id});
            const auto& hatch = edit.opening == "auto" ? choice(*p.mark, "roof") : edit;
            if ((hatch.opening == "shaft" || (hatch.opening == "auto" && requestedClearance > 0.)) &&
                z - a > 2.4) {
                const double w = std::clamp(hatch.openingSizeM > 0 ? hatch.openingSizeM
                                                                   : std::max(1.55, requestedClearance),
                                            .7, z - a - .8);
                const double center =
                    std::clamp((a + z) * .5 + hatch.openingOffsetM, a + .4 + w * .5, z - .4 - w * .5);
                cuts.push_back({center - w * .5, center + w * .5, p.mark->id});
                b.openings.push_back({r.mark->id,
                                      p.mark->id,
                                      side,
                                      {center - w * .5, bounds.bottom},
                                      {center + w * .5, bounds.bottom}});
            }
        }
    }
    if (!vertical) {
        // Intersect the exact piecewise-linear walking corridor with this slab. A partial
        // coincident authored deck replaces just its overlap; a raised route can cut a ceiling.
        // Ground replaces a floor only where it lies within a step under the slab: ground further
        // under a raised floor leaves the floor whole, or a runner inside would drop through a hole.
        // Include both profiles' stations so intersections are exact even on inclined runs.
        const double slab = slabDepth(r, side);
        auto protect = [&](const organic::Path& route, double lower, std::vector<Interval>& into) {
            const double left = std::max(lo, route.points.front().x),
                         right = std::min(hi, route.points.back().x);
            if (right - left < jointM) {
                return;
            }
            std::vector<double> stations{left, right};
            for (const auto* points : {&line, &route.points}) {
                for (auto p : *points) {
                    if (p.x > left && p.x < right) {
                        stations.push_back(p.x);
                    }
                }
            }
            std::ranges::sort(stations);
            const double upper = .55;
            for (size_t i = 1; i < stations.size(); ++i) {
                const double x = stations[i - 1], z = stations[i];
                if (z <= x) {
                    continue;
                }
                const double a = *sampleSurface(line, x) - *sampleSurface(route.points, x);
                const double bHeight = *sampleSurface(line, z) - *sampleSurface(route.points, z);
                double t0 = 0., t1 = 1.;
                if (std::abs(bHeight - a) < 1e-10) {
                    if (a < lower || a > upper) {
                        continue;
                    }
                } else {
                    const auto ends = std::minmax({(lower - a) / (bHeight - a), (upper - a) / (bHeight - a)});
                    t0 = std::max(0., ends.first);
                    t1 = std::min(1., ends.second);
                }
                if (t1 > t0) {
                    into.push_back({std::lerp(x, z, t0), std::lerp(x, z, t1), route.id});
                }
            }
        };
        for (const auto& route : site.routes) {
            protect(route.path, -2.05 - slab, cuts);
        }
        for (const auto& walk : site.groundWalks) {
            // Bridge gaps no runner could stand on, so that uneven ground leaves no sliver of floor.
            std::vector<Interval> ground;
            protect(walk, floor ? -slab - .35 : -2.05 - slab, ground);
            for (const auto& cut : ground) {
                if (!cuts.empty() && cuts.back().peer == cut.peer && cut.lo - cuts.back().hi < 1.) {
                    cuts.back().hi = std::max(cuts.back().hi, cut.hi);
                } else {
                    cuts.push_back(cut);
                }
            }
        }
    }
    if (vertical) {
        const bool west = side == "left";
        const double x = west ? bounds.left : bounds.right;
        for (const auto& crossing : crossings(r, side, site)) {
            cuts.push_back(crossing);
            b.openings.push_back({r.mark->id, crossing.peer, side, {x, crossing.lo}, {x, crossing.hi}});
        }
        const bool explicitExterior =
            edit.opening == "glazed" || edit.opening == "open-window" || edit.opening == "passage";
        const bool claimedByRoom = std::ranges::any_of(cuts, [&](const auto& cut) {
            return std::ranges::any_of(rooms, [&](const auto& peer) { return peer.mark->id == cut.peer; });
        });
        if (shared.empty() && (cuts.empty() || (explicitExterior && !claimedByRoom))) {
            // chooseEntrances() picked the sides with a door. An upper storey can instead expose a
            // side window, without promising a reachable jump.
            const auto outside = approach(r, side, rooms, site);
            const bool entrance = r.entrances.contains(side);
            const bool passage = edit.opening == "passage" || (edit.opening == "auto" && entrance);
            const bool daylight =
                edit.opening == "auto" && !west && !entrance && outside.drop != 0. &&
                (r.mark->purpose == "workshop" || r.mark->purpose == "wing" || r.mark->purpose == "room") &&
                hi - lo >= 2.8;
            const bool window = daylight || edit.opening == "open-window" || edit.opening == "glazed";
            if ((passage || window) && hi - lo > personM + .45) {
                const double size = edit.openingSizeM > 0 ? edit.openingSizeM : (passage ? doorM : 1.10);
                const double sill = std::clamp(hi - (window ? 1.05 : 0.) - edit.openingOffsetM, lo + .36, hi);
                const double head = std::max(lo + .20, sill - size);
                // Probe the actual aperture: a window can clear ground that would block a door.
                const double ahead = approachX(r, side);
                const bool sealedByGround =
                    (passage && outside.sealed) || std::ranges::any_of(site.ground, [&](const auto& entry) {
                        return entry.second->contains({ahead, head + .05}) ||
                               entry.second->contains({ahead, sill - (passage ? .40 : .05)});
                    });
                if (!sealedByGround && sill - head >= (passage ? personM : .35)) {
                    const bool glazed = edit.opening == "glazed" || (daylight && r.mark->purpose != "wing");
                    cuts.push_back({head, sill, u"exterior", glazed});
                    b.openings.push_back(
                        {r.mark->id, u"exterior", side, {x, head}, {x, sill}, glazed, window});
                }
            }
        }
        if (absentSide(r, side, !shared.empty())) {
            r.absentSides.insert(side);
            std::erase_if(b.openings, [&](const auto& opening) { return opening.boundary == side; });
            cuts = {{lo, hi, r.mark->id}};
        }
    }
    const double outsideThickness = roomThickness(edit.thicknessM, hi - lo, vertical, false);
    for (const auto& space : site.protectedSpace) {
        const auto q = space.bounds;
        if (vertical) {
            const auto range = std::ranges::minmax_element(line, {}, &WorldPoint::x);
            if (overlaps(range.min->x - outsideThickness * 1.32, range.max->x + outsideThickness * 1.32,
                         q.left, q.right)) {
                cuts.push_back({q.top - .01, q.bottom + .01, space.id});
            }
        } else {
            const auto range = std::ranges::minmax_element(line, {}, &WorldPoint::y);
            if (overlaps(range.min->y, range.max->y + outsideThickness, q.top, q.bottom)) {
                cuts.push_back({q.left - .01, q.right + .01, space.id});
            }
        }
    }
    // Retain the open throat in world metres before any casting is proposed. The inset
    // excludes numerical contact at an existing cut edge. A missing frontage spans the full side.
    if (clearances) {
        for (const auto& cut : cuts) {
            const double low = std::max(lo, cut.lo) + 1e-6, high = std::min(hi, cut.hi) - 1e-6;
            const auto span = profileSpan(line, vertical, low, high);
            if (span.empty()) {
                continue;
            }
            const auto cross =
                std::ranges::minmax_element(span, {}, vertical ? &WorldPoint::x : &WorldPoint::y);
            const Bounds throat =
                vertical
                    ? Bounds{cross.min->x - organicReachM, cross.max->x + organicReachM, low, high}
                    : Bounds{low, high, cross.min->y - outsideThickness, cross.max->y + outsideThickness};
            clearances->push_back({cut.peer, throat});
        }
    }
    // The glass fills only an unobstructed requested aperture. Route and reservation openings win.
    for (const auto& cut : cuts) {
        if (!cut.glazed) {
            continue;
        }
        if (std::ranges::none_of(cuts, [&](const auto& other) {
                return !other.glazed && overlaps(other.lo, other.hi, cut.lo, cut.hi);
            })) {
            auto pane = profileSpan(line, true, cut.lo, cut.hi);
            addPiece(r, side + "-glazing", RoomRole::Glass, {false, true, false, true, true},
                     plateOutline(pane, side, .075, bounds), {}, cut.peer);
        } else {
            for (auto& opening : b.openings) {
                if (opening.boundary == side && opening.peer == cut.peer && opening.a.y == cut.lo) {
                    opening.glazed = false;
                }
            }
        }
    }
    std::ranges::sort(cuts, [](const auto& a, const auto& z) {
        return std::tie(a.lo, a.hi, a.peer) < std::tie(z.lo, z.hi, z.peer);
    });
    double cursor = lo;
    Id last;
    auto writeSection = [&](double start, double end, const Id& next, const Id& peer, bool needsRearTie) {
        auto profile = profileSpan(line, vertical, start, end);
        if (profile.size() < 2) {
            return;
        }
        if (needsRearTie) {
            // A remnant between two passages needs a real connection to the seated rear sheet.
            const double y = (start + end) * .5;
            const WorldPoint joint{*crossCoordinate(line, true, y) + (side == "left" ? .035 : -.035), y};
            const bool tied = std::ranges::any_of(b.shell, [&](const auto& piece) {
                return piece.role == RoomRole::Back && insidePolygon(joint, piece.outline) &&
                       std::ranges::none_of(piece.holes,
                                            [&](const auto& hole) { return insidePolygon(joint, hole); });
            });
            if (!tied) {
                return;
            }
        }
        const bool partition = vertical && !peer.empty();
        const double thickness = roomThickness(edit.thicknessM, hi - lo, vertical, partition);
        auto section = profile;
        const bool organic = r.mark->envelope->organicContours && r.mark->envelope->organicStrength > 0.;
        bool roundStart = false, roundEnd = false;
        if (!vertical) {
            // Carry the slab over the exterior bearing, including at a pitched corner.
            auto exterior = [&](bool west) {
                return r.parent.empty() && std::ranges::none_of(rooms, [&](const auto& other) {
                           if (!other.grounded || other.mark == r.mark) {
                               return false;
                           }
                           const auto q = other.mark->bounds;
                           return std::abs(west ? bounds.left - q.right : bounds.right - q.left) < jointM &&
                                  overlaps(bounds.top, bounds.bottom, q.top, q.bottom);
                       });
            };
            if (start == lo && exterior(true)) {
                section.front().x -= .22;
                roundStart = organic;
            }
            if (end == hi && exterior(false)) {
                section.back().x += .22;
                roundEnd = organic;
            }
        }
        auto outline = plateOutline(section, side, thickness, bounds);
        // An organic room rounds the free corners of its slab ends: a roof's upper ones, inside the
        // wall's rounded eave, and a floor's lower ones; the wall stands on the floor's upper ones.
        // The outline runs left to right along the top and back along the underside.
        const double rounding = std::min(.12, .45 * thickness);
        if (roundEnd) {
            outline = roundCorners(outline, {floor ? section.size() : section.size() - 1}, rounding);
        }
        if (roundStart) {
            outline = roundCorners(outline, {floor ? outline.size() - 1 : 0}, rounding);
        }
        if (vertical && !partition && organic) {
            // An organic wall rounds the edges of its windows. The outline runs down the inner face
            // and back up the outer one.
            auto window = [&](double y, bool head) {
                return std::ranges::any_of(b.openings, [&](const auto& opening) {
                    return opening.boundary == side && opening.window &&
                           std::abs((head ? opening.a.y : opening.b.y) - y) < 1e-6;
                });
            };
            const double edge = std::min(.1, .3 * thickness);
            if (window(end, true)) {
                outline = roundCorners(outline, {section.size() - 1, section.size()}, edge);
            }
            if (window(start, false)) {
                outline = roundCorners(outline, {0, outline.size() - 1}, edge);
            }
        }
        addPiece(r, side,
                 vertical ? (partition ? RoomRole::Partition : RoomRole::Bearing)
                          : (floor ? RoomRole::Floor : RoomRole::Roof),
                 {!partition, true, !vertical, true, true}, std::move(outline), vertical ? Ring{} : profile,
                 peer, last, next);
    };
    // A tall wall may touch different storeys, and a slab may overhang its neighbour.
    // Split the remaining solid at each ownership transition before assigning thickness and role.
    std::ranges::sort(shared, {}, &Interval::lo);
    auto solid = [&](double end, const Id& next) {
        double start = cursor;
        const bool needsRearTie = vertical && cursor > lo + jointM && end < hi - jointM;
        for (const auto& seam : shared) {
            const double a = std::max(start, seam.lo), z = std::min(end, seam.hi);
            if (z <= a) {
                continue;
            }
            if (a > start) {
                writeSection(start, a, seam.peer, {}, needsRearTie);
            }
            writeSection(a, z, z == end ? next : seam.peer, seam.peer, needsRearTie);
            start = z;
        }
        if (end > start) {
            writeSection(start, end, next, {}, needsRearTie);
        }
    };
    for (const auto& cut : cuts) {
        if (cut.hi <= cursor || cut.lo >= hi) {
            continue;
        }
        if (cut.lo > cursor + 1e-7) {
            solid(cut.lo, cut.peer);
        }
        cursor = std::min(hi, std::max(cursor, cut.hi));
        last = cut.peer;
    }
    if (hi > cursor + 1e-7) {
        solid(hi, {});
    }
    if (vertical) {
        doorFittings(r, side, rooms, site);
    }
}
} // namespace riot::architecture::enclosure
