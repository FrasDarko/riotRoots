/// @file
/// @brief Native authoring transactions and history, independent of display or input devices.
#pragma once
#include "prkos/level/builtGround.hpp"
#include "prkos/level/constructionIslands.hpp"
#include "prkos/level/levelTerrain.hpp"
#include <functional>
#include <optional>
namespace foundry {
/// @brief Owns one working document, its generated terrain and islands, and authored-only undo states.
/// @details Each edit validates and builds before publication. A failed edit leaves the current
/// document and history intact. Only the editor thread accesses this object.
///
/// The terrain is regenerated (TerrainDetail::Full) whenever an edit, undo or redo changes the
/// document's TerrainBrief or its extent (prkos::terrainExtent, which follows the rest of the level in
/// 10 m steps); the islands are then rebuilt on its ground survey. An edit that would make the terrain
/// too large to generate throws std::invalid_argument and changes nothing.
/// @code
///   foundry::EditSession session;
///   session.replace(prkos::LevelDocument::load("level.json"));
///   auto brief = session.document().terrain.value_or(prkos::TerrainBrief{});
///   brief.setParameter("arches", 3);
///   session.setTerrain(brief);                   // one undo step: new rock, islands on its ground
///   const auto& rock = session.terrain();        // what the canvas paints
///   session.undo();                              // the previous rock is back
/// @endcode
class EditSession {
public:
    /// @brief Open a validated document, clear history and establish a clean save point.
    void replace(prkos::LevelDocument document);
    /// @brief Load a sample as a single undoable authored edit. The caller retains its current file
    /// association.
    void useExample(prkos::LevelDocument sample);
    /// @return The published metric tread for picking and measurement, or null for an unknown owner.
    const prkos::organic::Ring* walkProfile(const prkos::organic::Id& id) const;
    /// @brief Set a measured space classification by boundary identity. Empty restores inference.
    void classifySpace(const std::string& key, const std::string& classification);
    /// @brief Explicitly reconnect a stale spatial classification to one selected boundary in one undo step.
    void rebindSpace(const std::string& previous, const std::string& replacement);
    /// @brief Set the survey's vertical datum in metres, without supplying a physical foundation.
    void setFoundationY(double metres);
    /// @brief Create an open metric tread. Points must progress left to right.
    prkos::organic::Id addSurface(prkos::organic::Ring points);
    /// @brief Define an explicit physical mounting point in world meters.
    void addAnchor(prkos::WorldPoint point, const prkos::organic::Id& owner = {});
    /// @brief Reserve an axis-aligned box of gameplay space in meters.
    void reserve(prkos::organic::Bounds bounds);
    /// @brief Commit one gesture with the resulting vertices of an existing surface.
    void reshape(const prkos::organic::Id& id, prkos::organic::Ring points);
    /// @brief Translate an authored mount or reserved area by a finite world-metre displacement.
    void translate(const prkos::organic::Id& id, prkos::WorldPoint delta);
    /// @brief Delete an authored path, mount, reservation, region, building room, tunnel or platform, or
    /// terrain line and its interpreted settings (the openings decided for a building room or tunnel too).
    void erase(const prkos::organic::Id& id);
    /// @brief Create a metric functional region and commit its placement as one undoable gesture.
    /// @param spaceFirst Create a physical room envelope instead of a framed region.
    prkos::organic::Id addRegion(prkos::organic::Bounds bounds, std::string purpose = "hall",
                                 bool spaceFirst = false);
    /// @return The recorded refusal for a conflicted region, or for a framed region drawn over a room,
    /// or null. Borrowed until the next edit.
    const prkos::architecture::Decision* roomPlacementIssue(const prkos::organic::Id& owner) const;
    /// @brief Commit geometry and properties together as one undoable authored operation.
    /// @param amend Fold this change into the latest undo step, as a slider does while it is held:
    /// undo then returns to the state before the whole gesture.
    void updateRegion(prkos::architecture::Region region, bool amend = false);
    /// @brief Draw a room of the level's cast buildings (prkos/procgen/buildings) as one undo step.
    /// @return Its new identifier.
    /// @throws std::invalid_argument for a rectangle without width or height.
    prkos::organic::Id addBuildingRoom(prkos::organic::Bounds bounds);
    /// @brief Move or resize a building room as one undo step. Moved (its size kept), its windows go with it.
    /// @throws std::invalid_argument for an unknown room or a rectangle without width or height.
    void setBuildingRoom(const prkos::organic::Id& id, prkos::organic::Bounds bounds);
    /// @brief Set the windows of a building room or tunnel as one undo step.
    /// @param amend As for updateRegion.
    /// @throws std::invalid_argument for an unknown owner or a window the level document refuses.
    void setBuildingWindows(const prkos::organic::Id& id, std::vector<prkos::buildings::Window> windows,
                            bool amend = false);
    /// @brief Set whether a building room is set into the terrain (prkos::buildings::Room::terrainMasking)
    /// as one undo step: on, its envelope takes the rock; off, the rock stays whole over it.
    /// @throws std::invalid_argument for an unknown room.
    void setBuildingRoomMasking(const prkos::organic::Id& id, bool masking);
    /// @brief Draw a tunnel of the level's buildings as one undo step. Its identifier is replaced by a
    /// new one.
    /// @return Its new identifier.
    /// @throws std::invalid_argument for a tunnel outside the ranges Foundry offers (Tunnel::valid).
    prkos::organic::Id addBuildingTunnel(prkos::buildings::Tunnel tunnel);
    /// @brief Change a building tunnel (the one with its identifier): its path, widths or settings. Where
    /// the path changes, the entrances decided for it go where it now passes again (their `at` is
    /// forgotten); closed ones stay closed. Moved as a whole, its windows go with it (carryWindows()).
    /// @param amend As for updateRegion.
    /// @throws std::invalid_argument for an unknown tunnel, or one outside the ranges Foundry offers.
    void setBuildingTunnel(const prkos::buildings::Tunnel& tunnel, bool amend = false);
    /// @brief Draw a platform of the level's buildings as one undo step: its slab, its joints and its
    /// supports are cast with them. Its identifier is replaced by a new one.
    /// @return Its new identifier.
    /// @throws std::invalid_argument for a platform outside the ranges Foundry offers (Platform::valid).
    prkos::organic::Id addBuildingPlatform(prkos::buildings::Platform platform);
    /// @brief Change a building platform (the one with its identifier): its line or settings, its supports
    /// with them, in one undo step.
    /// @param amend As for updateRegion.
    /// @throws std::invalid_argument for an unknown platform, or one outside the ranges Foundry offers.
    void setBuildingPlatform(const prkos::buildings::Platform& platform, bool amend = false);
    /// @brief Change how the level's buildings are cast.
    /// @param amend As for updateRegion.
    /// @throws std::invalid_argument when a value is outside its range (prkos::buildings::Style::valid).
    void setBuildingStyle(const prkos::buildings::Style& style, bool amend = false);
    /// @brief Change what the level's buildings are cast from: only how they look, so nothing is cast again.
    /// @param amend As for updateRegion.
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
    /// @return What characters meet (prkos::BuiltGround): the terrain's walking lines and solid less what the
    /// buildings take of the rock, the buildings' floors and solid, and the level's drawn paths as drawn.
    /// Made again with the buildings; borrowed until the next edit, undo or redo. Empty before a document.
    const prkos::BuiltGround& builtGround() const {
        static const prkos::BuiltGround none(prkos::GroundSurvey{}, {});
        return built ? *built : none;
    }
    /// @return The buildings as they would be cast from these parts with the published style, walking
    /// lines and rock, quickly: supports in outline (prkos::buildings::Surroundings::draft). What an editor
    /// shows while a gesture lasts.
    std::vector<prkos::buildings::Building>
    draftBuildings(std::span<const prkos::buildings::Room> rooms,
                   std::span<const prkos::buildings::Opening> openings,
                   std::span<const prkos::buildings::Tunnel> tunnels,
                   std::span<const prkos::buildings::Platform> platforms) const;
    /// @return Where characters walk outside the buildings, as the buildings were cast with: the
    /// terrain's walking lines and the authored paths. Borrowed as buildings() is.
    const std::vector<prkos::Path>& buildingGround() const {
        return castGround;
    }
    /// @brief Set a generated tunnel's settings (LevelDocument::tunnels); the defaults clear them.
    /// @param amend As for updateRegion.
    void setTunnel(const prkos::organic::Id& tunnel, prkos::TunnelEdit settings, bool amend = false);
    /// @brief Set or clear a local, stable facade field correction. An empty role restores automatic
    /// selection.
    void correctField(const prkos::organic::Id& field, std::string role);
    /// @brief Set a lock, optional aperture suppression or opening variation atomically with its role.
    /// @details Empty role and default choice restore Auto. Missing owners retain their authored exceptions.
    void setFieldChoice(const prkos::organic::Id& field, std::string role,
                        prkos::architecture::FieldChoice choice);
    /// @brief Update one route's supported depth, curvature, local seed and physical bearing settings.
    void configureSurface(const prkos::organic::Id& owner, prkos::SurfaceSettings settings);
    /// @brief Set the collision or architectural plane of an authored reservation.
    void setReservationLayer(const prkos::organic::Id& owner, std::string layer);
    /// @brief Insert before the given index or remove the vertex. Coordinates are in world metres.
    void editVertex(const prkos::organic::Id& owner, size_t index, std::optional<prkos::WorldPoint> position);
    /// @brief Translate all selected authored owners by the same metric displacement in one transaction.
    void translateMany(const std::set<prkos::organic::Id>& owners, prkos::WorldPoint delta);
    /// @brief Change the global generation seed.
    void setSeed(std::uint32_t seed);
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
    /// @return Borrowed cache of the currently published revision.
    const prkos::ConstructionIslands& islands() const {
        return cache;
    }
    /// @brief Change one appearance assignment in history without invoking structural work.
    void assignSkin(prkos::SkinScope scope, const prkos::organic::Id& owner, const std::string& name);
    /// @return Exclusive stage measurements for the last committed edit.
    const prkos::UpdateStats& stats() const {
        return latest;
    }
    /// @return Milliseconds spent preparing the last transaction before dependency analysis.
    double documentMs() const {
        return modificationMs;
    }

private:
    using RestoreGeometry = std::function<void(prkos::LevelDocument&)>;
    struct GeometryStep {
        RestoreGeometry before, after;
    };
    struct Snapshot {
        std::unique_ptr<prkos::LevelDocument> document;

        std::uint64_t revision;
        std::shared_ptr<const std::filesystem::path> archive{};
        bool
            regionsAside{}; ///< The archived document had its regions set aside, which its file does not say.
        std::shared_ptr<const GeometryStep> geometry{};
        bool visualOnly{};
    };
    /// Older authored snapshots spill to private, session-owned temporary files; undo never evicts them.
    /// Restore reads and validates before changing live state. Archive lifetime follows its history entry.
    void prepareHistory(std::vector<Snapshot>& history);
    std::shared_ptr<const std::filesystem::path> historyDirectory;
    static void reserveSnapshot(std::vector<Snapshot>& history);
    void edit(const std::function<void(prkos::LevelDocument&)>& operation,
              const prkos::organic::Id& geometryOwner = {}, bool visualOnly = false, bool amend = false);
    static RestoreGeometry captureGeometry(const prkos::LevelDocument& doc, const prkos::organic::Id& owner);
    bool restore(std::vector<Snapshot>& from, std::vector<Snapshot>& to);
    prkos::LevelDocument current;
    /// @return The terrain of a document: the published one when its brief, view and extent are unchanged.
    std::shared_ptr<const prkos::LevelTerrain> terrainOf(const prkos::LevelDocument& document) const;
    void rebuild(const prkos::LevelDocument& document, std::shared_ptr<const prkos::LevelTerrain> terrain);
    std::shared_ptr<const prkos::LevelTerrain> rock, offered;

    prkos::ConstructionIslands cache;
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
    std::vector<Snapshot> past, future;
    prkos::UpdateStats latest;
    std::uint64_t revision{}, savedRevision{}, sequence{};
    double modificationMs{};
};
} // namespace foundry
