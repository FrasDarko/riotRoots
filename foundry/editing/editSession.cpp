#include "editSession.hpp"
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
// The building room with this identifier, which must be there.
auto& roomIn(auto& doc, const prkos::Id& id) {
    const auto it = std::ranges::find(doc.buildingRooms, id, &prkos::buildings::Room::id);
    if (it == doc.buildingRooms.end()) {
        throw std::logic_error("History owner is missing");
    }
    return *it;
}
// Whether moving this owner changes nothing but a room's bounds: it is a building room without windows,
// which would move with it.
bool boundsAlone(const prkos::LevelDocument& doc, const prkos::Id& owner) {
    const auto it = std::ranges::find(doc.buildingRooms, owner, &prkos::buildings::Room::id);
    return it != doc.buildingRooms.end() && it->windows.empty();
}
// A tunnel's path changed: the entrances decided for it go where it passes now.
void followTunnel(prkos::LevelDocument& doc, const prkos::Id& tunnel) {
    for (auto& opening : doc.buildingOpenings) {
        if (opening.kind == prkos::buildings::OpeningKind::Entrance && opening.other == tunnel) {
            opening.at.reset();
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
    cold.archive = std::move(archive);
    cold.document.reset();
}
void EditSession::edit(const std::function<void(prkos::LevelDocument&)>& operation,
                       const prkos::Id& movedRoom, bool amend) {
    const auto start = Clock::now();
    auto next = current;
    operation(next);
    next.validate();
    // Generate a changed terrain first: an invalid brief fails the edit before anything is published.
    auto nextTerrain = terrainOf(next);
    // Reserve history capacity before publication so a failed allocation cannot split the transaction.
    prepareHistory(past);
    Snapshot snapshot{{}, revision};
    if (!movedRoom.empty()) {
        // Store the exact metric values on both sides of a common drag. Subtracting its delta during undo
        // would not recover the original doubles after rounding. Larger edits use the spillable snapshot.
        snapshot.moved = {movedRoom, roomIn(current, movedRoom).bounds, roomIn(next, movedRoom).bounds};
    } else {
        snapshot.document = std::make_unique<prkos::LevelDocument>();
    }
    modificationMs = elapsed(start);
    rock = std::move(nextTerrain);
    // An amending change keeps the latest step, whose saved state is the one before the gesture.
    const bool continues = amend && !past.empty() && !past.back().moved;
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
    auto ground = prkos::buildingGround(rock.get());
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
        hangLamps();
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
    built.emplace(rock ? rock->ground : prkos::GroundSurvey{}, cast);
    ++casts;
    hangLamps();
}
void EditSession::hangLamps() {
    const auto start = Clock::now();
    auto known = std::exchange(tried, {});
    known.insert(known.end(), hung.begin(), hung.end());
    auto next = prkos::hangFixtures(current, cast, known);
    if (!std::ranges::equal(next, hung, {}, &prkos::lightFixtures::CastLamp::surfaces,
                            &prkos::lightFixtures::CastLamp::surfaces)) {
        ++casts;
    }
    hung = std::move(next);
    hangingMs = elapsed(start);
}
prkos::buildings::Surroundings EditSession::surroundings(bool draft) const {
    auto around = prkos::rockAround(rock);
    around.rockRevision = castRockRevision;
    around.draft = draft;
    around.previous = cast;
    return around;
}
EditSession::Draft EditSession::draftBuildings(std::span<const prkos::buildings::Room> rooms,
                                               std::span<const prkos::buildings::Opening> openings,
                                               std::span<const prkos::buildings::Tunnel> tunnels,
                                               std::span<const prkos::buildings::Platform> platforms) const {
    Draft draft{prkos::buildings::generate(rooms, current.buildingStyle, openings, castGround, tunnels,
                                           platforms, surroundings(true)),
                {}};
    draft.lamps = prkos::hangFixtures(current, draft.buildings, hung);
    tried = draft.lamps;
    return draft;
}
EditSession::Draft EditSession::draftLamp(const prkos::lightFixtures::Lamp& lamp) const {
    auto lamps = current.fixtures;
    const auto it = std::ranges::find(lamps, lamp.id, &prkos::lightFixtures::Lamp::id);
    if (it == lamps.end()) {
        lamps.push_back(lamp);
    } else {
        *it = lamp;
    }
    Draft draft{
        cast, prkos::lightFixtures::castLamps(lamps, cast, current.buildingStyle, current.perspective, hung)};
    prkos::lightFixtures::hang(draft.lamps, draft.buildings);
    tried = draft.lamps;
    return draft;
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
void EditSession::replace(prkos::LevelDocument document, bool saved) {
    document.validate();
    rock = terrainOf(document);
    modificationMs = 0;
    current = std::move(document);
    past.clear();
    future.clear();
    revision = ++sequence;
    refreshBuildings();
    savedRevision = saved ? revision : 0;
}
void EditSession::useExample(prkos::LevelDocument sample) {
    edit([&](auto& doc) { doc = std::move(sample); });
}
void EditSession::translate(const prkos::Id& id, prkos::WorldPoint delta) {
    translateMany({id}, delta);
}
void EditSession::translateMany(const std::set<prkos::Id>& owners, prkos::WorldPoint delta) {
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
        owners.size() == 1 && boundsAlone(current, *owners.begin()) ? *owners.begin() : prkos::Id{});
}
void EditSession::erase(const prkos::Id& id) {
    edit([&](auto& doc) {
        const auto matches = [&](const auto& item) { return item.id == id; };
        if (std::erase_if(doc.buildingRooms, matches) || std::erase_if(doc.buildingTunnels, matches)) {
            std::erase_if(doc.buildingOpenings, [&](const prkos::buildings::Opening& opening) {
                return opening.room == id || opening.other == id;
            });
            std::erase_if(doc.fixtures,
                          [&](const prkos::lightFixtures::Lamp& lamp) { return lamp.room == id; });
            return;
        }
        if (std::erase_if(doc.buildingPlatforms, matches) || std::erase_if(doc.fixtures, matches)) {
            return;
        }
        if (doc.terrain && std::erase_if(doc.terrain->curves, matches)) {
            doc.terrain->curveParameters.erase(id);
            return;
        }
        throw std::invalid_argument("Select an existing element.");
    });
}
namespace {
void requireArea(prkos::Bounds b) {
    if (!(std::isfinite(b.left) && std::isfinite(b.right) && std::isfinite(b.top) &&
          std::isfinite(b.bottom) && b.right - b.left >= prkos::minimumPointSpacingM &&
          b.bottom - b.top >= prkos::minimumPointSpacingM)) {
        throw std::invalid_argument("A room needs a width and a height.");
    }
}
} // namespace
prkos::Id EditSession::addBuildingRoom(prkos::Bounds bounds) {
    requireArea(bounds);
    prkos::Id id;
    edit([&](auto& doc) {
        id = doc.allocateId("room");
        doc.buildingRooms.push_back({id, bounds});
    });
    return id;
}
void EditSession::setBuildingRoom(const prkos::Id& id, prkos::Bounds bounds) {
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
        boundsAlone(current, id) ? id : prkos::Id{});
}
void EditSession::setBuildingWindows(const prkos::Id& id, std::vector<prkos::buildings::Window> windows,
                                     bool amend) {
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
        },
        {}, amend);
}
void EditSession::setBuildingRoomMasking(const prkos::Id& id, bool masking) {
    edit([&](auto& doc) {
        const auto room = std::ranges::find(doc.buildingRooms, id, &prkos::buildings::Room::id);
        if (room == doc.buildingRooms.end()) {
            throw std::invalid_argument("Select an existing building room.");
        }
        room->terrainMasking = masking;
    });
}
void EditSession::setBuildingRoomInhabitants(const prkos::Id& id, std::optional<int> inhabitants) {
    if (inhabitants && (*inhabitants < 0 || *inhabitants > prkos::buildings::mostInhabitants)) {
        throw std::invalid_argument("A room holds from 0 to " +
                                    std::to_string(prkos::buildings::mostInhabitants) + " orbs.");
    }
    edit([&](auto& doc) {
        const auto room = std::ranges::find(doc.buildingRooms, id, &prkos::buildings::Room::id);
        if (room == doc.buildingRooms.end()) {
            throw std::invalid_argument("Select an existing building room.");
        }
        room->inhabitants = inhabitants;
    });
}
prkos::Id EditSession::addBuildingPlatform(prkos::buildings::Platform platform) {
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
        {}, amend);
}
prkos::Id EditSession::addBuildingTunnel(prkos::buildings::Tunnel tunnel) {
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
        {}, amend);
}
namespace {
void requireHanging(const prkos::LevelDocument& doc, const prkos::lightFixtures::Lamp& lamp) {
    if (!lamp.valid()) {
        throw std::invalid_argument("A lamp needs a mount, a balloon and its values inside their ranges.");
    }
    if (std::ranges::find(doc.buildingRooms, lamp.room, &prkos::buildings::Room::id) ==
        doc.buildingRooms.end()) {
        throw std::invalid_argument("A lamp hangs in a room.");
    }
}
} // namespace
prkos::Id EditSession::addLamp(prkos::lightFixtures::Lamp lamp) {
    edit([&](auto& doc) {
        lamp.id = doc.allocateId("lamp");
        requireHanging(doc, lamp);
        doc.fixtures.push_back(lamp);
    });
    return lamp.id;
}
void EditSession::setLamp(const prkos::lightFixtures::Lamp& lamp, bool amend) {
    requireHanging(current, lamp);
    edit(
        [&](auto& doc) {
            const auto it = std::ranges::find(doc.fixtures, lamp.id, &prkos::lightFixtures::Lamp::id);
            if (it == doc.fixtures.end()) {
                throw std::invalid_argument("Select an existing lamp.");
            }
            *it = lamp;
        },
        {}, amend);
}
void EditSession::setBuildingStyle(const prkos::buildings::Style& style, bool amend) {
    if (!style.valid()) {
        throw std::invalid_argument("A building style value is outside its range.");
    }
    edit([&](auto& doc) { doc.buildingStyle = style; }, {}, amend);
}
void EditSession::setVegetation(const prkos::LevelVegetation& settings) {
    if (settings != current.vegetation) {
        edit([&](auto& doc) { doc.vegetation = settings; });
    }
}
void EditSession::setBuildingMaterial(const prkos::buildings::Material& material, bool amend) {
    if (!material.valid()) {
        throw std::invalid_argument("A building material value is outside its range.");
    }
    edit([&](auto& doc) { doc.buildingMaterial = material; }, {}, amend);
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
    if (snapshot.moved) {
        loaded = current;
        const auto& moved = *snapshot.moved;
        roomIn(*loaded, moved.room).bounds = &from == &past ? moved.before : moved.after;
    } else if (!snapshot.document) {
        loaded = prkos::LevelDocument::load(*snapshot.archive);
    }
    auto& restored = snapshot.document ? *snapshot.document : *loaded;
    auto restoredTerrain = terrainOf(restored);
    prepareHistory(to);
    Snapshot inverse{{}, revision};
    inverse.moved = snapshot.moved;
    if (!inverse.moved) {
        inverse.document = std::make_unique<prkos::LevelDocument>();
    }
    modificationMs = elapsed(start);
    rock = std::move(restoredTerrain);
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
