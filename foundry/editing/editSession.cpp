#include "editSession.hpp"
#include "prkos/core/localSeed.hpp"
#include "prkos/level/levelBuildings.hpp"
#include "tunnelEditing.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <random>
#include <stdexcept>
#include <utility>
namespace foundry {
namespace {
using Clock = std::chrono::steady_clock;
double elapsed(Clock::time_point start) {
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}
const prkos::GroundSurvey& groundOf(const std::shared_ptr<const prkos::LevelTerrain>& terrain) {
    static const prkos::GroundSurvey none;
    return terrain ? terrain->ground : none;
}
auto findSurface(prkos::LevelDocument& doc, const prkos::organic::Id& id) {
    auto it = std::find_if(doc.authored.paths.begin(), doc.authored.paths.end(),
                           [&](const auto& path) { return path.id == id; });
    if (it == doc.authored.paths.end()) {
        throw std::invalid_argument("Select an existing surface");
    }
    return it;
}
// Whether a room has windows, which follow it and so are not kept by a step that keeps only its bounds.
bool hasWindows(const prkos::LevelDocument& doc, const prkos::organic::Id& room) {
    const auto it = std::ranges::find(doc.buildingRooms, room, &prkos::buildings::Room::id);
    return it != doc.buildingRooms.end() && !it->windows.empty();
}
// A tunnel's path changed: the entrances decided for it go where it passes now.
void followTunnel(prkos::LevelDocument& doc, const prkos::organic::Id& tunnel) {
    for (auto& opening : doc.buildingOpenings) {
        if (opening.kind == prkos::buildings::OpeningKind::Entrance && opening.other == tunnel) {
            opening.at.reset();
        }
    }
}
// Only materialize new relationships involving edited rooms. An existing v3 level
// can be opened or saved without adopting constraints on untouched buildings.
using Region = prkos::architecture::Region;
using Id = prkos::organic::Id;
const Region* roomIn(const prkos::LevelDocument& doc, const Id& id) {
    auto it = std::ranges::find(doc.regions, id, &Region::id);
    return it == doc.regions.end() || !it->envelope ? nullptr : &*it;
}
auto openingChoice(const Region& room, const std::string& side) {
    const prkos::architecture::BoundaryEdit automatic;
    const auto& edits = room.envelope->boundaries;
    const auto& e = edits.contains(side) ? edits.at(side) : automatic;
    return std::tuple(e.opening, e.openingSizeM, e.openingOffsetM);
}
bool openingEdited(const prkos::LevelDocument& before, const Region& after, const std::string& side) {
    const auto* old = roomIn(before, after.id);
    return old && openingChoice(*old, side) != openingChoice(after, side);
}
bool rememberPassages(prkos::LevelDocument& next, const prkos::ConstructionIslands& geometry,
                      const std::set<Id>& changed, const prkos::LevelDocument* previous) {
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
std::set<Id> changedRooms(const prkos::LevelDocument& before, const prkos::LevelDocument& next) {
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
void prepareRoomEdit(const prkos::LevelDocument& before, prkos::LevelDocument& next) {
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
void includeRefit(prkos::UpdateStats& first, const prkos::UpdateStats& fit) {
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
                    ("prkos-foundry-history-" + std::to_string(entropy()) + "-" + std::to_string(entropy()));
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
    cold.regionsAside = !cold.document->regionsAside.empty();
    cold.archive = std::move(archive);
    cold.document.reset();
}
EditSession::RestoreGeometry EditSession::captureGeometry(const prkos::LevelDocument& doc,
                                                          const prkos::organic::Id& owner) {
    // Store the exact metric values on both sides of a common drag. Subtracting its delta during undo
    // would not recover the original doubles after rounding. Larger/group edits use the spillable snapshot.
    auto capture = [&](auto collection, auto coordinates) -> RestoreGeometry {
        const auto& items = collection(doc);
        auto it =
            std::find_if(items.begin(), items.end(), [&](const auto& item) { return item.id == owner; });
        if (it == items.end()) {
            return {};
        }
        if constexpr (std::is_same_v<std::decay_t<decltype((*it).*coordinates)>, prkos::organic::Ring>) {
            if (((*it).*coordinates).size() > 32) {
                return {};
            }
        }
        return [collection, coordinates, owner, value = (*it).*coordinates](prkos::LevelDocument& target) {
            auto& group = collection(target);
            auto item = std::find_if(group.begin(), group.end(),
                                     [&](const auto& record) { return record.id == owner; });
            if (item == group.end()) {
                throw std::logic_error("History owner is missing");
            }
            (*item).*coordinates = value;
        };
    };
    if (auto geometry = capture([](auto& d) -> auto& { return d.authored.reservations; },
                                &prkos::organic::Reservation::bounds)) {
        return geometry;
    }
    if (auto geometry =
            capture([](auto& d) -> auto& { return d.authored.anchors; }, &prkos::Mount::position)) {
        return geometry;
    }
    if (auto geometry =
            capture([](auto& d) -> auto& { return d.regions; }, &prkos::architecture::Region::bounds)) {
        return geometry;
    }
    if (auto geometry =
            capture([](auto& d) -> auto& { return d.buildingRooms; }, &prkos::buildings::Room::bounds)) {
        return geometry;
    }
    return capture([](auto& d) -> auto& { return d.authored.paths; }, &prkos::organic::Path::points);
}
void EditSession::edit(const std::function<void(prkos::LevelDocument&)>& operation,
                       const prkos::organic::Id& geometryOwner, bool visualOnly, bool amend) {
    const auto start = Clock::now();
    auto next = current;
    operation(next);
    // Generate a changed terrain first: an invalid brief fails the edit before anything is published.
    auto nextTerrain = visualOnly ? rock : terrainOf(next);
    // Reserve history capacity before cache publication so a failed allocation cannot split the transaction.
    prepareHistory(past);
    Snapshot snapshot{{}, revision};
    const auto changed =
        (!visualOnly && next.regions != current.regions) ? changedRooms(current, next) : std::set<Id>{};
    if (!geometryOwner.empty() && changed.empty()) {
        auto before = captureGeometry(current, geometryOwner);
        auto after = captureGeometry(next, geometryOwner);
        if (before && after) {
            snapshot.geometry =
                std::make_shared<GeometryStep>(GeometryStep{std::move(before), std::move(after)});
        }
    }
    if (!snapshot.geometry) {
        snapshot.document = std::make_unique<prkos::LevelDocument>();
    }
    modificationMs = elapsed(start);
    snapshot.visualOnly = visualOnly;
    if (visualOnly) {
        latest = {};
    } else if (!changed.empty() ||
               std::ranges::any_of(next.regions, [](const auto& r) { return r.envelope.has_value(); })) {
        if (!changed.empty()) {
            prepareRoomEdit(current, next);
        }
        auto candidate = cache;
        auto stats = candidate.update(next, groundOf(nextTerrain));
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
                snapshot.document = std::make_unique<prkos::LevelDocument>();
                snapshot.geometry.reset();
            }
            includeRefit(stats, candidate.update(next, groundOf(nextTerrain)));
        }
        latest = std::move(stats);
        cache = std::move(candidate);
        rock = std::move(nextTerrain);
    } else {
        rebuild(next, std::move(nextTerrain));
    }
    // An amending change keeps the latest step, whose saved state is the one before the gesture.
    const bool continues = amend && !past.empty() && !past.back().geometry && !past.back().visualOnly &&
                           (past.back().document || past.back().archive);
    if (!continues) {
        if (snapshot.document) {
            *snapshot.document = std::move(current);
        }
        past.push_back(std::move(snapshot));
    }
    future.clear();
    current = std::move(next);
    revision = ++sequence;
    refreshBuildings();
}
void EditSession::refreshBuildings() {
    // Entrances are proposed where these meet a floor, and tunnels open where they reach them. Kept with
    // no buildings too, so that a tunnel being drawn into an empty level is cast with them.
    auto ground = prkos::buildingGround(current, rock.get());
    // The buildings stand in the rock: supports anchor in what they leave of it, tunnels open out of it and
    // entrances are not proposed into it. A new rock is another revision, and the buildings are cast again
    // with it, whichever changed first.
    if (rock != castRock) {
        castRock = rock;
        ++castRockRevision;
    }
    if (current.buildingRooms == castRooms && current.buildingTunnels == castTunnels &&
        current.buildingPlatforms == castPlatforms && current.buildingStyle == castStyle &&
        current.buildingOpenings == castOpenings && ground == castGround && castWith == castRockRevision &&
        built) {
        return;
    }
    cast = prkos::castBuildings(current, rock, surroundings(false));
    castRooms = current.buildingRooms;
    castTunnels = current.buildingTunnels;
    castPlatforms = current.buildingPlatforms;
    castWith = castRockRevision;
    castStyle = current.buildingStyle;
    castOpenings = current.buildingOpenings;
    castGround = std::move(ground);
    built.emplace(rock ? rock->ground : prkos::GroundSurvey{}, cast, current.authored.paths);
}
prkos::buildings::Surroundings EditSession::surroundings(bool draft) const {
    auto around = prkos::rockAround(rock);
    around.rockRevision = castRockRevision;
    around.draft = draft;
    around.previous = cast;
    return around;
}
std::vector<prkos::buildings::Building>
EditSession::draftBuildings(std::span<const prkos::buildings::Room> rooms,
                            std::span<const prkos::buildings::Opening> openings,
                            std::span<const prkos::buildings::Tunnel> tunnels,
                            std::span<const prkos::buildings::Platform> platforms) const {
    return prkos::buildings::generate(rooms, current.buildingStyle, openings, castGround, tunnels, platforms,
                                      surroundings(true));
}
const prkos::organic::Ring* EditSession::walkProfile(const prkos::organic::Id& id) const {
    for (const auto& [key, assembly] : cache.assemblies()) {
        const auto it = std::ranges::find(assembly.input.paths, id, &prkos::organic::Path::id);
        if (it != assembly.input.paths.end()) {
            return &it->points;
        }
    }
    return nullptr;
}
void EditSession::assignSkin(prkos::SkinScope scope, const prkos::organic::Id& owner,
                             const std::string& name) {
    if (current.skins.local(scope, owner) != name) {
        edit([&](auto& doc) { doc.skins.assign(scope, owner, name); }, {}, true);
    }
}
std::shared_ptr<const prkos::LevelTerrain> EditSession::terrainOf(const prkos::LevelDocument& doc) const {
    if (!doc.terrain) {
        return nullptr;
    }
    // The rest of the level counts through the extent only: an edit inside it keeps the rock.
    const auto content = doc.contentBounds();
    const auto fits = [&](const prkos::LevelTerrain& terrain) {
        return terrain.brief == *doc.terrain && terrain.view == doc.perspective &&
               terrain.extent == prkos::terrainExtent(*doc.terrain, content);
    };
    if (rock && fits(*rock)) {
        return rock;
    }
    if (offered && offered->detail == prkos::TerrainDetail::Full && fits(*offered)) {
        return offered;
    }
    return prkos::generateTerrain(*doc.terrain, prkos::TerrainDetail::Full, rock.get(), doc.perspective,
                                  content);
}
void EditSession::rebuild(const prkos::LevelDocument& doc,
                          std::shared_ptr<const prkos::LevelTerrain> terrain) {
    latest = cache.update(doc, groundOf(terrain));
    rock = std::move(terrain);
}
void EditSession::replace(prkos::LevelDocument document) {
    rebuild(document, terrainOf(document));
    modificationMs = 0;
    current = std::move(document);
    past.clear();
    future.clear();
    revision = ++sequence;
    refreshBuildings();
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
void EditSession::useExample(prkos::LevelDocument sample) {
    edit([&](auto& doc) { doc = std::move(sample); });
}
prkos::organic::Id EditSession::addSurface(prkos::organic::Ring points) {
    prkos::organic::Id id;
    edit([&](auto& doc) {
        id = doc.allocateId("surface");
        doc.authored.paths.push_back({id, std::move(points)});
    });
    return id;
}
void EditSession::addAnchor(prkos::WorldPoint point, const prkos::organic::Id& owner) {
    edit([&](auto& doc) {
        const auto id = doc.allocateId("mount");
        doc.authored.anchors.push_back({id, point});
        if (!owner.empty()) {
            findSurface(doc, owner);
            doc.settings[owner].requiredAnchor = id;
        }
    });
}
void EditSession::reserve(prkos::organic::Bounds bounds) {
    edit([&](auto& doc) { doc.authored.reservations.push_back({doc.allocateId("space"), bounds}); });
}
void EditSession::reshape(const prkos::organic::Id& id, prkos::organic::Ring points) {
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
        sameCount ? id : prkos::organic::Id{});
}
void EditSession::translate(const prkos::organic::Id& id, prkos::WorldPoint delta) {
    translateMany({id}, delta);
}
void EditSession::translateMany(const std::set<prkos::organic::Id>& owners, prkos::WorldPoint delta) {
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
            for (auto& room : doc.buildingRooms) {
                if (owners.contains(room.id)) {
                    moveBounds(room.bounds);
                    for (auto& window : room.windows) {
                        moveBounds(window.bounds);
                    }
                    ++moved;
                }
            }
            for (auto& platform : doc.buildingPlatforms) {
                if (owners.contains(platform.id)) {
                    for (auto& point : platform.points) {
                        movePoint(point);
                    }
                    ++moved;
                }
            }
            for (auto& tunnel : doc.buildingTunnels) {
                if (owners.contains(tunnel.id)) {
                    for (auto& point : tunnel.points) {
                        movePoint(point.at);
                    }
                    for (auto& window : tunnel.windows) {
                        moveBounds(window.bounds);
                    }
                    followTunnel(doc, tunnel.id);
                    ++moved;
                }
            }
            if (moved != owners.size()) {
                throw std::invalid_argument("A selected owner no longer exists");
            }
        },
        // A room's windows move with it: a step that keeps its bounds alone would lose them.
        owners.size() == 1 && !hasWindows(current, *owners.begin()) ? *owners.begin() : prkos::organic::Id{});
}
void EditSession::editVertex(const prkos::organic::Id& owner, size_t index,
                             std::optional<prkos::WorldPoint> position) {
    edit([&](auto& doc) { doc.editVertex(owner, index, position); });
}
void EditSession::configureSurface(const prkos::organic::Id& owner, prkos::SurfaceSettings settings) {
    edit([&](auto& doc) {
        findSurface(doc, owner);
        doc.settings[owner] = std::move(settings);
    });
}
void EditSession::setReservationLayer(const prkos::organic::Id& owner, std::string layer) {
    edit([&](auto& doc) {
        if (layer.empty()) {
            doc.reservationLayers.erase(owner);
        } else {
            doc.reservationLayers[owner] = std::move(layer);
        }
    });
}
void EditSession::erase(const prkos::organic::Id& id) {
    edit([&](auto& doc) {
        const auto matches = [&](const auto& item) { return item.id == id; };
        if (std::erase_if(doc.regions, matches)) {
            return;
        }
        if (std::erase_if(doc.buildingRooms, matches) || std::erase_if(doc.buildingTunnels, matches)) {
            std::erase_if(doc.buildingOpenings, [&](const prkos::buildings::Opening& opening) {
                return opening.room == id || opening.other == id;
            });
            return;
        }
        if (std::erase_if(doc.buildingPlatforms, matches)) {
            return;
        }
        if (doc.terrain && std::erase_if(doc.terrain->curves, matches)) {
            doc.terrain->curveParameters.erase(id);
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
namespace {
void requireArea(prkos::organic::Bounds b) {
    if (!(std::isfinite(b.left) && std::isfinite(b.right) && std::isfinite(b.top) &&
          std::isfinite(b.bottom) && b.right - b.left >= prkos::minimumPointSpacingM &&
          b.bottom - b.top >= prkos::minimumPointSpacingM)) {
        throw std::invalid_argument("A room needs a width and a height.");
    }
}
} // namespace
prkos::organic::Id EditSession::addBuildingRoom(prkos::organic::Bounds bounds) {
    requireArea(bounds);
    prkos::organic::Id id;
    edit([&](auto& doc) {
        id = doc.allocateId("room");
        doc.buildingRooms.push_back({id, bounds});
    });
    return id;
}
void EditSession::setBuildingRoom(const prkos::organic::Id& id, prkos::organic::Bounds bounds) {
    requireArea(bounds);
    edit(
        [&](auto& doc) {
            const auto room = std::ranges::find(doc.buildingRooms, id, &prkos::buildings::Room::id);
            if (room == doc.buildingRooms.end()) {
                throw std::invalid_argument("Select an existing building room.");
            }
            const auto& was = room->bounds;
            if (bounds.right - bounds.left == was.right - was.left &&
                bounds.bottom - bounds.top == was.bottom - was.top) {
                for (auto& window : room->windows) {
                    window.bounds.left += bounds.left - was.left;
                    window.bounds.right += bounds.left - was.left;
                    window.bounds.top += bounds.top - was.top;
                    window.bounds.bottom += bounds.top - was.top;
                }
            }
            room->bounds = bounds;
        },
        hasWindows(current, id) ? prkos::organic::Id{} : id);
}
void EditSession::setBuildingWindows(const prkos::organic::Id& id,
                                     std::vector<prkos::buildings::Window> windows, bool amend) {
    edit(
        [&](auto& doc) {
            const auto room = std::ranges::find(doc.buildingRooms, id, &prkos::buildings::Room::id);
            const auto tunnel = std::ranges::find(doc.buildingTunnels, id, &prkos::buildings::Tunnel::id);
            if (room != doc.buildingRooms.end()) {
                room->windows = std::move(windows);
            } else if (tunnel != doc.buildingTunnels.end()) {
                tunnel->windows = std::move(windows);
            } else {
                throw std::invalid_argument("Select an existing building room or tunnel.");
            }
            doc.validate();
        },
        {}, false, amend);
}
void EditSession::setBuildingRoomMasking(const prkos::organic::Id& id, bool masking) {
    edit([&](auto& doc) {
        const auto room = std::ranges::find(doc.buildingRooms, id, &prkos::buildings::Room::id);
        if (room == doc.buildingRooms.end()) {
            throw std::invalid_argument("Select an existing building room.");
        }
        room->terrainMasking = masking;
    });
}
prkos::organic::Id EditSession::addBuildingPlatform(prkos::buildings::Platform platform) {
    if (!platform.valid()) {
        throw std::invalid_argument(
            "A platform needs two points apart, running one way across, no segment steeper than 70 degrees.");
    }
    edit([&](auto& doc) {
        platform.id = doc.allocateId("platform");
        doc.buildingPlatforms.push_back(platform);
    });
    return platform.id;
}
void EditSession::setBuildingPlatform(const prkos::buildings::Platform& platform, bool amend) {
    if (!platform.valid()) {
        throw std::invalid_argument(
            "A platform needs two points apart, running one way across, no segment steeper than 70 degrees.");
    }
    edit(
        [&](auto& doc) {
            const auto it =
                std::ranges::find(doc.buildingPlatforms, platform.id, &prkos::buildings::Platform::id);
            if (it == doc.buildingPlatforms.end()) {
                throw std::invalid_argument("Select an existing platform.");
            }
            *it = platform;
        },
        {}, false, amend);
}
prkos::organic::Id EditSession::addBuildingTunnel(prkos::buildings::Tunnel tunnel) {
    if (!tunnel.valid()) {
        throw std::invalid_argument("A tunnel needs two points apart, and its values inside their ranges.");
    }
    edit([&](auto& doc) {
        tunnel.id = doc.allocateId("tunnel");
        doc.buildingTunnels.push_back(tunnel);
    });
    return tunnel.id;
}
void EditSession::setBuildingTunnel(const prkos::buildings::Tunnel& tunnel, bool amend) {
    if (!tunnel.valid()) {
        throw std::invalid_argument("A tunnel needs two points apart, and its values inside their ranges.");
    }
    edit(
        [&](auto& doc) {
            const auto it = std::ranges::find(doc.buildingTunnels, tunnel.id, &prkos::buildings::Tunnel::id);
            if (it == doc.buildingTunnels.end()) {
                throw std::invalid_argument("Select an existing tunnel.");
            }
            const bool moved = it->points != tunnel.points || it->line != tunnel.line;
            const auto was = std::exchange(*it, tunnel);
            carryWindows(was, *it);
            if (moved) {
                followTunnel(doc, tunnel.id);
            }
        },
        {}, false, amend);
}
void EditSession::setBuildingStyle(const prkos::buildings::Style& style, bool amend) {
    if (!style.valid()) {
        throw std::invalid_argument("A building style value is outside its range.");
    }
    edit([&](auto& doc) { doc.buildingStyle = style; }, {}, false, amend);
}
void EditSession::setBuildingMaterial(const prkos::buildings::Material& material, bool amend) {
    if (!material.valid()) {
        throw std::invalid_argument("A building material value is outside its range.");
    }
    edit([&](auto& doc) { doc.buildingMaterial = material; }, {}, false, amend);
}
void EditSession::setBuildingOpening(const prkos::buildings::Opening& opening) {
    const bool between = opening.kind != prkos::buildings::OpeningKind::Entrance;
    // An entrance leads in from outside or from a tunnel; only a tunnel's goes through a floor.
    if (opening.room.empty() || (between && opening.other.empty()) ||
        (opening.wall == prkos::buildings::Wall::Floor && (between || opening.other.empty())) ||
        (opening.at && !(std::isfinite(*opening.at) && *opening.at >= 0)) ||
        (opening.size && !(std::isfinite(*opening.size) && *opening.size > 0))) {
        throw std::invalid_argument("An opening needs its rooms, a place along its wall and a size.");
    }
    edit([&](auto& doc) {
        auto& openings = doc.buildingOpenings;
        const auto same = std::ranges::find_if(openings, [&](const auto& o) { return o.samePlace(opening); });
        if (same == openings.end()) {
            openings.push_back(opening);
        } else {
            *same = opening;
        }
    });
}
void EditSession::clearBuildingOpening(const prkos::buildings::Opening& place) {
    if (std::ranges::none_of(current.buildingOpenings, [&](const auto& o) { return o.samePlace(place); })) {
        return;
    }
    edit([&](auto& doc) {
        std::erase_if(doc.buildingOpenings, [&](const auto& o) { return o.samePlace(place); });
    });
}
prkos::organic::Id EditSession::addRegion(prkos::organic::Bounds bounds, std::string purpose,
                                          bool spaceFirst) {
    prkos::organic::Id id;
    edit([&](auto& doc) {
        if (!doc.hasArchitecture()) {
            throw std::invalid_argument("Region editing requires space 3.2 and industrial architecture 1.3.");
        }
        prkos::architecture::Region region;
        region.id = id = doc.allocateId("region");
        region.bounds = bounds;
        if (spaceFirst) {
            region.envelope.emplace();
        }
        region.purpose = std::move(purpose);
        doc.regions.push_back(std::move(region));
    });
    return id;
}
const prkos::architecture::Decision* EditSession::roomPlacementIssue(const prkos::organic::Id& owner) const {
    for (const auto& [key, site] : islands().architectureSites()) {
        const auto& plan = *site.plan;
        const auto space = std::ranges::find(plan.spaces, owner, &prkos::architecture::Space::owner);
        if (space != plan.spaces.end() && space->conflict) {
            const auto reason =
                std::ranges::find(plan.decisions, owner, &prkos::architecture::Decision::owner);
            if (reason != plan.decisions.end()) {
                return &*reason;
            }
        }
        // A framed region drawn over a room is not planned at all.
        const auto displaced = std::ranges::find_if(
            plan.decisions, [&](const auto& d) { return d.owner == owner && d.reason == "room-owns-space"; });
        if (displaced != plan.decisions.end()) {
            return &*displaced;
        }
    }
    return nullptr;
}
void EditSession::updateRegion(prkos::architecture::Region region, bool amend) {
    edit(
        [&](auto& doc) {
            auto it = std::find_if(doc.regions.begin(), doc.regions.end(),
                                   [&](const auto& r) { return r.id == region.id; });
            if (it == doc.regions.end()) {
                throw std::invalid_argument("Select an existing functional region.");
            }
            *it = std::move(region);
        },
        {}, false, amend);
}
void EditSession::setTunnel(const prkos::organic::Id& tunnel, prkos::TunnelEdit settings, bool amend) {
    edit(
        [&](auto& doc) {
            if (settings == prkos::TunnelEdit{}) {
                doc.tunnels.erase(tunnel);
            } else {
                doc.tunnels[tunnel] = std::move(settings);
            }
        },
        {}, false, amend);
}
void EditSession::correctField(const prkos::organic::Id& field, std::string role) {
    setFieldChoice(field, std::move(role), {});
}
void EditSession::setFieldChoice(const prkos::organic::Id& field, std::string role,
                                 prkos::architecture::FieldChoice choice) {
    edit([&](auto& doc) {
        if (!doc.canEditChoice(field)) {
            throw std::invalid_argument("Unsupported architectural field or correction format.");
        }
        if (!role.empty() && (!choice.lockedRole.empty() || choice.suppressOpening)) {
            throw std::invalid_argument("Choose one field mode: override, lock or suppression.");
        }
        if (choice == prkos::architecture::FieldChoice{}) {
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
                *settings.seed == prkos::localSeed(doc.authored.seed, {id, u"terrain"}) % 1000000) {
                settings.seed = prkos::localSeed(seed, {id, u"terrain"}) % 1000000;
            }
        }
        doc.authored.seed = seed;
    });
}
void EditSession::setPerspective(const prkos::Perspective& view) {
    if (!view.valid()) {
        throw std::invalid_argument("The view angle or the sun angle is outside its range");
    }
    edit([&](auto& doc) { doc.perspective = view; });
}
void EditSession::setTerrain(std::optional<prkos::TerrainBrief> brief) {
    if (brief) {
        brief->validate();
    }
    edit([&](auto& doc) { doc.terrain = std::move(brief); });
}
bool EditSession::restore(std::vector<Snapshot>& from, std::vector<Snapshot>& to) {
    if (from.empty()) {
        return false;
    }
    const auto start = Clock::now();
    auto& snapshot = from.back();
    std::optional<prkos::LevelDocument> loaded;
    if (snapshot.geometry) {
        loaded = current;
        const auto& restoreGeometry = &from == &past ? snapshot.geometry->before : snapshot.geometry->after;
        restoreGeometry(*loaded);
    } else if (!snapshot.document) {
        loaded = prkos::LevelDocument::load(*snapshot.archive);
        if (snapshot.regionsAside) {
            loaded->setRegionsAside();
        }
    }
    auto& restored = snapshot.document ? *snapshot.document : *loaded;
    prepareHistory(to);
    Snapshot inverse{{}, revision};
    inverse.geometry = snapshot.geometry;
    if (!inverse.geometry) {
        inverse.document = std::make_unique<prkos::LevelDocument>();
    }
    modificationMs = elapsed(start);
    inverse.visualOnly = snapshot.visualOnly;
    if (snapshot.visualOnly) {
        latest = {};
    } else {
        rebuild(restored, terrainOf(restored));
    }
    if (inverse.document) {
        *inverse.document = std::move(current);
    }
    to.push_back(std::move(inverse));
    current = std::move(restored);
    revision = from.back().revision;
    from.pop_back();
    refreshBuildings();
    return true;
}
bool EditSession::undo() {
    return restore(past, future);
}
bool EditSession::redo() {
    return restore(future, past);
}
} // namespace foundry
