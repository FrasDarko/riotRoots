#include "riot/level/constructionIslands.hpp"
#include "riot/core/localSeed.hpp"
#include "riot/geometry/polygonSlabs.hpp"
#include "riot/procgen/legacyTerrain/rockSegmentation.hpp"
#include "riot/procgen/legacyTerrain/bearings.hpp"
#include "riot/procgen/legacyTerrain/profile.hpp"
#include "riot/procgen/legacyTerrain/windErosion.hpp"
#include <chrono>
#include <cmath>

namespace riot {
namespace {
using organic::Id;
using organic::Ring;
using legacyTerrain::Mesh;

std::shared_ptr<Mesh> rockFace(std::shared_ptr<const legacyTerrain::RockSurface> source,
                               const legacyTerrain::RockPart& part, const Ring* receiver, double bedrock,
                               double contourFloorM, std::uint32_t seed, const legacyTerrain::GeologicalPlan& plan,
                               std::span<const Ring> contacts) {
    const auto& rock = *source;
    auto mesh = std::make_shared<Mesh>();
    mesh->bounds = rock.bounds;
    mesh->contourFloorM = contourFloorM;
    mesh->windCarved = true;
    // Slice a stem horizontally so the paint coordinate follows the changing distance
    // between its flanks. Banks use vertical sections from roof to exposed underside.
    std::vector<Ring> rings{rock.exterior};
    rings.insert(rings.end(), rock.holes.begin(), rock.holes.end());
    std::vector<const Ring*> boundaries;
    for (auto& ring : rings) {
        if (!part.bank) {
            for (auto& p : ring) {
                std::swap(p.x, p.y);
            }
        }
        boundaries.push_back(&ring);
    }
    geometry::ringSlabs(boundaries, [&](const Ring& slab) {
        if (part.bank) {
            // Where the underside rises away from its receiver, turn the lowermost
            // rock into a recessed face. Both strips partition the original solid.
            auto rim = [&](WorldPoint roof, WorldPoint underside) {
                const double floor = receiver ? legacyTerrain::profileHeight(*receiver, underside.x) : bedrock;
                const double opening = std::max(0., floor - underside.y);
                return WorldPoint{underside.x,
                                  underside.y - std::min({.78, .48 * (underside.y - roof.y), .29 * opening})};
            };
            const auto left = rim(slab[0], slab[3]), right = rim(slab[1], slab[2]);
            mesh->strips.push_back({slab[0], slab[1], right, left, legacyTerrain::Layer::Rock});
            if (slab[3].y - left.y > 1e-7 || slab[2].y - right.y > 1e-7) {
                mesh->strips.push_back({left, right, slab[2], slab[3], legacyTerrain::Layer::Recess});
            }
        } else {
            auto point = [&](size_t i) { return WorldPoint{slab[i].y, slab[i].x}; };
            mesh->strips.push_back({point(0), point(3), point(2), point(1), legacyTerrain::Layer::Support});
        }
    });
    std::vector<const Ring*> walks;
    for (const auto& id : part.walks) {
        walks.push_back(plan.walkProfile(id));
    }
    mesh->field = std::make_shared<legacyTerrain::RockBake>(std::move(source), walks, mesh->strips, !part.bank,
                                                      seed, contacts);
    return mesh;
}
std::shared_ptr<Mesh> walkingBand(const Ring& walk, const std::vector<organic::Bounds>& spaces,
                                  const legacyTerrain::RockSurface& surface, std::uint32_t seed) {
    auto mesh = std::make_shared<Mesh>();
    mesh->bounds = {walk.front().x, walk.back().x, walk.front().y, walk.front().y};
    mesh->windCarved = true;
    for (size_t i = 1; i < walk.size(); ++i) {
        const auto a = walk[i - 1], b = walk[i];
        const double slope = std::abs((b.y - a.y) / (b.x - a.x));
        const auto steps = std::clamp(int(std::ceil((b.x - a.x) / .42)), 1, 2048);
        for (int j = i == 1 ? 0 : 1; j <= steps; ++j) {
            const auto t = double(j) / steps;
            WorldPoint p{std::lerp(a.x, b.x, t), std::lerp(a.y, b.y, t)};
            const double taper = std::clamp(std::min(p.x - walk.front().x, walk.back().x - p.x) / .7, 0., 1.);
            // Sediment collects in sheltered benches. Two metric scales break up its edge
            // independently of the broader rock tread, leaving bare stone between deposits.
            const auto pocket = .74 * legacyTerrain::geology::noise(p.x, 2.7, seed, 95) +
                                .26 * legacyTerrain::geology::noise(p.x, .83, seed, 96);
            const double soil = taper * legacyTerrain::geology::smooth((pocket - .32 - .24 * slope) / .33);
            const auto ledge = legacyTerrain::geology::noise(p.x, 1.25, seed, 98);
            double rear = taper * (.23 + .19 * ledge + .12 * soil) / (1. + slope);
            double front = taper * (.13 + .13 * ledge + .07 * soil);
            // The front lip fits within the first solid interval beneath the contact.
            auto limit = [&](const Ring& ring) {
                auto prev = ring.back();
                for (auto q : ring) {
                    if ((prev.x <= p.x && p.x < q.x) || (q.x <= p.x && p.x < prev.x)) {
                        const double depth = geometry::interpolate({prev, q}, p.x) - p.y;
                        if (depth > 1e-7) {
                            front = std::min(front, .45 * depth);
                        }
                    }
                    prev = q;
                }
            };
            limit(surface.exterior);
            for (const auto& hole : surface.holes) {
                limit(hole);
            }
            for (const auto& box : spaces) {
                // Include the adjacent sampling interval to protect interpolated strips as well.
                if (p.x >= box.left - (b.x - a.x) / steps && p.x <= box.right + (b.x - a.x) / steps) {
                    if (box.top <= p.y) {
                        rear = std::min(rear, std::max(0., p.y - box.bottom));
                    }
                    if (box.bottom >= p.y) {
                        front = std::min(front, std::max(0., box.top - p.y));
                    }
                }
            }
            mesh->surface.push_back({p, rear, front, soil});
            mesh->bounds.top = std::min(mesh->bounds.top, p.y - rear);
            mesh->bounds.bottom = std::max(mesh->bounds.bottom, p.y + front);
        }
    }
    return mesh;
}
} // namespace
UpdateStats ConstructionIslands::update(const LevelDocument& doc) {
    doc.validate();
    const auto geological = [&](const auto& p) {
        return doc.generatorFor(p.id) == SurfaceGenerator::Geological;
    };
    if (std::ranges::none_of(doc.authored.paths, geological)) {
        auto stats = updateIndustrial(doc, {});
        natural = {};
        sections.clear();
        return stats;
    }
    const auto planningStart = std::chrono::steady_clock::now();
    auto land = doc, industry = doc;
    std::erase_if(land.authored.paths, [&](const auto& p) { return !geological(p); });
    std::erase_if(industry.authored.paths, geological);
    for (const auto& path : land.authored.paths) {
        industry.settings.erase(path.id);
    }
    auto next = natural;
    auto changed = next.update(land);
    changed += next.excavateRooms(doc);
    decltype(sections) painted;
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
    // Both paint recipes receive exactly the same surveyed polyline. Split at each sky opening
    // so the floor of an arch retains its exposed walking surface between the two bearings.
    std::map<Id, Id> walkOwners;
    for (const auto& part : next.parts()) {
        for (const auto& walk : part.walks) {
            walkOwners.emplace(walk, part.id);
        }
    }
    for (const auto& child : next.parts()) {
        if (child.onWorldBedrock) {
            continue;
        }
        const auto& parent = walkOwners.at(child.receiver);
        const auto bounds = next.surfaces().at(parent)->bounds;
        // Keep the previous conservative tread clearance underneath the entire upper mass.
        painted[parent].clearances.push_back(
            {child.leftRootX, child.rightRootX, bounds.top - 1, bounds.bottom});
        const auto& line = *next.walkProfile(child.receiver);
        auto bearing = [&](double left, double right) {
            if (right <= left) {
                return;
            }
            Ring contact{{left, legacyTerrain::profileHeight(line, left)}};
            for (const auto p : legacyTerrain::detail::interval(line, left, right)) {
                if (p.x > left && p.x < right) {
                    contact.push_back(p);
                }
            }
            contact.push_back({right, legacyTerrain::profileHeight(line, right)});
            painted[child.id].contacts.push_back(contact);
            painted[parent].contacts.push_back(std::move(contact));
        };
        double left = child.leftRootX;
        for (const auto& mouth : child.mouths) {
            bearing(left, mouth.leftX);
            left = mouth.rightX;
        }
        bearing(left, child.rightRootX);
    }
    for (const auto& part : next.parts()) {
        auto& entry = painted[part.id];
        entry.source = next.surfaces().at(part.id);
        const auto bounds = entry.source->bounds;
        auto clearance = [&](organic::Bounds b) {
            if (b.right >= bounds.left - 1 && b.left <= bounds.right + 1 && b.bottom >= bounds.top - 1 &&
                b.top <= bounds.bottom + 1) {
                entry.clearances.push_back(b);
            }
        };
        for (const auto& r : doc.authored.reservations) {
            clearance(r.bounds);
        }
        for (const auto& r : doc.regions) {
            if (r.layer == "gameplay") {
                clearance(r.bounds);
            }
        }
        // Use the highest receiver point under the face, including interpolated end stations.
        // This conservative horizontal guard also protects an inclined foot crossing several strips.
        const Ring* receiver = part.onWorldBedrock ? nullptr : next.walkProfile(part.receiver);
        double floor = doc.bedrockY;
        if (receiver) {
            floor = std::min(legacyTerrain::profileHeight(*receiver, bounds.left),
                             legacyTerrain::profileHeight(*receiver, bounds.right));
            const auto first = std::ranges::lower_bound(*receiver, bounds.left, {}, &WorldPoint::x);
            for (auto it = first; it != receiver->end() && it->x < bounds.right; ++it) {
                floor = std::min(floor, it->y);
            }
        }
        const double contourFloorM = floor - bounds.top;
        // Shape changes invalidate the face and tread. Nearby clearance changes affect only the tread.
        const auto old = sections.find(part.id);
        const bool sameFace = old != sections.end() && old->second.source == entry.source &&
                              old->second.contacts == entry.contacts &&
                              old->second.layers.front()->contourFloorM == contourFloorM;
        if (sameFace && old->second.clearances == entry.clearances) {
            entry.layers = old->second.layers;
        } else {
            const auto seed = part.seed.value_or(doc.authored.seed);
            if (sameFace) {
                // A clearance-only edit clips the tread. The solid face and every fracture retain identity.
                entry.layers.push_back(old->second.layers.front());
            } else {
                entry.layers.push_back(rockFace(entry.source, part, receiver, doc.bedrockY, contourFloorM,
                                                part.spatialVariation ? seed : localSeed(seed, {part.id}),
                                                next, entry.contacts));
            }
            for (size_t i = 0; i < part.walks.size(); ++i) {
                const auto& id = part.walks[i];
                entry.layers.push_back(walkingBand(*next.walkProfile(id), entry.clearances, *entry.source,
                                                   part.spatialVariation ? localSeed(seed, {std::int64_t(i)})
                                                                         : localSeed(seed, {id})));
            }
        }
        // Only published walking faces can receive a casting. Sample in the route's own
        // coordinate frame and restrict sockets to the lateral reach of industrial work.
        for (const auto& id : part.walks) {
            const auto& line = *next.walkProfile(id);
            auto seats = [&](double left, double right) {
                const double width = line.back().x - line.front().x;
                const int count = std::max(1, int(std::floor(width / 3.)));
                const double pitch = width / count;
                const double start = line.front().x + .5 * pitch;
                for (int k =
                         std::max(0, int(std::clamp(std::ceil((left - start) / pitch), 0., double(count))));
                     k < count && start + k * pitch <= right; ++k) {
                    const double x = start + k * pitch;
                    const auto key = compositeId({u"rock-seat", id, std::int64_t(k)});
                    if (used.insert(key).second) {
                        industry.authored.anchors.push_back({key, {x, legacyTerrain::profileHeight(line, x)}});
                    }
                }
            };
            for (const auto& p : industry.authored.paths) {
                seats(p.points.front().x - 5, p.points.back().x + 5);
            }
            for (const auto& r : industry.regions) {
                seats(r.bounds.left, r.bounds.right);
            }
        }
    }
    const auto geologyMs =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - planningStart).count();
    auto stats = updateIndustrial(industry, next);
    stats.generationMs += geologyMs;
    stats.generated += changed;
    stats.reused += next.surfaces().size() - std::min(changed, next.surfaces().size());
    natural = std::move(next);
    sections = std::move(painted);
    return stats;
}
} // namespace riot
