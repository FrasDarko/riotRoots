#include "prkos/level/constructionIslands.hpp"
#include "faceSockets.hpp"
#include "prkos/core/localSeed.hpp"
#include "prkos/geometry/polygonChecks.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <nlohmann/json.hpp>
#include <stdexcept>
namespace prkos {
namespace {
using namespace organic;
using Clock = std::chrono::steady_clock;
double milliseconds(Clock::time_point start) {
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}
const SurfaceSettings& settingsFor(const LevelDocument& document, const Id& id) {
    static const SurfaceSettings defaults{};
    auto it = document.settings.find(id);
    return it == document.settings.end() ? defaults : it->second;
}
bool outsideProfileBudget(const Ring& points) {
    const auto [low, high] =
        std::minmax_element(points.begin(), points.end(), [](auto a, auto b) { return a.y < b.y; });
    return points.size() > 256 || points.back().x - points.front().x > 100 || high->y - low->y > 100;
}
} // namespace
organic::Ring roundedSurface(const organic::Ring& authored, double radius) {
    if (radius == 0 || authored.size() < 3 || outsideProfileBudget(authored)) {
        return authored;
    }
    const auto points = mergeCollinear(authored);
    Ring result{points.front()};
    auto add = [&](WorldPoint q) {
        if (q.x > result.back().x) {
            result.push_back(q);
        }
    };
    // Equal horizontal trims make x(t) linear. Choose chord count for at most 8 mm vertical error.
    for (size_t i = 1; i + 1 < points.size(); ++i) {
        const auto a = points[i - 1], v = points[i], b = points[i + 1];
        const double r = std::min({radius, (v.x - a.x) / 2, (b.x - v.x) / 2});
        const double y0 = v.y - r * (v.y - a.y) / (v.x - a.x), y2 = v.y + r * (b.y - v.y) / (b.x - v.x);
        add({v.x - r, y0});
        const int count = std::max(2, int(std::ceil(std::sqrt(std::abs(y0 - 2 * v.y + y2) / (4 * .008)))));
        for (int j = 1; j <= count; ++j) {
            double t = double(j) / count, u = 1 - t;
            add({v.x + (2 * t - 1) * r, u * u * y0 + 2 * u * t * v.y + t * t * y2});
        }
    }
    add(points.back());
    return result;
}
std::vector<FoundationBed> confirmedBeds(const LevelDocument& doc) {
    // The reference survey sorts confirmed beds by UTF-16 owner before assigning candidate order.
    auto beds = doc.beds;
    std::set<Id> surveyed;
    auto append = [&](const SurveyedSolid& solid) {
        const auto b = solid.bounds;
        beds.push_back({solid.id, b.left, b.right, b.top, b.bottom - b.top});
        surveyed.insert(solid.id);
    };
    for (const auto& solid : doc.surveyedSolids()) {
        if (solid.geological) {
            append(solid);
        }
    }
    // A surveyed slab or barrier requires support beneath its centre, possibly on two already rooted
    // faces. Resolve stacked slabs to closure, independent of their declaration order.
    bool changed = true;
    while (changed) {
        changed = false;
        for (const auto& solid : doc.surveyedSolids()) {
            if (surveyed.contains(solid.id)) {
                continue;
            }
            const auto b = solid.bounds;
            const double center = (b.left + b.right) / 2;
            bool left = false, right = false;
            for (const auto& face : beds) {
                if (std::abs(b.bottom - face.top) >= .025 || b.right <= face.left || b.left >= face.right) {
                    continue;
                }
                left |= face.left <= center;
                right |= face.right >= center;
            }
            if (left && right) {
                append(solid);
                changed = true;
            }
        }
    }
    std::sort(beds.begin(), beds.end(), [](const auto& a, const auto& b) { return a.id < b.id; });
    return beds;
}
namespace {
struct Group {
    double left, right;
    bool rear;
    std::vector<size_t> members;
};
std::vector<Group> groupsFor(const LevelDocument& document) {
    std::vector<Group> strokes;
    for (size_t i = 0; i < document.authored.paths.size(); ++i) {
        const auto& path = document.authored.paths[i];
        // The reference uses 8 m per side, covering a 5 m candidate reach and the splayed casting.
        strokes.push_back(
            {path.points.front().x - 8, path.points.back().x + 8, settingsFor(document, path.id).rear, {i}});
    }
    std::sort(strokes.begin(), strokes.end(), [](const Group& a, const Group& b) {
        return std::tie(a.rear, a.left) < std::tie(b.rear, b.left);
    });
    std::vector<Group> groups;
    for (auto& stroke : strokes) {
        if (groups.empty() || stroke.rear != groups.back().rear || stroke.left > groups.back().right) {
            groups.push_back(std::move(stroke));
        } else {
            auto& last = groups.back();
            last.right = std::max(last.right, stroke.right);
            last.members.push_back(stroke.members.front());
        }
    }
    return groups;
}
void addBedMounts(const FoundationBed& bed, std::span<const std::pair<double, double>> spans,
                  std::set<Id>& used, std::vector<Mount>& mounts) {
    // Only authored bearing beds qualify. Sample their stable lattice where a deck could use a mount.
    const double width = bed.right - bed.left;
    if (width < 5) {
        return;
    }
    const int count = int(std::ceil((width - 5) / 8)) + 1;
    const double step = count == 1 ? 1 : (width - 5) / (count - 1),
                 start = count == 1 ? (bed.left + bed.right) / 2 : bed.left + 2.5;
    for (const auto& [left, right] : spans) {
        // Clamp in binary64 before converting the index: a bed just over 5 m wide can have a tiny step.
        const int first = int(std::clamp(std::ceil((left - start) / step), 0., double(count)));
        const int last =
            int(std::clamp(std::floor((right - start) / step), -1., double(std::min(count - 1, first + 80))));
        for (int i = first; i <= last; ++i) {
            const auto id = compositeId({u"dosjed", bed.id, std::int64_t(i)});
            if (used.insert(id).second) {
                mounts.push_back({id, {start + i * step, bed.top}});
            }
        }
    }
}
std::vector<Mount> physicalMounts(const LevelDocument& doc, bool includeRegions = false) {
    auto mounts = doc.authored.anchors;
    mounts.insert(mounts.end(), doc.moduleMounts().begin(), doc.moduleMounts().end());
    if (doc.beds.empty() && doc.surveyedSolids().empty()) {
        return mounts;
    }

    // A serialized owner anywhere in the level can already occupy a proposed station ID.
    // Derive the site lattice once in reference traversal order, then filter it by island reach.
    std::set<Id> used;
    for (const auto& m : mounts) {
        used.insert(m.id);
    }
    for (const auto& path : doc.authored.paths) {
        used.insert(path.id);
    }
    for (const auto& reservation : doc.authored.reservations) {
        used.insert(reservation.id);
    }
    const auto beds = confirmedBeds(doc);
    std::vector<std::pair<double, double>> spans;
    for (const auto& path : doc.authored.paths) {
        if (path.points.back().x - path.points.front().x <= 100) {
            spans.emplace_back(path.points.front().x - 5, path.points.back().x + 5);
        }
    }
    if (includeRegions) {
        for (const auto& region : doc.regions) {
            spans.emplace_back(region.bounds.left - .5, region.bounds.right + .5);
        }
    }
    for (const auto& bed : beds) {
        addBedMounts(bed, spans, used, mounts);
    }
    return mounts;
}
// Encode explicit rerolls in stable UTF-16 owner order, across all paths influencing this component.
std::uint32_t assemblySeed(const LevelDocument& doc, const std::vector<Id>& paths) {
    std::map<Id, std::uint32_t> overrides;
    for (const auto& id : paths) {
        const auto& settings = settingsFor(doc, id);
        auto seed = settings.variant;
        if (!seed && settings.seed &&
            *settings.seed != localSeed(doc.authored.seed, {id, u"terrain"}) % 1000000) {
            seed = settings.seed;
        }
        if (seed) {
            overrides.emplace(id, *seed);
        }
    }
    if (overrides.empty()) {
        return doc.authored.seed;
    }
    Id key = u"[";
    for (const auto& [id, seed] : overrides) {
        if (key.size() > 1) {
            key += u',';
        }
        key += compositeId({id, std::int64_t(seed)});
    }
    key += u']';
    return localSeed(doc.authored.seed, {key});
}
ConstructionIslands::Assembly dependencies(const LevelDocument& doc, Group& group,
                                           std::span<const Mount> mounts) {
    ConstructionIslands::Assembly entry;
    auto& input = entry.input;
    std::vector<Id> seedOwners;
    std::sort(group.members.begin(), group.members.end());
    for (auto index : group.members) {
        const auto& path = doc.authored.paths[index];
        const auto& settings = settingsFor(doc, path.id);
        input.paths.push_back({path.id, roundedSurface(path.points, settings.roundingM)});
        if (settings.columnsOnly) {
            entry.columnsOnly.insert(path.id);
        }
        if (!settings.requiredAnchor.empty()) {
            entry.required[path.id] = settings.requiredAnchor;
        }
        seedOwners.push_back(path.id);
    }
    input.seed = assemblySeed(doc, seedOwners);
    auto accept = [&](const Mount& mount) {
        if (mount.position.x < group.left || mount.position.x > group.right) {
            return;
        }
        if (std::any_of(input.paths.begin(), input.paths.end(), [&](const auto& path) {
                return mount.position.x >= path.points.front().x - 5 &&
                       mount.position.x <= path.points.back().x + 5;
            })) {
            input.anchors.push_back(mount);
        }
    };
    for (const auto& mount : mounts) {
        accept(mount);
    }
    for (const auto& r : doc.authored.reservations) {
        auto layer = doc.reservationLayers.find(r.id);
        if (layer != doc.reservationLayers.end() && layer->second != "gameplay" &&
            !(group.rear && (layer->second == "background" || layer->second == "background-architecture"))) {
            continue;
        }
        if (r.bounds.right >= group.left && r.bounds.left <= group.right) {
            input.reservations.push_back(r);
        }
    }
    return entry;
}
// How deep the broad foot of a column may sink into uneven ground: the highest ground under the
// foot, measured from the sole, plus the 3 cm seating tolerance. A foot that would have to sink
// more than a metre does not fit there.
double footing(const SolidRegion& solid, const Part& trunk) {
    constexpr double deepestM = 1.;
    const double sole = trunk.guide.front().y;
    double left = INFINITY, right = -INFINITY;
    for (const auto p : trunk.outline) {
        if (p.y >= sole - deepestM) {
            left = std::min(left, p.x);
            right = std::max(right, p.x);
        }
    }
    double rise = 0.;
    for (int i = 0; i <= 16 && left <= right; ++i) {
        const double x = std::lerp(left, right, i / 16.);
        if (solid.contains({x, sole - deepestM})) {
            return deepestM;
        }
        if (const auto top = geometry::groundBelow(solid, x, sole - deepestM); top && *top < sole) {
            rise = std::max(rise, sole - *top);
        }
    }
    return std::min(deepestM, rise + .03);
}
Structure build(const ConstructionIslands::Assembly& entry, UpdateStats& stats) {
    auto input = entry.input;
    std::map<Id, std::string> drafts;
    const bool over = input.paths.size() > 80 || input.reservations.size() > 80 || input.anchors.size() > 80;
    // Rounding may produce a profile outside the protected generator budget. Keep its authored intent.
    std::erase_if(input.paths, [&](const Path& path) {
        if (over) {
            drafts[path.id] = "organic-budget";
            return true;
        }
        if (outsideProfileBudget(path.points) ||
            std::adjacent_find(path.points.begin(), path.points.end(), [](auto a, auto b) {
                return b.x - a.x < minimumPointSpacingM;
            }) != path.points.end()) {
            drafts[path.id] = "organic-range";
            return true;
        }
        return false;
    });
    if (over) {
        input.anchors.clear();
        input.reservations.clear();
    }
    std::erase_if(input.sockets, [&](const auto& socket) {
        if (entry.columnsOnly.contains(socket.path) || entry.withdrawn.contains(socket.root.id)) {
            return true;
        }
        const auto pin = entry.required.find(socket.path);
        if (pin == entry.required.end() || pin->second == socket.root.id) {
            return false;
        }
        // Pin one end while allowing a necessary receiver at the opposite end of a wide deck.
        const auto target = std::ranges::find_if(entry.input.sockets, [&](const auto& s) {
            return s.path == socket.path && s.root.id == pin->second;
        });
        return target == entry.input.sockets.end() || target->inward == socket.inward;
    });
    Structure world;
    for (;;) {
        std::erase_if(input.sockets, [&](const auto& socket) {
            return std::ranges::find(input.paths, socket.path, &Path::id) == input.paths.end();
        });
        Timings times;
        world = generate(input, &times);
        stats.unionMs += times.unionMs;
        // Removing a path that misses a pinned bearing can change the remaining choices. Retry to closure.
        bool retry = false;
        for (const auto& d : world.decisions) {
            auto pin = entry.required.find(d.pathId);
            if (pin != entry.required.end() &&
                std::find(d.anchors.begin(), d.anchors.end(), pin->second) == d.anchors.end()) {
                drafts[d.pathId] = "missing-anchor";
                retry = true;
            }
        }
        // The foot of a physical column may be set into the ground it stands on (see footing).
        // Any other collision invalidates the owning walk(s), including all users of a shared trunk.
        // Re-plan the other walks so an obstructed neighbour cannot remove valid structures.
        std::set<Id> obstructedMounts, obstructedSockets;
        for (const auto& solid : entry.nearbyGround) {
            for (const auto& part : world.parts) {
                organic::Path boundary{part.id, part.outline};
                if (boundary.points.empty()) {
                    continue;
                }
                if (part.kind == "trunk") {
                    const double seat = part.guide.front().y - footing(*solid, part);
                    for (auto& point : boundary.points) {
                        point.y = std::min(point.y, seat);
                    }
                }
                // Exclude only the socket lip of this particular casting from the ground collision
                // test. Clip the polygon to the deck side of the face. Other parts and solids
                // still receive the complete obstruction test, including the remote deck end.
                for (const auto& socket : input.sockets) {
                    const auto selected = std::ranges::find_if(world.decisions, [&](const auto& d) {
                        return d.pathId == socket.path &&
                               std::ranges::find(d.anchors, socket.root.id) != d.anchors.end();
                    });
                    if (selected == world.decisions.end() ||
                        (part.id != compositeId({socket.path, socket.root.id,
                                                 socket.inward > 0 ? u"right" : u"left"}) &&
                         part.id != u"deck/" + socket.path)) {
                        continue;
                    }
                    if (!solid->contains(socket.root.position)) {
                        continue;
                    }
                    const double x = socket.root.position.x + socket.inward * .26;
                    organic::Ring clipped;
                    auto a = boundary.points.back();
                    for (auto b : boundary.points) {
                        const bool inA = (a.x - x) * socket.inward >= 0, inB = (b.x - x) * socket.inward >= 0;
                        if (inA != inB) {
                            clipped.push_back({x, std::lerp(a.y, b.y, (x - a.x) / (b.x - a.x))});
                        }
                        if (inB) {
                            clipped.push_back(b);
                        }
                        a = b;
                    }
                    boundary.points = std::move(clipped);
                    if (boundary.points.empty()) {
                        break;
                    }
                }
                if (boundary.points.empty()) {
                    continue;
                }
                boundary.points.push_back(boundary.points.front());
                if (!geometry::blocksWalk(*solid, boundary) &&
                    !insidePolygon(solid->exterior.front(), boundary.points)) {
                    continue;
                }
                if (part.kind == "trunk") {
                    // A deck can often use another seat on the same outcrop. Remove the
                    // obstructed candidate from this trial only; the source mount survives.
                    const auto mount = std::ranges::find_if(
                        input.anchors, [&](const auto& m) { return part.id == u"trunk/" + m.id; });
                    if (mount != input.anchors.end()) {
                        obstructedMounts.insert(mount->id);
                        retry = true;
                        continue;
                    }
                }
                for (const auto& decision : world.decisions) {
                    const bool owns = part.id == u"deck/" + decision.pathId ||
                                      std::ranges::any_of(decision.anchors, [&](const auto& anchor) {
                                          return part.id == u"trunk/" + anchor ||
                                                 part.id == compositeId({decision.pathId, anchor, u"left"}) ||
                                                 part.id == compositeId({decision.pathId, anchor, u"right"});
                                      });
                    if (owns) {
                        bool lateral = false;
                        for (const auto& socket : input.sockets) {
                            if (socket.path == decision.pathId &&
                                std::ranges::find(decision.anchors, socket.root.id) !=
                                    decision.anchors.end()) {
                                obstructedSockets.insert(socket.root.id);
                                lateral = true;
                            }
                        }
                        if (!lateral) {
                            drafts[decision.pathId] = "ground-obstruction";
                        }
                        retry = true;
                    }
                }
            }
        }
        std::erase_if(input.anchors, [&](const auto& m) { return obstructedMounts.contains(m.id); });
        std::erase_if(input.sockets,
                      [&](const auto& socket) { return obstructedSockets.contains(socket.root.id); });
        if (!retry) {
            break;
        }
        std::erase_if(input.paths, [&](const auto& p) { return drafts.contains(p.id); });
    }
    for (const auto& path : entry.input.paths) {
        if (drafts.contains(path.id)) {
            world.gameplay.push_back(path);
            world.decisions.push_back({path.id, drafts.at(path.id), {}});
        }
    }
    return world;
}
// The same protected interval excludes architectural sections and side-mounted castings.
std::optional<Bounds> regionClearance(const architecture::Region& space) {
    auto requests = [&](std::string_view key) {
        return space.purpose == key || std::ranges::find(space.constraints, key) != space.constraints.end();
    };
    if (!(requests("keep-empty") || requests("route") || requests("mechanism") || requests("keep-open"))) {
        return {};
    }
    auto bounds = space.bounds;
    if (requests("keep-open")) {
        bounds.top = std::min(bounds.top, -1e6);
    }
    return bounds;
}
// Spatially independent room footprints retain separate immutable plans. Include overlapping
// depth planes because a window can look into another built room. Selection and camera never enter a key.
auto organizeSites(const LevelDocument& doc, const std::map<Id, ConstructionIslands::Assembly>& structures,
                   const std::map<Id, architecture::Assembly>& previous, architecture::Timings& timings,
                   const GroundSurvey& ground, const std::map<Id, architecture::Cavity>& dug,
                   bool independent = false) {
    std::map<Id, architecture::Assembly> result;
    if (!doc.hasArchitecture() || doc.regions.empty()) {
        return result;
    }
    std::map<Id, const architecture::Assembly*> previousOwner;
    for (const auto& [key, prior] : previous) {
        for (const auto& region : prior.input.regions) {
            previousOwner.emplace(region.id, &prior);
        }
    }
    const auto mounts = physicalMounts(doc, true);
    // A long supported passage can couple two disjoint envelopes. Sweep both room and front
    // route intervals, while keeping primary generation keyed exclusively by its structural inputs.
    struct Interval {
        double left, right;
        const architecture::Region* region;
    };
    std::vector<Interval> intervals;
    for (const auto& r : doc.regions) {
        // A cast wall can grow beyond its spatial mark. Include its maximum reach in the site key
        // so nearby routes, ground and other rooms invalidate it. Conventional marks use fitting tolerance.
        const double margin = r.envelope && r.envelope->organicContours ? architecture::organicReachM
                              : r.snap                                  ? .5
                                                                        : .025;
        intervals.push_back({r.bounds.left - margin, r.bounds.right + margin, &r});
    }
    for (const auto& path : doc.authored.paths) {
        if (!settingsFor(doc, path.id).rear) {
            intervals.push_back({path.points.front().x, path.points.back().x, nullptr});
        }
    }
    std::stable_sort(intervals.begin(), intervals.end(),
                     [](const auto& a, const auto& b) { return a.left < b.left; });
    for (size_t first = 0; first < intervals.size();) {
        size_t end = first + 1;
        const double left = intervals[first].left;
        double right = intervals[first].right;
        while (end < intervals.size() && intervals[end].left <= right) {
            right = std::max(right, intervals[end].right);
            ++end;
        }
        architecture::Site site;
        for (auto i = first; i < end; ++i) {
            if (intervals[i].region) {
                site.regions.push_back(*intervals[i].region);
            }
        }
        first = end;
        if (site.regions.empty()) {
            continue;
        }
        if (independent) {
            if (std::ranges::none_of(site.regions,
                                     [](const auto& region) { return region.envelope.has_value(); })) {
                continue;
            }
            // Survey neutral bearing cores. Cast returns add material only after a route has
            // selected its seat, so a style edit cannot move a candidate or rebuild a cantilever.
            for (auto& region : site.regions) {
                if (region.envelope) {
                    region.envelope->organicContours = false;
                    region.envelope->organicStrength = 1.;
                }
            }
            // Preserve every authored crossing while excluding decks as possible room foundations.
            // A face from this pass can never owe its grounding to the platform it is carrying.
            for (const auto& path : doc.authored.paths) {
                if (!settingsFor(doc, path.id).rear && path.points.back().x >= left &&
                    path.points.front().x <= right) {
                    site.fitSurfaces.push_back(
                        {path.id, roundedSurface(path.points, settingsFor(doc, path.id).roundingM)});
                }
            }
        }
        std::vector<Id> seedOwners;
        std::set<Id> owners;
        for (const auto& r : site.regions) {
            owners.insert(r.id);
        }
        for (const auto& m : mounts) {
            if (m.position.x >= left && m.position.x <= right) {
                site.mounts.push_back(m);
            }
        }
        for (const auto& [id, a] : structures) {
            if (settingsFor(doc, id).rear) {
                continue;
            }
            for (const auto& p : a.world->gameplay) {
                if (p.points.back().x < left || p.points.front().x > right) {
                    continue;
                }
                seedOwners.push_back(p.id);
                if (std::any_of(site.regions.begin(), site.regions.end(),
                                [](const auto& r) { return r.snap || r.envelope.has_value(); })) {
                    site.fitSurfaces.push_back(p);
                }
                auto d = std::find_if(a.world->decisions.begin(), a.world->decisions.end(),
                                      [&](const auto& v) { return v.pathId == p.id; });
                if (d != a.world->decisions.end() && d->rejection.empty()) {
                    const bool carried = std::ranges::any_of(a.input.sockets, [&](const auto& socket) {
                        return socket.path == p.id && !ground.solids.contains(socket.owner) &&
                               std::ranges::find(d->anchors, socket.root.id) != d->anchors.end();
                    });
                    site.routes.push_back({p, d->anchors, carried});
                }
            }
        }
        if (std::ranges::any_of(site.regions, [](const auto& r) { return r.envelope.has_value(); })) {
            for (const auto& bed : confirmedBeds(doc)) {
                if (bed.right >= left && bed.left <= right) {
                    site.footings.emplace(bed.id,
                                          organic::Bounds{bed.left, bed.right, bed.top, bed.top + bed.depth});
                    site.beds.push_back({bed.id, {{bed.left, bed.top}, {bed.right, bed.top}}});
                }
            }
            // Rooms look at the ground just outside their walls, where their doorways open (the walls
            // and the approach to them reach up to about 1.2 m past the room).
            constexpr double approachM = 1.5;
            for (const auto& [id, solid] : ground.solids) {
                if (solid->bounds.right >= left - approachM && solid->bounds.left <= right + approachM) {
                    site.ground.emplace(id, solid);
                }
            }
            for (const auto& region : site.regions) {
                if (const auto cut = dug.find(region.id); cut != dug.end()) {
                    site.excavations.insert(*cut);
                }
            }
            for (const auto& walk : ground.walks) {
                if (walk.points.back().x >= left - approachM && walk.points.front().x <= right + approachM) {
                    site.groundWalks.push_back(walk);
                    site.beds.push_back(walk);
                }
            }
            for (const auto& space : doc.regions) {
                if (space.bounds.right < left || space.bounds.left > right || space.layer == "foreground") {
                    continue;
                }
                if (const auto clearance = regionClearance(space)) {
                    auto bounds = *clearance;
                    if (space.layer.starts_with("background")) {
                        site.barriers.push_back({space.id, bounds});
                    } else {
                        site.protectedSpace.push_back({space.id, bounds});
                    }
                }
            }
            for (const auto& reservation : doc.authored.reservations) {
                if (reservation.bounds.right >= left && reservation.bounds.left <= right &&
                    (!doc.reservationLayers.contains(reservation.id) ||
                     !doc.reservationLayers.at(reservation.id).starts_with("background"))) {
                    site.protectedSpace.push_back(reservation);
                }
            }
        }
        site.seed = assemblySeed(doc, seedOwners);
        site.levelSeed = doc.authored.seed;
        for (const auto& r : doc.authored.reservations) {
            auto layer = doc.reservationLayers.find(r.id);
            if (layer != doc.reservationLayers.end() && layer->second.starts_with("background") &&
                r.bounds.right >= left && r.bounds.left <= right) {
                site.barriers.push_back(r);
            }
        }
        auto collect = [&](const auto& records, auto& destination) {
            for (const auto& [key, role] : records) {
                const nlohmann::json field = nlohmann::json::parse(idText(key), nullptr, false);
                if (!field.is_array() || field.empty() || !field[0].is_string()) {
                    continue;
                }
                auto host = nlohmann::json::parse(field[0].get<std::string>(), nullptr, false);
                if (host.is_array() && !host.empty() && host[0].is_string() &&
                    std::any_of(owners.begin(), owners.end(),
                                [&](const Id& id) { return host[0] == idText(id); })) {
                    destination.emplace(key, role);
                }
            }
        };
        collect(doc.fieldCorrections, site.fields);
        collect(doc.fieldChoices, site.choices);
        const Id id = *owners.begin();
        auto old = previous.find(id);
        if (old != previous.end() && old->second.input == site) {
            result.emplace(id, old->second);
            ++timings.reused;
        } else {
            // The sweep key is the smallest surviving ID. Inserting a room or splitting a
            // site can change that key while every roof and physical boundary still has its owner.
            std::vector<const architecture::Assembly*> sources;
            for (const auto& owner : owners) {
                auto prior = previousOwner.find(owner);
                if (prior != previousOwner.end() &&
                    std::ranges::find(sources, prior->second) == sources.end()) {
                    sources.push_back(prior->second);
                }
            }
            const auto* reuse = sources.empty() ? nullptr : sources.front();
            architecture::Assembly merged;
            if (sources.size() > 1) {
                // Only a real site merge needs a combined history. The exact-input checks in organize
                // still decide whether each cached frame or mesh fits the new support relationships.
                auto plan = std::make_shared<architecture::Plan>();
                for (const auto* source : sources) {
                    for (const auto& building : source->plan->buildings) {
                        if (owners.contains(building.owner)) {
                            plan->buildings.push_back(building);
                        }
                    }
                    merged.roofs.insert(merged.roofs.end(), source->roofs.begin(), source->roofs.end());
                }
                merged.plan = std::move(plan);
                reuse = &merged;
            }
            result.emplace(id, architecture::organize(std::move(site), reuse, timings));
            ++timings.generated;
        }
    }
    return result;
}
// Columns stand on the first solid ground straight below a deck or a room floor, walkable or not:
// the designer never has to place a mount on terrain. The probes lie on a fixed world lattice, so
// the seats of one deck keep their identity while ground elsewhere changes.
constexpr double seatPitchM = 2.;
std::vector<Mount> groundSeats(const LevelDocument& doc, const GroundSurvey& ground) {
    std::set<Id> used;
    for (const auto& p : doc.authored.paths) {
        used.insert(p.id);
    }
    for (const auto& m : doc.authored.anchors) {
        used.insert(m.id);
    }
    for (const auto& r : doc.authored.reservations) {
        used.insert(r.id);
    }
    for (const auto& bed : doc.beds) {
        used.insert(bed.id);
    }
    for (const auto& region : doc.regions) {
        used.insert(region.id);
    }
    for (const auto& mount : doc.moduleMounts()) {
        used.insert(mount.id);
    }
    for (const auto& solid : doc.surveyedSolids()) {
        used.insert(solid.id);
    }
    for (const auto& mark : doc.surveyMarks()) {
        used.insert(mark.id);
    }
    std::vector<Mount> result;
    // `from(x)` is the height the probe starts at; the nearest solid below it wins.
    auto probe = [&](double left, double right, auto from) {
        for (auto k = std::int64_t(std::ceil(left / seatPitchM)); double(k) * seatPitchM <= right; ++k) {
            const double x = double(k) * seatPitchM, start = from(x);
            const Id* owner = nullptr;
            double top = INFINITY;
            for (const auto& [id, solid] : ground.solids) {
                const auto y = geometry::groundBelow(*solid, x, start);
                if (y && *y < top) {
                    top = *y;
                    owner = &id;
                }
            }
            if (!owner) {
                continue;
            }
            // Two decks above the same spot share the seat; ledges at different heights do not.
            const auto key = compositeId({u"ground-seat", *owner, k, std::int64_t(std::llround(top * 1000))});
            if (used.insert(key).second) {
                result.push_back({key, {x, top}});
            }
        }
    };
    for (const auto& p : doc.authored.paths) {
        probe(p.points.front().x - 5, p.points.back().x + 5,
              [&](double x) { return profileHeight(p.points, x); });
    }
    for (const auto& r : doc.regions) {
        probe(r.bounds.left, r.bounds.right, [&](double) { return r.bounds.bottom - .3; });
    }
    return result;
}
} // namespace
UpdateStats ConstructionIslands::update(const LevelDocument& authored, const GroundSurvey& source) {
    authored.validate();
    // Rooms drawn into the ground are dug in first: everything below sees the dug ground.
    const Excavation& dug = excavator.dig(authored, source);
    const GroundSurvey& ground = dug.ground;
    // Seats on solid ground act as confirmed mounts for this update only. They never enter the
    // authored document.
    // The passages dug for rooms in rock are generated with the authored rooms, also for this
    // update only.
    std::optional<LevelDocument> seated;
    if (!ground.solids.empty()) {
        seated = authored;
        const auto seats = groundSeats(authored, ground);
        seated->authored.anchors.insert(seated->authored.anchors.end(), seats.begin(), seats.end());
        seated->regions.insert(seated->regions.end(), dug.passages.begin(), dug.passages.end());
    }
    const LevelDocument& document = seated ? *seated : authored;
    auto start = Clock::now();
    auto groups = groupsFor(document);
    const auto mounts = physicalMounts(document);
    std::map<organic::Id, Assembly> next;
    UpdateStats stats;
    architecture::Timings surveyTimes;
    decltype(bearingSites) surveyed;
    if (!groups.empty() &&
        std::ranges::any_of(document.regions, [](const auto& r) { return r.envelope.has_value(); })) {
        surveyed = organizeSites(document, {}, bearingSites, surveyTimes, ground, dug.cuts, true);
    }
    for (auto& group : groups) {
        auto entry = dependencies(document, group, mounts);
        for (const auto& [owner, solid] : ground.solids) {
            if (solid->bounds.left <= group.right && solid->bounds.right >= group.left) {
                entry.nearbyGround.push_back(solid);
            }
        }
        const auto id = entry.input.paths.front().id;
        const auto old = entries.find(id);
        if (!group.rear && (!surveyed.empty() || !entry.nearbyGround.empty())) {
            for (const auto& [siteKey, site] : surveyed) {
                for (const auto& room : site.plan->buildings) {
                    if (room.bounds.right >= group.left && room.bounds.left <= group.right) {
                        entry.faceOwners.push_back(room.meshIdentity);
                    }
                }
            }
            for (const auto& region : document.regions) {
                if ((region.layer.empty() || region.layer == "gameplay") &&
                    region.bounds.right >= group.left && region.bounds.left <= group.right) {
                    if (auto bounds = regionClearance(region)) {
                        entry.faceClearance.push_back(*bounds);
                    }
                }
            }
            // Optical edits can replace a room plan while every physical socket is identical.
            // Skip the polygon survey unless a local wall, solid, clearance or route actually moved.
            if (old != entries.end() && old->second.input.paths == entry.input.paths &&
                old->second.input.anchors == entry.input.anchors &&
                old->second.input.reservations == entry.input.reservations &&
                old->second.faceOwners == entry.faceOwners &&
                old->second.nearbyGround == entry.nearbyGround &&
                old->second.faceClearance == entry.faceClearance) {
                entry.input.sockets = old->second.input.sockets;
                entry.faceEvidence = old->second.faceEvidence;
            } else {
                architecture::surveyFaces(entry, surveyed, ground);
            }
        }
        if (old != entries.end() && old->second.input == entry.input &&
            old->second.required == entry.required && old->second.columnsOnly == entry.columnsOnly &&
            old->second.nearbyGround == entry.nearbyGround) {
            entry.world = old->second.world;
            entry.withdrawn = old->second.withdrawn;
            ++stats.reused;
        } else {
            const auto generationStart = Clock::now();
            entry.world = std::make_shared<organic::Structure>(build(entry, stats));
            stats.generationMs += milliseconds(generationStart);
            ++stats.generated;
        }
        next.emplace(id, std::move(entry));
    }
    stats.dependencyMs = milliseconds(start) - stats.generationMs;
    auto nextSites = organizeSites(document, next, sites, stats.architecture, ground, dug.cuts);
    // A route can become a reused floor or change a cut. Recheck committed sockets on the
    // final envelope and withdraw lost contacts before publication. Each retry removes a candidate.
    auto wallIdentity = [](const auto& plans, const Id& owner) -> const int* {
        for (const auto& [key, site] : plans) {
            for (const auto& room : site.plan->buildings) {
                if (room.owner == owner) {
                    return room.meshIdentity.get();
                }
            }
        }
        return nullptr;
    };
    bool reconsider = true;
    for (;;) {
        bool retry = false;
        for (auto& [key, entry] : next) {
            bool changed = false;
            for (const auto& socket : entry.input.sockets) {
                if (ground.solids.contains(socket.owner)) {
                    continue;
                }
                if (entry.withdrawn.contains(socket.root.id)) {
                    if (reconsider &&
                        wallIdentity(sites, socket.owner) != wallIdentity(nextSites, socket.owner) &&
                        architecture::containsSocket(socket, nextSites)) {
                        entry.withdrawn.erase(socket.root.id);
                        changed = true;
                    }
                    continue;
                }
                const auto d = std::ranges::find(entry.world->decisions, socket.path, &Decision::pathId);
                if (d != entry.world->decisions.end() &&
                    std::ranges::find(d->anchors, socket.root.id) != d->anchors.end() &&
                    !architecture::containsSocket(socket, nextSites)) {
                    entry.withdrawn.insert(socket.root.id);
                    changed = true;
                }
            }
            if (changed) {
                const auto generationStart = Clock::now();
                entry.world = std::make_shared<organic::Structure>(build(entry, stats));
                stats.generationMs += milliseconds(generationStart);
                retry = true;
            }
        }
        reconsider = false;
        if (!retry) {
            break;
        }
        nextSites = organizeSites(document, next, nextSites, stats.architecture, ground, dug.cuts);
    }
    // Compare actual output identities after dependency evaluation, including vanished components.
    for (const auto& [key, entry] : next) {
        if (!entries.contains(key) || entries.at(key).world != entry.world) {
            stats.changedStructures.push_back(key);
        }
    }
    for (const auto& [key, prior] : entries) {
        if (!next.contains(key)) {
            stats.changedStructures.push_back(key);
        }
    }
    for (const auto& [key, site] : nextSites) {
        if (!sites.contains(key) || sites.at(key).plan != site.plan) {
            stats.changedSites.push_back(key);
        }
    }
    for (const auto& [key, prior] : sites) {
        if (!nextSites.contains(key)) {
            stats.changedSites.push_back(key);
        }
    }
    // Occupancy is a union across sites. One long route may pass through several independent volumes.
    std::set<Id> occupied;
    std::multimap<Id, const architecture::Entrance*> laps;
    for (const auto& [key, site] : nextSites) {
        occupied.insert(site.plan->occupiedRoutes.begin(), site.plan->occupiedRoutes.end());
        for (const auto& building : site.plan->buildings) {
            for (const auto& end : building.entrances) {
                if (!end.upperLap.empty()) {
                    laps.emplace(end.route, &end);
                }
            }
        }
    }
    std::vector<architecture::Decision> exposed;
    if (document.hasArchitecture()) {
        for (auto& [key, a] : next) {
            if (!settingsFor(document, key).rear) {
                if (!laps.empty()) {
                    // Only a confirmed, built connecting deck receives the metal splice. Reuse its
                    // visual identity through unrelated field edits without invalidating primary geometry.
                    std::vector<architecture::Entrance> finishes;
                    for (const auto& route : a.world->built) {
                        auto [first, last] = laps.equal_range(route);
                        for (auto it = first; it != last; ++it) {
                            finishes.push_back(*it->second);
                        }
                    }
                    if (!finishes.empty()) {
                        const auto old = entries.find(key);
                        if (old != entries.end() && old->second.world == a.world &&
                            old->second.landingFinishes && *old->second.landingFinishes == finishes) {
                            a.landingFinishes = old->second.landingFinishes;
                        } else {
                            a.landingFinishes =
                                std::make_shared<const decltype(finishes)>(std::move(finishes));
                        }
                    }
                }
                for (const auto& path : a.world->gameplay) {
                    if (!occupied.contains(path.id) && std::find(a.world->built.begin(), a.world->built.end(),
                                                                 path.id) != a.world->built.end()) {
                        auto [hi, lo] = std::minmax_element(path.points.begin(), path.points.end(),
                                                            [](auto p, auto q) { return p.y < q.y; });
                        exposed.push_back(
                            {path.id,
                             "open-sky",
                             {path.points.front().x, path.points.back().x, hi->y - 1.75, lo->y}});
                    }
                }
            }
        }
    }
    open.swap(exposed);
    sites.swap(nextSites);
    bearingSites.swap(surveyed);
    entries.swap(next);
    surveyedGround = ground;
    stats.generationMs -= stats.unionMs;
    return stats;
}
} // namespace prkos
