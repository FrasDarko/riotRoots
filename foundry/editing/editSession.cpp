#include "editSession.hpp"
#include "riot/core/localSeed.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <random>
#include <stdexcept>
namespace foundry {
namespace {
using Clock = std::chrono::steady_clock;
double elapsed(Clock::time_point start) {
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}
auto findSurface(riot::LevelDocument& doc, const riot::organic::Id& id) {
    auto it = std::find_if(doc.authored.paths.begin(), doc.authored.paths.end(),
                           [&](const auto& path) { return path.id == id; });
    if (it == doc.authored.paths.end()) {
        throw std::invalid_argument("Select an existing surface");
    }
    return it;
}
const riot::legacyTerrain::RockPart* formation(const riot::ConstructionIslands& cache,
                                         const riot::organic::Id& walk) {
    const auto& parts = cache.geology().parts();
    const auto it = std::ranges::find_if(
        parts, [&](const auto& part) { return std::ranges::find(part.walks, walk) != part.walks.end(); });
    return it == parts.end() ? nullptr : &*it;
}
void preserveLocks(const riot::LevelDocument& doc, const riot::ConstructionIslands& before,
                   const riot::ConstructionIslands& after) {
    for (const auto& [id, settings] : doc.settings) {
        if (!settings.formationLocked) {
            continue;
        }
        const auto* old = formation(before, id);
        const auto* next = formation(after, id);
        if (!old || !next || old->walks != next->walks || old->receiver != next->receiver ||
            before.geology().surfaces().at(old->id)->triangles !=
                after.geology().surfaces().at(next->id)->triangles) {
            throw std::invalid_argument(
                "Unlock the affected geological formation before changing its bearing or shape.");
        }
    }
}
// Geometry, contact positions and room footing must all survive the same candidate.
// A previous unresolved walk can remain editable while a different area is adjusted.
void validateMorphologyFit(const riot::ConstructionIslands& before, const riot::ConstructionIslands& after) {
    for (const auto& [id, reason] : after.geology().rejections()) {
        if (!before.geology().rejections().contains(id)) {
            throw std::invalid_argument(reason);
        }
    }
    for (const auto& [key, assembly] : before.assemblies()) {
        const auto next = after.assemblies().find(key);
        if (next != after.assemblies().end() && next->second.world == assembly.world) {
            continue;
        }
        if (next == after.assemblies().end() || assembly.world->built != next->second.world->built) {
            throw std::invalid_argument("This interpretation would change a supported industrial route.");
        }
        for (const auto& node : assembly.world->graph.nodes) {
            if (!node.anchorId.empty() && std::ranges::find(next->second.world->graph.nodes, node) ==
                                              next->second.world->graph.nodes.end()) {
                throw std::invalid_argument("This interpretation would move a physical industrial bearing.");
            }
        }
    }
    for (const auto& [key, site] : before.architectureSites()) {
        const auto next = after.architectureSites().find(key);
        for (const auto& space : site.plan->spaces) {
            if (space.conflict) {
                continue;
            }
            if (next == after.architectureSites().end() ||
                std::ranges::none_of(next->second.plan->spaces, [&](const auto& other) {
                    return !other.conflict && other.owner == space.owner &&
                           other.fittedBounds == space.fittedBounds;
                })) {
                throw std::invalid_argument("This interpretation would disturb an occupied room.");
            }
        }
    }
}
// Only materialize new relationships involving edited rooms. An existing v3 level
// can be opened or saved without adopting constraints on untouched buildings.
using Region = riot::architecture::Region;
using Id = riot::organic::Id;
const Region* roomIn(const riot::LevelDocument& doc, const Id& id) {
    auto it = std::ranges::find(doc.regions, id, &Region::id);
    return it == doc.regions.end() || !it->envelope ? nullptr : &*it;
}
auto openingChoice(const Region& room, const std::string& side) {
    const riot::architecture::BoundaryEdit automatic;
    const auto& edits = room.envelope->boundaries;
    const auto& e = edits.contains(side) ? edits.at(side) : automatic;
    return std::tuple(e.opening, e.openingSizeM, e.openingOffsetM);
}
bool openingEdited(const riot::LevelDocument& before, const Region& after, const std::string& side) {
    const auto* old = roomIn(before, after.id);
    return old && openingChoice(*old, side) != openingChoice(after, side);
}
bool rememberPassages(riot::LevelDocument& next, const riot::ConstructionIslands& geometry,
                      const std::set<Id>& changed, const riot::LevelDocument* previous) {
    bool added = false;
    for (const auto& [key, site] : geometry.architectureSites()) {
        for (const auto& building : site.plan->buildings) {
            for (const auto& opening : building.openings) {
                if (opening.window || (opening.boundary != "right" && opening.boundary != "floor") ||
                    (!changed.contains(opening.owner) && !changed.contains(opening.peer))) {
                    continue;
                }
                const auto* peer = roomIn(next, opening.peer);
                auto owner = std::ranges::find(next.regions, opening.owner, &Region::id);
                if (!peer || owner == next.regions.end() || !owner->envelope) {
                    continue;
                }
                if (previous &&
                    (openingEdited(*previous, *owner, opening.boundary) ||
                     openingEdited(*previous, *peer, opening.boundary == "right" ? "left" : "roof"))) {
                    continue;
                }
                auto& joints = owner->envelope->passages;
                if (std::ranges::none_of(joints, [&](const auto& j) {
                        return j.peer == peer->id && j.side == opening.boundary;
                    })) {
                    joints.push_back({peer->id, opening.boundary,
                                      opening.boundary == "right" ? opening.b.y - opening.a.y
                                                                  : opening.b.x - opening.a.x});
                    added = true;
                }
            }
        }
    }
    return added;
}
std::set<Id> changedRooms(const riot::LevelDocument& before, const riot::LevelDocument& next) {
    std::set<Id> changed;
    for (const auto& room : next.regions) {
        if (!room.envelope) {
            continue;
        }
        const auto* old = roomIn(before, room.id);
        if (!old || room != *old) {
            changed.insert(room.id);
        }
    }
    for (const auto& room : before.regions) {
        if (room.envelope && !roomIn(next, room.id)) {
            changed.insert(room.id);
        }
    }
    return changed;
}
void prepareRoomEdit(const riot::LevelDocument& before, riot::LevelDocument& next) {
    for (auto& room : next.regions) {
        if (!room.envelope) {
            continue;
        }
        const auto* old = roomIn(before, room.id);
        if (old) {
            room.envelope->passages = old->envelope->passages;
        }
        std::erase_if(room.envelope->passages, [&](const auto& joint) {
            const auto* peer = roomIn(next, joint.peer);
            return !peer || openingEdited(before, room, joint.side) ||
                   openingEdited(before, *peer, joint.side == "right" ? "left" : "roof");
        });
    }
}
// The first fit discovers new connections. Account for the subsequent site-only update
// that installs the measured constraints as part of the same editor transaction.
void includeRefit(riot::UpdateStats& first, const riot::UpdateStats& fit) {
    first.dependencyMs += fit.dependencyMs;
    first.generationMs += fit.generationMs;
    first.unionMs += fit.unionMs;
    first.generated += fit.generated;
    first.reused += fit.reused;
    auto& a = first.architecture;
    const auto& b = fit.architecture;
    a.generated += b.generated;
    a.reused += b.reused;
    a.framesBuilt += b.framesBuilt;
    a.framesReused += b.framesReused;
    a.spatialMs += b.spatialMs;
    a.organizationMs += b.organizationMs;
    a.boundaryMs += b.boundaryMs;
    a.attachmentMs += b.attachmentMs;
    a.frameMs += b.frameMs;
    a.infillMs += b.infillMs;
    for (auto pair : {std::pair{&first.changedStructures, &fit.changedStructures},
                      std::pair{&first.changedSites, &fit.changedSites}}) {
        for (const auto& id : *pair.second) {
            if (std::ranges::find(*pair.first, id) == pair.first->end()) {
                pair.first->push_back(id);
            }
        }
    }
}
} // namespace
void EditSession::reserveSnapshot(std::vector<Snapshot>& history) {
    // Reserve before publication for failure atomicity, and grow geometrically so a long editing session
    // does not repeatedly move every older snapshot when adding a single command.
    if (history.size() == history.capacity()) {
        history.reserve(history.capacity() > history.max_size() / 2
                            ? history.max_size()
                            : std::max<size_t>(1, 2 * history.capacity()));
    }
}
void EditSession::prepareHistory(std::vector<Snapshot>& history) {
    reserveSnapshot(history);
    constexpr size_t hotRevisions = 64;
    if (history.size() < hotRevisions) {
        return;
    }
    auto& cold = history[history.size() - hotRevisions];
    if (!cold.document) {
        return;
    }
    if (!historyDirectory) {
        // Atomic creation prevents two processes sharing a session archive.
        std::random_device entropy;
        auto path = std::filesystem::temp_directory_path() /
                    ("riot-foundry-history-" + std::to_string(entropy()) + "-" + std::to_string(entropy()));
        if (!std::filesystem::create_directory(path)) {
            throw std::runtime_error("Cannot create undo archive");
        }
        auto directory = std::shared_ptr<const std::filesystem::path>(
            new std::filesystem::path(path), [](const auto* entry) {
                std::error_code ignored;
                std::filesystem::remove(*entry, ignored);
                delete entry;
            });
        std::filesystem::permissions(path, std::filesystem::perms::owner_all);
        historyDirectory = std::move(directory);
    }
    auto archive = std::shared_ptr<const std::filesystem::path>(
        new std::filesystem::path(*historyDirectory / (std::to_string(cold.revision) + ".json")),
        [directory = historyDirectory](const auto* entry) {
            std::error_code ignored;
            std::filesystem::remove(*entry, ignored);
            delete entry;
        });
    cold.document->save(*archive);
    cold.archive = std::move(archive);
    cold.document.reset();
}
EditSession::RestoreGeometry EditSession::captureGeometry(const riot::LevelDocument& doc,
                                                          const riot::organic::Id& owner) {
    // Store the exact metric values on both sides of a common drag. Subtracting its delta during undo
    // would not recover the original doubles after rounding. Larger/group edits use the spillable snapshot.
    auto capture = [&](auto collection, auto coordinates) -> RestoreGeometry {
        const auto& items = collection(doc);
        auto it =
            std::find_if(items.begin(), items.end(), [&](const auto& item) { return item.id == owner; });
        if (it == items.end()) {
            return {};
        }
        if constexpr (std::is_same_v<std::decay_t<decltype((*it).*coordinates)>, riot::organic::Ring>) {
            if (((*it).*coordinates).size() > 32) {
                return {};
            }
        }
        return [collection, coordinates, owner, value = (*it).*coordinates](riot::LevelDocument& target) {
            auto& group = collection(target);
            auto item = std::find_if(group.begin(), group.end(),
                                     [&](const auto& record) { return record.id == owner; });
            if (item == group.end()) {
                throw std::logic_error("History owner is missing");
            }
            (*item).*coordinates = value;
        };
    };
    if (auto geometry = capture(
            [](auto& d) -> auto& { return d.authored.reservations; }, &riot::organic::Reservation::bounds)) {
        return geometry;
    }
    if (auto geometry = capture(
            [](auto& d) -> auto& { return d.authored.anchors; }, &riot::Mount::position)) {
        return geometry;
    }
    if (auto geometry = capture(
            [](auto& d) -> auto& { return d.regions; }, &riot::architecture::Region::bounds)) {
        return geometry;
    }
    return capture(
        [](auto& d) -> auto& { return d.authored.paths; }, &riot::organic::Path::points);
}
void EditSession::edit(const std::function<void(riot::LevelDocument&)>& operation,
                       const riot::organic::Id& geometryOwner, bool visualOnly, MorphologyPreview* prepared,
                       bool checkMorphology) {
    const auto start = Clock::now();
    auto next = current;
    operation(next);
    // Reserve history capacity before cache publication so a failed allocation cannot split the transaction.
    prepareHistory(past);
    Snapshot snapshot{{}, revision};
    const auto changed = (!visualOnly && !prepared && next.regions != current.regions)
                             ? changedRooms(current, next)
                             : std::set<Id>{};
    if (!geometryOwner.empty() && changed.empty()) {
        auto before = captureGeometry(current, geometryOwner);
        auto after = captureGeometry(next, geometryOwner);
        if (before && after) {
            snapshot.geometry =
                std::make_shared<GeometryStep>(GeometryStep{std::move(before), std::move(after)});
        }
    }
    if (!snapshot.geometry) {
        snapshot.document = std::make_unique<riot::LevelDocument>();
    }
    modificationMs = elapsed(start);
    snapshot.visualOnly = visualOnly;
    if (visualOnly) {
        latest = {};
    } else if (prepared) {
        latest = std::move(prepared->stats);
        cache = std::move(prepared->islands);
    } else if (!changed.empty() || checkMorphology ||
               std::ranges::any_of(next.regions, [](const auto& r) { return r.envelope.has_value(); }) ||
               std::ranges::any_of(current.settings,
                                   [](const auto& entry) { return entry.second.formationLocked; })) {
        if (!changed.empty()) {
            prepareRoomEdit(current, next);
        }
        auto candidate = cache;
        auto stats = candidate.update(next);
        // A new footing or receiver can seat a previously unsupported pair without a room edit.
        // Look only at old and new sites actually invalidated by this transaction.
        auto affected = changed;
        for (const auto& key : stats.changedSites) {
            for (const auto* sites : {&cache.architectureSites(), &candidate.architectureSites()}) {
                if (auto site = sites->find(key); site != sites->end()) {
                    for (const auto& r : site->second.input.regions) {
                        if (r.envelope) {
                            affected.insert(r.id);
                        }
                    }
                }
            }
        }
        const bool retained = rememberPassages(next, cache, affected, &current);
        const bool discovered = rememberPassages(next, candidate, affected, nullptr);
        if (retained || discovered) {
            if (snapshot.geometry) {
                snapshot.document = std::make_unique<riot::LevelDocument>();
                snapshot.geometry.reset();
            }
            includeRefit(stats, candidate.update(next));
        }
        if (checkMorphology) {
            validateMorphologyFit(cache, candidate);
        }
        preserveLocks(current, cache, candidate);
        latest = std::move(stats);
        cache = std::move(candidate);
    } else {
        rebuild(next);
    }
    if (snapshot.document) {
        *snapshot.document = std::move(current);
    }
    past.push_back(std::move(snapshot));
    future.clear();
    current = std::move(next);
    revision = ++sequence;
}
const riot::organic::Ring* EditSession::walkProfile(const riot::organic::Id& id) const {
    if (current.generatorFor(id) == riot::SurfaceGenerator::Geological) {
        return cache.geology().walkProfile(id);
    }
    for (const auto& [key, assembly] : cache.assemblies()) {
        const auto it = std::ranges::find(assembly.input.paths, id, &riot::organic::Path::id);
        if (it != assembly.input.paths.end()) {
            return &it->points;
        }
    }
    return nullptr;
}
void EditSession::assignGenerator(const std::set<riot::organic::Id>& owners,
                                  riot::SurfaceGenerator generator) {
    edit([&](auto& doc) {
        for (const auto& p : doc.authored.paths) {
            if (owners.contains(p.id)) {
                doc.settings[p.id].generator = generator;
            }
        }
    });
}
EditSession::MorphologyPreview
EditSession::previewMorphology(MorphologyScope scope, const riot::organic::Id& walk,
                               std::optional<riot::TerrainMorphology> choice) const {
    if (!current.versions.contextualGeology) {
        throw std::invalid_argument("Upgrade this legacy level before editing terrain morphology.");
    }
    MorphologyPreview candidate(*this);
    auto& doc = candidate.document;
    if (scope == MorphologyScope::Brush) {
        doc.brushMorphology = choice;
        doc.validate();
        return candidate;
    }
    if (scope == MorphologyScope::Document) {
        doc.morphology = choice;
    } else {
        const auto* part = formation(cache, walk);
        if (!part) {
            throw std::invalid_argument("Select a grounded geological formation.");
        }
        for (const auto& id : part->walks) {
            if (doc.settings[id].formationLocked) {
                throw std::invalid_argument("Unlock this formation to adjust it.");
            }
            doc.settings[id].morphology = choice;
        }
    }
    candidate.stats = candidate.islands.update(doc);
    validateMorphologyFit(cache, candidate.islands);
    preserveLocks(current, cache, candidate.islands);
    return candidate;
}
void EditSession::commitMorphology(MorphologyPreview candidate) {
    if (!candidate.validFor(*this)) {
        throw std::invalid_argument("The morphology preview has expired.");
    }
    edit([&](auto& doc) { doc = std::move(candidate.document); }, {}, false, &candidate);
}
void EditSession::lockFormation(const riot::organic::Id& walk, bool lock) {
    const auto* part = formation(cache, walk);
    if (!part) {
        throw std::invalid_argument("Select a grounded geological formation.");
    }
    MorphologyPreview candidate(*this);
    auto& doc = candidate.document;
    for (const auto& id : part->walks) {
        auto& settings = doc.settings[id];
        settings.formationLocked = lock;
        settings.lockedDefaults = lock ? doc.morphology : std::nullopt;
        settings.lockedSeed.reset();
        if (lock && id == part->walks.front() && !settings.seed && !settings.variant) {
            settings.lockedSeed = doc.authored.seed;
        }
    }
    candidate.stats = candidate.islands.update(doc);
    preserveLocks(doc, cache, candidate.islands);
    validateMorphologyFit(cache, candidate.islands);
    commitMorphology(std::move(candidate));
}
void EditSession::setGeology(bool enabled, double bedrockY, bool upgradeComposition) {
    edit([&](auto& doc) {
        doc.geological = enabled;
        doc.versions.contextualGeology |= upgradeComposition;
        doc.bedrockY = bedrockY;
    });
}
void EditSession::assignSkin(riot::SkinScope scope, const riot::organic::Id& owner, const std::string& name) {
    if (current.skins.local(scope, owner) != name) {
        edit([&](auto& doc) { doc.skins.assign(scope, owner, name); }, {}, true);
    }
}
void EditSession::rebuild(const riot::LevelDocument& doc) {
    latest = cache.update(doc);
}
void EditSession::replace(riot::LevelDocument document) {
    rebuild(document);
    modificationMs = 0;
    current = std::move(document);
    past.clear();
    future.clear();
    revision = ++sequence;
    markSaved();
}
void EditSession::classifySpace(const std::string& key, const std::string& classification) {
    edit([&](auto& doc) {
        if (!doc.canClassify(key)) {
            throw std::invalid_argument("This original spatial classification is protected.");
        }
        if (classification.empty()) {
            doc.spatialOverrides.erase(key);
        } else {
            doc.spatialOverrides[key] = classification;
        }
    });
}
void EditSession::rebindSpace(const std::string& previous, const std::string& replacement) {
    edit([&](auto& doc) {
        if (!doc.canClassify(replacement) || doc.spatialOverrides.contains(replacement)) {
            throw std::invalid_argument("Select an automatic measured space first.");
        }
        doc.spatialOverrides.emplace(replacement, doc.spatialOverrides.at(previous));
        doc.spatialOverrides.erase(previous);
    });
}
void EditSession::setFoundationY(double metres) {
    if (!std::isfinite(metres) || std::abs(metres) >= 1e6) {
        throw std::invalid_argument("Survey datum exceeds the metric document range.");
    }
    edit([&](auto& doc) { doc.foundationY = metres; });
}
void EditSession::useExample(riot::LevelDocument sample) {
    edit([&](auto& doc) { doc = std::move(sample); });
}
riot::organic::Id EditSession::addSurface(riot::organic::Ring points,
                                          std::optional<riot::SurfaceGenerator> generator) {
    riot::organic::Id id;
    edit(
        [&](auto& doc) {
            id = doc.allocateId("surface");
            doc.authored.paths.push_back({id, std::move(points)});
            if (generator) {
                doc.settings[id].generator = generator;
            }
            if (doc.generatorFor(id) == riot::SurfaceGenerator::Geological && doc.brushMorphology) {
                doc.settings[id].morphology = doc.brushMorphology;
                doc.versions.contextualGeology = true;
            }
        },
        {}, false, nullptr,
        (generator.value_or(current.geological ? riot::SurfaceGenerator::Geological
                                               : riot::SurfaceGenerator::Industrial) ==
         riot::SurfaceGenerator::Geological) &&
            (current.brushMorphology || current.morphology));
    return id;
}
void EditSession::addAnchor(riot::WorldPoint point, const riot::organic::Id& owner) {
    edit([&](auto& doc) {
        const auto id = doc.allocateId("mount");
        doc.authored.anchors.push_back({id, point});
        if (!owner.empty()) {
            findSurface(doc, owner);
            doc.settings[owner].requiredAnchor = id;
        }
    });
}
void EditSession::reserve(riot::organic::Bounds bounds) {
    edit([&](auto& doc) { doc.authored.reservations.push_back({doc.allocateId("space"), bounds}); });
}
void EditSession::reshape(const riot::organic::Id& id, riot::organic::Ring points) {
    const bool sameCount = findSurface(current, id)->points.size() == points.size();
    edit(
        [&](auto& doc) {
            auto path = findSurface(doc, id);
            // The legacy bulk replacement preserves slots by index. Explicit topology operations track
            // individual insertions/removals and keep imported vertex extensions on surviving vertices.
            while (path->points.size() > points.size()) {
                doc.editVertex(id, path->points.size() - 1, std::nullopt);
            }
            while (path->points.size() < points.size()) {
                doc.editVertex(id, path->points.size(), points[path->points.size()]);
            }
            path->points = std::move(points);
        },
        sameCount ? id : riot::organic::Id{});
}
void EditSession::translate(const riot::organic::Id& id, riot::WorldPoint delta) {
    translateMany({id}, delta);
}
void EditSession::translateMany(const std::set<riot::organic::Id>& owners, riot::WorldPoint delta) {
    if (owners.empty()) {
        throw std::invalid_argument("Select authored owners to move");
    }
    edit(
        [&](auto& doc) {
            size_t moved = 0;
            auto movePoint = [&](auto& point) {
                point.x += delta.x;
                point.y += delta.y;
            };
            auto moveBounds = [&](auto& box) {
                box.left += delta.x;
                box.right += delta.x;
                box.top += delta.y;
                box.bottom += delta.y;
            };
            for (auto& path : doc.authored.paths) {
                if (owners.contains(path.id)) {
                    for (auto& point : path.points) {
                        movePoint(point);
                    }
                    ++moved;
                }
            }
            for (auto& mount : doc.authored.anchors) {
                if (owners.contains(mount.id)) {
                    movePoint(mount.position);
                    ++moved;
                }
            }
            for (auto& area : doc.authored.reservations) {
                if (owners.contains(area.id)) {
                    moveBounds(area.bounds);
                    ++moved;
                }
            }
            for (auto& region : doc.regions) {
                if (owners.contains(region.id)) {
                    moveBounds(region.bounds);
                    ++moved;
                }
            }
            if (moved != owners.size()) {
                throw std::invalid_argument("A selected owner no longer exists");
            }
        },
        owners.size() == 1 ? *owners.begin() : riot::organic::Id{});
}
void EditSession::editVertex(const riot::organic::Id& owner, size_t index,
                             std::optional<riot::WorldPoint> position) {
    edit([&](auto& doc) { doc.editVertex(owner, index, position); });
}
void EditSession::configureSurface(const riot::organic::Id& owner, riot::SurfaceSettings settings) {
    edit([&](auto& doc) {
        findSurface(doc, owner);
        doc.settings[owner] = std::move(settings);
    });
}
void EditSession::setReservationLayer(const riot::organic::Id& owner, std::string layer) {
    edit([&](auto& doc) {
        if (layer.empty()) {
            doc.reservationLayers.erase(owner);
        } else {
            doc.reservationLayers[owner] = std::move(layer);
        }
    });
}
void EditSession::erase(const riot::organic::Id& id) {
    edit([&](auto& doc) {
        const auto matches = [&](const auto& item) { return item.id == id; };
        if (std::erase_if(doc.regions, matches)) {
            return;
        }
        if (std::erase_if(doc.authored.anchors, matches)) {
            return;
        }
        if (std::erase_if(doc.authored.reservations, matches)) {
            doc.reservationLayers.erase(id);
            return;
        }
        doc.authored.paths.erase(findSurface(doc, id));
        doc.settings.erase(id);
    });
}
riot::organic::Id EditSession::addRegion(riot::organic::Bounds bounds, std::string purpose, bool spaceFirst,
                                         bool excavate) {
    riot::organic::Id id;
    edit([&](auto& doc) {
        if (!doc.hasArchitecture()) {
            throw std::invalid_argument("Region editing requires space 3.2 and industrial architecture 1.3.");
        }
        riot::architecture::Region region;
        region.id = id = doc.allocateId("region");
        region.bounds = bounds;
        if (spaceFirst) {
            region.envelope.emplace().excavate = excavate;
        }
        region.purpose = std::move(purpose);
        doc.regions.push_back(std::move(region));
    });
    return id;
}
const riot::architecture::Decision* EditSession::roomPlacementIssue(const riot::organic::Id& owner) const {
    for (const auto& [key, site] : islands().architectureSites()) {
        const auto& plan = *site.plan;
        const auto space = std::ranges::find(plan.spaces, owner, &riot::architecture::Space::owner);
        if (space != plan.spaces.end() && space->conflict) {
            const auto reason =
                std::ranges::find(plan.decisions, owner, &riot::architecture::Decision::owner);
            if (reason != plan.decisions.end()) {
                return &*reason;
            }
        }
    }
    return nullptr;
}
void EditSession::updateRegion(riot::architecture::Region region) {
    edit([&](auto& doc) {
        auto it = std::find_if(doc.regions.begin(), doc.regions.end(),
                               [&](const auto& r) { return r.id == region.id; });
        if (it == doc.regions.end()) {
            throw std::invalid_argument("Select an existing functional region.");
        }
        *it = std::move(region);
    });
}
void EditSession::correctField(const riot::organic::Id& field, std::string role) {
    setFieldChoice(field, std::move(role), {});
}
void EditSession::setFieldChoice(const riot::organic::Id& field, std::string role,
                                 riot::architecture::FieldChoice choice) {
    edit([&](auto& doc) {
        if (!doc.canEditChoice(field)) {
            throw std::invalid_argument("Unsupported architectural field or correction format.");
        }
        if (!role.empty() && (!choice.lockedRole.empty() || choice.suppressOpening)) {
            throw std::invalid_argument("Choose one field mode: override, lock or suppression.");
        }
        if (choice == riot::architecture::FieldChoice{}) {
            doc.fieldChoices.erase(field);
        } else {
            doc.fieldChoices[field] = std::move(choice);
        }
        if (role.empty()) {
            doc.fieldCorrections.erase(field);
        } else {
            doc.fieldCorrections[field] = std::move(role);
        }
    });
}
void EditSession::setSeed(std::uint32_t seed) {
    edit([&](auto& doc) {
        // Saved reference levels may spell out the old automatic seed. Keep that
        // provenance through a level reroll, while preserving an authored route seed.
        for (auto& [id, settings] : doc.settings) {
            if (settings.seed &&
                *settings.seed == riot::localSeed(doc.authored.seed, {id, u"terrain"}) % 1000000) {
                settings.seed = riot::localSeed(seed, {id, u"terrain"}) % 1000000;
            }
        }
        doc.authored.seed = seed;
    });
}
bool EditSession::restore(std::vector<Snapshot>& from, std::vector<Snapshot>& to) {
    if (from.empty()) {
        return false;
    }
    const auto start = Clock::now();
    auto& snapshot = from.back();
    std::optional<riot::LevelDocument> loaded;
    if (snapshot.geometry) {
        loaded = current;
        const auto& restoreGeometry = &from == &past ? snapshot.geometry->before : snapshot.geometry->after;
        restoreGeometry(*loaded);
    } else if (!snapshot.document) {
        loaded = riot::LevelDocument::load(*snapshot.archive);
    }
    auto& restored = snapshot.document ? *snapshot.document : *loaded;
    prepareHistory(to);
    Snapshot inverse{{}, revision, {}, snapshot.geometry};
    if (!inverse.geometry) {
        inverse.document = std::make_unique<riot::LevelDocument>();
    }
    modificationMs = elapsed(start);
    inverse.visualOnly = snapshot.visualOnly;
    if (snapshot.visualOnly) {
        latest = {};
    } else {
        rebuild(restored);
    }
    if (inverse.document) {
        *inverse.document = std::move(current);
    }
    to.push_back(std::move(inverse));
    current = std::move(restored);
    revision = from.back().revision;
    from.pop_back();
    return true;
}
bool EditSession::undo() {
    return restore(past, future);
}
bool EditSession::redo() {
    return restore(future, past);
}
} // namespace foundry
