/// @file
/// @brief Native authoring transactions and history, independent of display or input devices.
#pragma once
#include "prkos/level/builtGround.hpp"
#include "prkos/level/levelDocument.hpp"
#include "prkos/level/levelFixtures.hpp"
#include "prkos/level/levelTerrain.hpp"
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <set>
namespace foundry {
/// @brief Owns one working document, its generated terrain and buildings, and authored-only undo states.
/// @details Each edit validates and builds before publication. A failed edit leaves the current
/// document and history intact. Only the editor thread accesses this object.
///
/// The terrain is regenerated (TerrainDetail::Full) whenever an edit, undo or redo changes the
/// document's TerrainBrief or its extent (prkos::terrainExtent, which follows the rest of the level in
/// 10 m steps); the buildings are then cast again in it. An edit that would make the terrain
/// too large to generate throws std::invalid_argument and changes nothing.
/// @code
///   foundry::EditSession session;
///   session.replace(prkos::LevelDocument::load("level.json"));
///   auto brief = session.document().terrain.value_or(prkos::TerrainBrief{});
///   brief.setParameter("arches", 3);
///   session.setTerrain(brief);                   // one undo step: new rock, the buildings in it
///   const auto& rock = session.terrain();        // what the canvas paints
///   session.undo();                              // the previous rock is back
/// @endcode
class EditSession {
public:
    /// @brief Open a validated document, clear history and establish a clean save point.
    /// @param saved False for a level that lies in no file yet: it counts as unsaved work (dirty()).
    /// @throws std::invalid_argument for a document that is not valid, or whose rock is too large: the
    /// published one stays.
    void replace(prkos::LevelDocument document, bool saved = true);
    /// @brief Load a sample as a single undoable authored edit. The caller retains its current file
    /// association.
    void useExample(prkos::LevelDocument sample);
    /// @brief Translate a building room, tunnel or platform by a finite world-metre displacement.
    void translate(const prkos::Id& id, prkos::WorldPoint delta);
    /// @brief Delete a building room, tunnel or platform, a lamp, or a terrain line, and its interpreted
    /// settings (the openings decided for a building room or tunnel and the lamps in a room too).
    void erase(const prkos::Id& id);
    /// @brief Draw a room of the level's cast buildings (prkos/procgen/buildings) as one undo step.
    /// @return Its new identifier.
    /// @throws std::invalid_argument for a rectangle without width or height.
    prkos::Id addBuildingRoom(prkos::Bounds bounds);
    /// @brief Move or resize a building room as one undo step. Moved (its size kept), its windows go with it.
    /// @throws std::invalid_argument for an unknown room or a rectangle without width or height.
    void setBuildingRoom(const prkos::Id& id, prkos::Bounds bounds);
    /// @brief Set the windows of a building room or tunnel as one undo step.
    /// @param amend Fold this change into the latest undo step, as a slider does while it is held:
    /// undo then returns to the state before the whole gesture.
    /// @throws std::invalid_argument for an unknown owner or a window the level document refuses.
    void setBuildingWindows(const prkos::Id& id, std::vector<prkos::buildings::Window> windows,
                            bool amend = false);
    /// @brief Set whether a building room is set into the terrain (prkos::buildings::Room::terrainMasking)
    /// as one undo step: on, its envelope takes the rock; off, the rock stays whole over it.
    /// @throws std::invalid_argument for an unknown room.
    void setBuildingRoomMasking(const prkos::Id& id, bool masking);
    /// @brief Set how many creatures live in a building room (prkos::buildings::Room::inhabitants) as one
    /// undo step; nothing: the level does not say.
    /// @throws std::invalid_argument for an unknown room, or a number below 0 or over mostInhabitants.
    void setBuildingRoomInhabitants(const prkos::Id& id, std::optional<int> inhabitants);
    /// @brief Draw a tunnel of the level's buildings as one undo step. Its identifier is replaced by a
    /// new one.
    /// @return Its new identifier.
    /// @throws std::invalid_argument for a tunnel outside the ranges Foundry offers (Tunnel::valid).
    prkos::Id addBuildingTunnel(prkos::buildings::Tunnel tunnel);
    /// @brief Change a building tunnel (the one with its identifier): its path, widths or settings. Where
    /// the path changes, the entrances decided for it go where it now passes again (their `at` is
    /// forgotten); closed ones stay closed. Moved as a whole, its windows go with it (carryWindows()).
    /// @param amend As for setBuildingWindows().
    /// @throws std::invalid_argument for an unknown tunnel, or one outside the ranges Foundry offers.
    void setBuildingTunnel(const prkos::buildings::Tunnel& tunnel, bool amend = false);
    /// @brief Draw a platform of the level's buildings as one undo step: its slab, its joints and its
    /// supports are cast with them. Its identifier is replaced by a new one.
    /// @return Its new identifier.
    /// @throws std::invalid_argument for a platform outside the ranges Foundry offers (Platform::valid).
    prkos::Id addBuildingPlatform(prkos::buildings::Platform platform);
    /// @brief Change a building platform (the one with its identifier): its line or settings, its supports
    /// with them, in one undo step.
    /// @param amend As for setBuildingWindows().
    /// @throws std::invalid_argument for an unknown platform, or one outside the ranges Foundry offers.
    void setBuildingPlatform(const prkos::buildings::Platform& platform, bool amend = false);
    /// @brief Hang a lamp in a room as one undo step. Its identifier is replaced by a new one.
    /// @return Its new identifier.
    /// @throws std::invalid_argument for a lamp that is not valid (Lamp::valid) or whose room does not exist.
    prkos::Id addLamp(prkos::lightFixtures::Lamp lamp);
    /// @brief Change a lamp (the one with its identifier). Where only its colours or its light change,
    /// nothing is cast again.
    /// @param amend As for setBuildingWindows().
    /// @throws std::invalid_argument for an unknown lamp, one that is not valid or whose room does not exist.
    void setLamp(const prkos::lightFixtures::Lamp& lamp, bool amend = false);
    /// @brief Change how the level's buildings are cast.
    /// @param amend As for setBuildingWindows().
    /// @throws std::invalid_argument when a value is outside its range (prkos::buildings::Style::valid).
    void setBuildingStyle(const prkos::buildings::Style& style, bool amend = false);
    /// @brief Change the planting policy as one undoable edit without recasting terrain.
    void setVegetation(const prkos::LevelVegetation& settings);
    /// @brief Change what the level's buildings are cast from: only how they look, so nothing is cast again.
    /// @param amend As for setBuildingWindows().
    /// @throws std::invalid_argument when a value is outside its range (prkos::buildings::Material::valid).
    void setBuildingMaterial(const prkos::buildings::Material& material, bool amend = false);
    /// @brief Decide an opening of the level's buildings as one undo step: move, resize, close or add
    /// one (prkos::buildings::Opening). Replaces the decision at the same place.
    /// @throws std::invalid_argument for an opening the level document refuses.
    void setBuildingOpening(const prkos::buildings::Opening& opening);
    /// @brief Forget the decision at an opening's place as one undo step: a proposal is proposed again,
    /// an opening the designer added goes. Nothing happens where nothing was decided.
    void clearBuildingOpening(const prkos::buildings::Opening& place);
    /// @return The buildings cast from the published revision's building rooms, tunnels and platforms,
    /// generated again only when its rooms, tunnels, platforms, style, openings, walking lines or rock
    /// change; supports whose outline stays keep their surface. Borrowed until the next edit, undo or redo.
    const std::vector<prkos::buildings::Building>& buildings() const {
        return cast;
    }
    /// @return The lamps cast into those buildings, one for every lamp of the document in its order. Borrowed
    /// as buildings() is.
    const std::vector<prkos::lightFixtures::CastLamp>& lamps() const {
        return hung;
    }
    /// @return What characters meet (prkos::BuiltGround): the terrain's walking lines and solid less what the
    /// buildings take of the rock, and the buildings' floors and solid.
    /// Made again with the buildings; borrowed until the next edit, undo or redo. Empty before a document.
    const prkos::BuiltGround& builtGround() const {
        static const prkos::BuiltGround none(prkos::GroundSurvey{}, {});
        return built ? *built : none;
    }
    /// @brief What an editor shows while a gesture lasts.
    struct Draft {
        std::vector<prkos::buildings::Building> buildings;
        std::vector<prkos::lightFixtures::CastLamp> lamps; ///< Hung in them, as lamps() is.
    };
    /// @return The buildings as they would be cast from these parts with the published style, walking
    /// lines and rock, quickly: supports in outline (prkos::buildings::Surroundings::draft); the published
    /// lamps in them.
    Draft draftBuildings(std::span<const prkos::buildings::Room> rooms,
                         std::span<const prkos::buildings::Opening> openings,
                         std::span<const prkos::buildings::Tunnel> tunnels,
                         std::span<const prkos::buildings::Platform> platforms) const;
    /// @return The published buildings with a lamp in place of the one with its identifier, or beside the
    /// others, last, where there is none. Published afterwards, it is not cast again.
    Draft draftLamp(const prkos::lightFixtures::Lamp& lamp) const;
    /// @return Milliseconds spent on casting the lamps of the latest transaction.
    double lampsMs() const {
        return hangingMs;
    }
    /// @return A number that rises whenever buildings() are cast or their lamps hung anew: while it stays,
    /// what was made of them still holds, whatever else of the level an edit changed.
    std::uint64_t castRevision() const {
        return casts;
    }
    /// @return Where characters walk outside the buildings, as the buildings were cast with: the
    /// terrain's walking lines. Borrowed as buildings() is.
    const std::vector<prkos::Path>& buildingGround() const {
        return castGround;
    }
    /// @brief Translate all selected authored owners by the same metric displacement in one transaction.
    void translateMany(const std::set<prkos::Id>& owners, prkos::WorldPoint delta);
    /// @brief Add, change or remove (nullopt) the level's terrain brief as one undoable edit.
    /// @throws std::invalid_argument when the brief is invalid (see prkos::TerrainBrief::validate) or
    /// its extent too large.
    void setTerrain(std::optional<prkos::TerrainBrief> brief);
    /// @brief Change how the level is seen (view angle and sun) as one undoable edit. The terrain is built
    /// for its view, so it is generated again unless a matching one was offered.
    /// @throws std::invalid_argument when the view is outside its limits.
    void setPerspective(const prkos::Perspective& view);
    /// @brief Hand over a Full terrain generated on another thread, so the edit that sets its brief does
    /// not generate it again. Ignored by edits whose brief, view or extent differs.
    /// @code
    ///   worker.request(brief, prkos::TerrainDetail::Full, session.terrain(), view,
    ///   document.contentBounds());
    ///   // ... later, when the worker has finished:
    ///   session.offerTerrain(worker.take());
    ///   session.setTerrain(brief);                    // immediate: no generation here
    /// @endcode
    void offerTerrain(std::shared_ptr<const prkos::LevelTerrain> terrain) {
        offered = std::move(terrain);
    }
    /// @return The terrain of the published revision, or null when the level has none.
    const std::shared_ptr<const prkos::LevelTerrain>& terrain() const {
        return rock;
    }
    /// @return True when a previous or subsequent state was restored.
    bool undo();
    /// @return True when the next undone revision was reapplied.
    bool redo();
    /// @return Whether history contains an earlier authored state.
    bool canUndo() const {
        return !past.empty();
    }
    /// @return Whether history contains a discarded state that can be restored.
    bool canRedo() const {
        return !future.empty();
    }
    /// @brief Mark the current revision as successfully saved.
    void markSaved() {
        savedRevision = revision;
    }
    /// @return Stable session-local identity of the current authored snapshot, including restored history.
    std::uint64_t currentRevision() const {
        return revision;
    }
    /// @return Whether the current revision differs from the last successful open or save.
    bool dirty() const {
        return savedRevision != revision;
    }
    /// @return Borrowed authored data, valid until the next mutation.
    const prkos::LevelDocument& document() const {
        return current;
    }
    /// @return Milliseconds spent preparing the last transaction before the buildings are cast.
    double documentMs() const {
        return modificationMs;
    }

private:
    /// A building room moved or resized, and nothing else.
    struct MovedRoom {
        prkos::Id room;
        prkos::Bounds before, after;
    };
    struct Snapshot {
        std::unique_ptr<prkos::LevelDocument> document;

        std::uint64_t revision;
        std::shared_ptr<const std::filesystem::path> archive{};
        std::optional<MovedRoom> moved{}; ///< Instead of a document, where it is all that changed.
    };
    /// Older authored snapshots spill to private, session-owned temporary files; undo never evicts them.
    /// Restore reads and validates before changing live state. Archive lifetime follows its history entry.
    void prepareHistory(std::vector<Snapshot>& history);
    std::shared_ptr<const std::filesystem::path> historyDirectory;
    static void reserveSnapshot(std::vector<Snapshot>& history);
    /// @param movedRoom The building room whose bounds are all that changes, if that is so.
    void edit(const std::function<void(prkos::LevelDocument&)>& operation, const prkos::Id& movedRoom = {},
              bool amend = false);
    bool restore(std::vector<Snapshot>& from, std::vector<Snapshot>& to);
    prkos::LevelDocument current;
    /// @return The terrain of a document: the published one when its brief, view and extent are unchanged.
    std::shared_ptr<const prkos::LevelTerrain> terrainOf(const prkos::LevelDocument& document) const;
    std::shared_ptr<const prkos::LevelTerrain> rock, offered;
    /// @brief Cast the current document's buildings again if their rooms, tunnels, style, openings or
    /// walking lines changed.
    void refreshBuildings();
    std::vector<prkos::buildings::Building> cast;
    std::vector<prkos::buildings::Room> castRooms; ///< What `cast` was generated from.
    std::vector<prkos::buildings::Tunnel> castTunnels;
    std::vector<prkos::buildings::Platform> castPlatforms;
    std::shared_ptr<const prkos::LevelTerrain> castRock; ///< Kept, so that its address is not reused.
    std::uint64_t castRockRevision{}, castWith{}; ///< The rock's revision, and the one `cast` was made with.
    /// @return The rock and what was cast before, for prkos::buildings::generate.
    prkos::buildings::Surroundings surroundings(bool draft) const;
    prkos::buildings::Style castStyle{};
    std::vector<prkos::buildings::Opening> castOpenings;
    std::vector<prkos::Path> castGround;
    std::optional<prkos::BuiltGround> built; ///< Of `cast` and the rock it was made with.
    /// @brief Hang the published lamps in `cast`.
    void hangLamps();
    std::vector<prkos::lightFixtures::CastLamp> hung;
    mutable std::vector<prkos::lightFixtures::CastLamp>
        tried; ///< Of the latest draft, to be taken as they are.
    std::uint64_t casts{};
    double hangingMs{};
    std::vector<Snapshot> past, future;
    std::uint64_t revision{}, savedRevision{}, sequence{}; ///< The first document has revision 1.
    double modificationMs{};
};
} // namespace foundry
