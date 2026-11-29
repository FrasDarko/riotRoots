#include "riot/localSeed.hpp"
#include "riot/rockComposition.hpp"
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
void backWall(Room& r) {
    if (!r.parent.empty()) {
        return;
    }
    auto& p = r.building.profiles;
    Ring face = p.at("roof");
    const auto& right = p.at("right");
    face.insert(face.end(), right.begin() + 1, right.end());
    const auto& floor = p.at("floor");
    face.insert(face.end(), floor.rbegin() + 1, floor.rend());
    const auto& left = p.at("left");
    face.insert(face.end(), left.rbegin() + 1, left.rend() - 1);
    addPiece(r, "rear", RoomRole::Back, {true, false, false, true, true}, std::move(face));
    auto& back = r.building.shell.back();
    const auto& edit = choice(*r.mark, "rear");
    const bool airy = r.mark->openness == "open" || r.mark->openness == "covered" ||
                      r.mark->purpose == "hall" || r.mark->purpose == "passage";
    const bool automatic = edit.opening == "auto" && r.mark->purpose != "storage" && !r.building.excavation;
    if (!automatic && edit.opening != "glazed" && edit.opening != "open-window") {
        return;
    }
    const auto bounds = r.mark->bounds;
    const double width = bounds.right - bounds.left, height = bounds.bottom - bounds.top;
    if (width < 3.1 || height < 2.35) {
        return;
    }
    // Service rooms admit light above equipment. Low, wide storeys use a horizontal light
    // below their slab. The forge takes its head from the sloping roof and its solid returns.
    const bool service = r.mark->purpose == "service", wing = r.mark->purpose == "wing";
    const bool ribbon = height < 3.4 && width > 2.2 * height;
    // Preserve the hall's broad quiet spandrels. Manual apertures retain their explicit clear width.
    const double proportion = airy ? .65 : ribbon ? .61 : (wing || service) ? .55 : .43;
    const double w = std::clamp(edit.openingSizeM > 0 ? edit.openingSizeM : proportion * width, 1.1,
                                std::min(.80 * width, width - 1.10));
    const double center =
        std::clamp((bounds.left + bounds.right) * .5 + (wing ? .09 * width : 0.) + edit.openingOffsetM,
                   bounds.left + .55 + w * .5, bounds.right - .55 - w * .5);
    const double sill = bounds.bottom - (service ? .46 * height : std::clamp(.22 * height, .65, 1.55));
    const double lintel = std::clamp(.18 * height, .43, 1.15);
    const double head = bounds.top + lintel;
    const double arch = std::min(.42 * (sill - head), .26 * w);
    double eastSill = center + w * .5;
    Ring aperture{{center - w * .5, sill}};
    if (!r.outerFaces.empty()) {
        // Project the fitted roof into the light. Its ridge and both spring heights follow
        // the room. Flared jambs take their rake from the wall's travel above the sill.
        const auto& roof = p.at("roof");
        const double west = center - .5 * w, east = center + .5 * w;
        auto rake = [&](const char* side) {
            const auto& wall = p.at(side);
            return std::clamp(crossCoordinate(wall, true, sill).value_or(wall.back().x) -
                                  crossCoordinate(wall, true, head + arch).value_or(wall.front().x),
                              -.13 * w, .13 * w);
        };
        aperture.front().x += rake("left");
        eastSill += rake("right");
        for (int i = 0; i <= 24; ++i) {
            const double angle = 3.141592653589793 * i / 24.;
            const double t = .5 * (1. - std::cos(angle));
            const double ceiling = *sampleSurface(roof, std::lerp(roof.front().x, roof.back().x, t));
            aperture.push_back({std::lerp(west, east, t), ceiling + lintel + arch * (1. - std::sin(angle))});
        }
    } else if (wing || ribbon || service) {
        // Two clipped shoulders carry one continuous lintel. Include the roof's actual
        // interior stations so a curved or pitched wing window retains the metric clearance.
        const double x0 = center - .5 * w, x1 = center + .5 * w;
        const double shoulder = std::min(.19 * w, service ? .38 : .66);
        auto crown = profileSpan(p.at("roof"), false, x0 + shoulder, x1 - shoulder);
        if (crown.size() < 2) {
            return;
        }
        for (auto& point : crown) {
            point.y += lintel;
        }
        aperture.push_back({x0, crown.front().y + shoulder});
        aperture.insert(aperture.end(), crown.begin(), crown.end());
        aperture.push_back({x1, crown.back().y + shoulder});
    } else {
        // A broad hall or workshop can spring a single arched head without an intermediate post.
        for (int i = 0; i <= 20; ++i) {
            const double angle = 3.141592653589793 * (1. - i / 20.);
            aperture.push_back({center + .5 * w * std::cos(angle), head + arch * (1. - std::sin(angle))});
        }
    }
    aperture.push_back({eastSill, sill});
    if (std::ranges::any_of(aperture, [&](auto point) { return !insidePolygon(point, back.outline); }) ||
        std::ranges::any_of(std::span(aperture).subspan(1, aperture.size() - 2),
                            [&](auto point) { return point.y >= sill - .15; })) {
        return;
    }
    back.holes.push_back(aperture);
    const auto headProfile = std::span(aperture).subspan(1, aperture.size() - 2);
    r.building.openings.push_back({r.mark->id,
                                   {},
                                   "rear",
                                   {center, sampleSurface(headProfile, center).value_or(head)},
                                   {center, sill},
                                   edit.opening == "glazed" || (edit.opening == "auto" && !airy)});
    if (edit.opening == "glazed" || (edit.opening == "auto" && !airy)) {
        addPiece(r, "rear-glass", RoomRole::Glass, {false, false, false, true, true}, std::move(aperture));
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
void boundary(Room& r, const std::string& side, const std::vector<Room>& rooms, const Site& site) {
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
    const auto cast = r.outerFaces.find(side);
    const bool organic = cast != r.outerFaces.end();
    std::vector<Interval> cuts;
    bool partition = false;
    Id shared;
    for (const auto& p : rooms) {
        if (!p.grounded || p.mark == r.mark) {
            continue;
        }
        const auto other = p.mark->bounds;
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
            if (side == "left") {
                cuts.push_back({begin, end, p.mark->id});
                continue;
            }
            partition = true;
            shared = p.mark->id;
            const auto& adjacentEdit = choice(*p.mark, "left");
            const auto& door =
                edit.opening == "auto" && !r.mark->envelope->boundaries.contains(side) ? adjacentEdit : edit;
            if (door.opening != "closed" && end - begin >= personM + .22 &&
                std::abs(bounds.bottom - other.bottom) <= personM) {
                const bool window = door.opening == "open-window" || door.opening == "glazed";
                const double sill =
                    std::clamp(end - (window ? 1.05 : 0.) - door.openingOffsetM, begin + .16, end);
                const double head = std::max(
                    begin + .16, sill - (door.openingSizeM > 0 ? door.openingSizeM : (window ? 1.10 : 2.13)));
                if (sill - head >= (window ? .35 : personM)) {
                    cuts.push_back({head, sill, p.mark->id, door.opening == "glazed"});
                    b.openings.push_back({r.mark->id,
                                          p.mark->id,
                                          side,
                                          {bounds.right, head},
                                          {bounds.right, sill},
                                          door.opening == "glazed"});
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
            const auto& hatch = r.mark->envelope->boundaries.contains(side) ? edit : choice(*p.mark, "roof");
            if (hatch.opening != "closed" && z - a > 2.4) {
                const double w =
                    std::clamp(hatch.openingSizeM > 0 ? hatch.openingSizeM : 1.55, .7, z - a - .8);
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
        // Include both profiles' stations so intersections are exact even on inclined runs.
        const double slab = slabDepth(r, side);
        auto protect = [&](const organic::Path& route) {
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
            const double lower = -2.05 - slab, upper = .55;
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
                    cuts.push_back({std::lerp(x, z, t0), std::lerp(x, z, t1), route.id});
                }
            }
        };
        for (const auto& route : site.routes) {
            protect(route.path);
        }
        for (const auto& walk : site.rockWalks) {
            protect(walk);
        }
    }
    if (vertical) {
        const bool west = side == "left";
        const double x = west ? bounds.left : bounds.right;
        const auto outer = std::ranges::minmax_element(line, {}, &WorldPoint::x);
        const double thickness = edit.thicknessM > 0 ? edit.thicknessM : .48;
        const double xLow = organic
                                ? std::min(outer.min->x, std::ranges::min(cast->second, {}, &WorldPoint::x).x)
                                : outer.min->x - (west ? 1.32 * thickness : 0.);
        const double xHigh =
            organic ? std::max(outer.max->x, std::ranges::max(cast->second, {}, &WorldPoint::x).x)
                    : outer.max->x + (west ? 0. : 1.32 * thickness);
        for (const auto& path : site.fitSurfaces) {
            // Project the entire wall footprint onto the actual route to protect sloping
            // approaches. An authored crossing takes precedence over optional glazing or closure.
            auto run = profileSpan(path.points, false, xLow - .02, xHigh + .02);
            if (run.empty()) {
                continue;
            }
            auto range = std::ranges::minmax_element(run, {}, &WorldPoint::y);
            const double head = std::max(lo, range.min->y - 2.05), sill = std::min(hi, range.max->y + .16);
            if (organic) {
                // A deck ending inside a concave wall can reach its socket without piercing
                // the wall above. Cut only if its walking corridor actually reaches this interval.
                const auto jamb = profileSpan(line, true, head, sill);
                if (jamb.empty() || (west ? std::ranges::max(jamb, {}, &WorldPoint::x).x < run.front().x
                                          : std::ranges::min(jamb, {}, &WorldPoint::x).x > run.back().x)) {
                    continue;
                }
            }
            if (sill - head >= personM && range.max->y <= hi + .32) {
                cuts.push_back({head, sill, path.id});
                b.openings.push_back({r.mark->id, path.id, side, {x, head}, {x, sill}});
            }
        }
        const bool explicitExterior =
            edit.opening == "glazed" || edit.opening == "open-window" || edit.opening == "passage";
        const bool claimedByRoom = std::ranges::any_of(cuts, [&](const auto& cut) {
            return std::ranges::any_of(rooms, [&](const auto& peer) { return peer.mark->id == cut.peer; });
        });
        if (shared.empty() && (cuts.empty() || (explicitExterior && !claimedByRoom))) {
            // Exposed grade on the approach supplies meaningful exterior access. An upper storey
            // can instead expose a side window, without promising a reachable jump.
            const double approach = x + (west ? -.65 : .65);
            const bool grade = std::ranges::any_of(site.beds, [&](const auto& bed) {
                const auto y = sampleSurface(bed.points, approach);
                return y && std::abs(*y - hi) <= .35;
            });
            const bool passage = edit.opening == "passage" || (edit.opening == "auto" && west && grade);
            const bool daylight =
                edit.opening == "auto" && !west && !grade && !b.excavation &&
                (r.mark->purpose == "workshop" || r.mark->purpose == "wing" || r.mark->purpose == "room") &&
                hi - lo >= 2.8;
            const bool window = daylight || edit.opening == "open-window" || edit.opening == "glazed";
            if ((passage || window) && hi - lo > personM + .45) {
                const double size = edit.openingSizeM > 0 ? edit.openingSizeM : (passage ? 2.13 : 1.10);
                const double sill = std::clamp(hi - (window ? 1.05 : 0.) - edit.openingOffsetM, lo + .36, hi);
                const double head = std::max(lo + .20, sill - size);
                const bool sealedByRock = std::ranges::any_of(site.rock, [&](const auto& entry) {
                    const double outside = b.excavation
                                               ? (west ? b.excavation->left - .04 : b.excavation->right + .04)
                                               : approach;
                    return stoneAt(*entry.second, {outside, head + .05}) ||
                           stoneAt(*entry.second, {outside, sill - .05});
                });
                if (!sealedByRock && sill - head >= (passage ? personM : .35)) {
                    const bool glazed = edit.opening == "glazed" || (daylight && r.mark->purpose != "wing");
                    cuts.push_back({head, sill, u"exterior", glazed});
                    b.openings.push_back({r.mark->id, u"exterior", side, {x, head}, {x, sill}, glazed});
                }
            }
        }
        // A rock reveal can serve as the actual wall of an excavated room. Keep the cut
        // footprint and the adjacent uncut stone as evidence for this replacement.
        if (b.excavation && cuts.empty()) {
            auto c = *b.excavation;
            const double station = west ? c.left - .03 : c.right + .03;
            const bool rock = std::ranges::any_of(site.rock, [&](const auto& entry) {
                return stoneAt(*entry.second, {station, lo + .18}) &&
                       stoneAt(*entry.second, {station, hi - .18}) &&
                       stoneAt(*entry.second, {station, (lo + hi) * .5});
            });
            if (rock) {
                return;
            }
        }
        if (r.mark->openness == "open" || r.mark->openness == "covered" ||
            ((r.mark->openness == "semi-enclosed" ||
              (r.mark->openness == "auto" && r.mark->purpose == "service")) &&
             side == "right" && shared.empty()) ||
            r.mark->purpose == "passage") {
            cuts.push_back({lo, hi, r.mark->id});
        }
    }
    const double thickness = edit.thicknessM > 0 ? edit.thicknessM
                             : vertical ? (partition ? .18 : std::clamp(.16 + .035 * (hi - lo), .22, .65))
                                        : slabDepth(r, side);
    for (const auto& space : site.protectedSpace) {
        const auto q = space.bounds;
        if (vertical) {
            const auto range = std::ranges::minmax_element(line, {}, &WorldPoint::x);
            if (overlaps(range.min->x - thickness * 1.32, range.max->x + thickness * 1.32, q.left, q.right)) {
                cuts.push_back({q.top - .01, q.bottom + .01, space.id});
            }
        } else {
            const auto range = std::ranges::minmax_element(line, {}, &WorldPoint::y);
            if (overlaps(range.min->y, range.max->y + thickness, q.top, q.bottom)) {
                cuts.push_back({q.left - .01, q.right + .01, space.id});
            }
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
    auto solid = [&](double end, const Id& next) {
        auto profile = profileSpan(line, vertical, cursor, end);
        if (profile.size() < 2) {
            return;
        }
        if (vertical && cursor > lo + jointM && end < hi - jointM) {
            // A remnant between two passages needs a real connection to the seated rear sheet.
            const double y = (cursor + end) * .5;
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
        auto section = profile;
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
            if (cursor == lo && exterior(true) && !r.outerFaces.contains("left")) {
                section.front().x -= .22;
            }
            if (end == hi && exterior(false) && !r.outerFaces.contains("right")) {
                section.back().x += .22;
            }
        }
        auto outline = organic ? castWallInterval(r, side, cursor, end, site)
                               : plateOutline(section, side, thickness, bounds);
        if (!organic && vertical && !partition && cursor == lo && end - cursor > 1.2 && thickness > .20 &&
            (std::abs(choice(*r.mark, side).bowM) > .05 || std::abs(choice(*r.mark, "roof").bowM) > .05)) {
            // A single cast haunch turns the head of a load-bearing wall into the roof.
            // The fillet occupies just the top of the remaining uninterrupted wall interval.
            const double height = std::min(.92, .36 * (end - lo)),
                         width = std::min(.9, .12 * (bounds.right - bounds.left));
            Ring inner;
            for (int i = 0; i <= 8; ++i) {
                double t = i / 8.;
                auto head = profileSpan(section, true, lo, lo + height * t);
                auto p = head.empty() ? section.front() : head.back();
                p.x += (side == "left" ? 1. : -1.) * width *
                       (1. - std::sqrt(std::max(0., 1. - (1. - t) * (1. - t))));
                inner.push_back(p);
            }
            for (auto p : section) {
                if (p.y > lo + height) {
                    inner.push_back(p);
                }
            }
            inner.insert(inner.end(), outline.begin() + static_cast<std::ptrdiff_t>(section.size()),
                         outline.end());
            outline = std::move(inner);
        }
        addPiece(r, side,
                 vertical ? (partition ? RoomRole::Partition : RoomRole::Bearing)
                          : (floor ? RoomRole::Floor : RoomRole::Roof),
                 {!partition, true, !vertical, true, true}, std::move(outline), vertical ? Ring{} : profile,
                 shared, last, next);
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
}
} // namespace riot::architecture::enclosure
