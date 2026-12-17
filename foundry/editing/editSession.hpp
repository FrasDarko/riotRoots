/// @file
/// @brief Native authoring transactions and history, independent of display or input devices.
#pragma once
#include "riot/level/constructionIslands.hpp"
#include "riot/level/levelTerrain.hpp"
#include <functional>
namespace foundry {
/// @brief Owns one working document, its generated terrain and islands, and authored-only undo states.
/// @details Each edit validates and builds before publication. A failed edit leaves the current
/// document and history intact. Only the editor thread accesses this object.
///
/// The terrain is regenerated (TerrainDetail::Full) whenever an edit, undo or redo changes the
/// document's TerrainBrief or its extent (riot::terrainExtent, which follows the rest of the level in
/// 10 m steps); the islands are then rebuilt on its ground survey. An edit that would make the terrain
/// too large to generate throws std::invalid_argument and changes nothing.
/// @code
///   foundry::EditSession session;
///   session.replace(riot::LevelDocument::load("level.json"));
///   auto brief = session.document().terrain.value_or(riot::TerrainBrief{});
///   brief.setParameter("arches", 3);
///   session.setTerrain(brief);                   // one undo step: new rock, islands on its ground
///   const auto& rock = session.terrain();        // what the canvas paints
///   session.undo();                              // the previous rock is back
/// @endcode
class EditSession {
public:
    /// @brief Open a validated document, clear history and establish a clean save point.
    void replace(riot::LevelDocument document);
    /// @brief Load a sample as a single undoable authored edit. The caller retains its current file
    /// association.
    void useExample(riot::LevelDocument sample);
    /// @return The published metric tread for picking and measurement, or null for an unknown owner.
    const riot::organic::Ring* walkProfile(const riot::organic::Id& id) const;
    /// @brief Set a measured space classification by boundary identity. Empty restores inference.
    void classifySpace(const std::string& key, const std::string& classification);
    /// @brief Explicitly reconnect a stale spatial classification to one selected boundary in one undo step.
    void rebindSpace(const std::string& previous, const std::string& replacement);
    /// @brief Set the survey's vertical datum in metres, without supplying a physical foundation.
    void setFoundationY(double metres);
    /// @brief Create an open metric tread. Points must progress left to right.
    riot::organic::Id addSurface(riot::organic::Ring points);
    /// @brief Define an explicit physical mounting point in world meters.
    void addAnchor(riot::WorldPoint point, const riot::organic::Id& owner = {});
    /// @brief Reserve an axis-aligned box of gameplay space in meters.
    void reserve(riot::organic::Bounds bounds);
    /// @brief Commit one gesture with the resulting vertices of an existing surface.
    void reshape(const riot::organic::Id& id, riot::organic::Ring points);
    /// @brief Translate an authored mount or reserved area by a finite world-metre displacement.
    void translate(const riot::organic::Id& id, riot::WorldPoint delta);
    /// @brief Delete an authored path, mount, reservation, region, building room or terrain line and its
    /// interpreted settings (a building room's openings too).
    void erase(const riot::organic::Id& id);
    /// @brief Create a metric functional region and commit its placement as one undoable gesture.
    /// @param spaceFirst Create a physical room envelope instead of a framed region.
    riot::organic::Id addRegion(riot::organic::Bounds bounds, std::string purpose = "hall",
                                bool spaceFirst = false);
    /// @return The recorded refusal for a conflicted region, or for a framed region drawn over a room,
    /// or null. Borrowed until the next edit.
    const riot::architecture::Decision* roomPlacementIssue(const riot::organic::Id& owner) const;
    /// @brief Commit geometry and properties together as one undoable authored operation.
    /// @param amend Fold this change into the latest undo step, as a slider does while it is held:
    /// undo then returns to the state before the whole gesture.
    void updateRegion(riot::architecture::Region region, bool amend = false);
    /// @brief Draw a room of the level's cast buildings (riot/procgen/buildings) as one undo step.
    /// @return Its new identifier.
    /// @throws std::invalid_argument for a rectangle without width or height.
    riot::organic::Id addBuildingRoom(riot::organic::Bounds bounds);
    /// @brief Move or resize a building room as one undo step.
    /// @throws std::invalid_argument for an unknown room or a rectangle without width or height.
    void setBuildingRoom(const riot::organic::Id& id, riot::organic::Bounds bounds);
    /// @brief Change how the level's buildings are cast.
    /// @param amend As for updateRegion.
    /// @throws std::invalid_argument when a value is outside its range (riot::buildings::Style::valid).
    void setBuildingStyle(const riot::buildings::Style& style, bool amend = false);
    /// @brief Decide an opening of the level's buildings as one undo step: move, resize, close or add
    /// one (riot::buildings::Opening). Replaces the decision at the same place.
    /// @throws std::invalid_argument for an opening the level document refuses.
    void setBuildingOpening(const riot::buildings::Opening& opening);
    /// @brief Forget the decision at an opening's place as one undo step: a proposal is proposed again,
    /// an opening the designer added goes. Nothing happens where nothing was decided.
    void clearBuildingOpening(const riot::buildings::Opening& place);
    /// @return The buildings cast from the published revision's building rooms, generated again only
    /// when its rooms, style, openings or walking lines change. Borrowed until the next edit, undo or
    /// redo.
    const std::vector<riot::buildings::Building>& buildings() const {
        return cast;
    }
    /// @return Where characters walk outside the buildings, as the buildings were cast with: the
    /// terrain's walking lines and the authored paths. Borrowed as buildings() is.
    const std::vector<riot::Path>& buildingGround() const {
        return castGround;
    }
    /// @brief Set a generated tunnel's settings (LevelDocument::tunnels); the defaults clear them.
    /// @param amend As for updateRegion.
    void setTunnel(const riot::organic::Id& tunnel, riot::TunnelEdit settings, bool amend = false);
    /// @brief Set or clear a local, stable facade field correction. An empty role restores automatic
    /// selection.
    void correctField(const riot::organic::Id& field, std::string role);
    /// @brief Set a lock, optional aperture suppression or opening variation atomically with its role.
    /// @details Empty role and default choice restore Auto. Missing owners retain their authored exceptions.
    void setFieldChoice(const riot::organic::Id& field, std::string role,
                        riot::architecture::FieldChoice choice);
    /// @brief Update one route's supported depth, curvature, local seed and physical bearing settings.
    void configureSurface(const riot::organic::Id& owner, riot::SurfaceSettings settings);
    /// @brief Set the collision or architectural plane of an authored reservation.
    void setReservationLayer(const riot::organic::Id& owner, std::string layer);
    /// @brief Insert before the given index or remove the vertex. Coordinates are in world metres.
    void editVertex(const riot::organic::Id& owner, size_t index, std::optional<riot::WorldPoint> position);
    /// @brief Translate all selected authored owners by the same metric displacement in one transaction.
    void translateMany(const std::set<riot::organic::Id>& owners, riot::WorldPoint delta);
    /// @brief Change the global generation seed.
    void setSeed(std::uint32_t seed);
    /// @brief Add, change or remove (nullopt) the level's terrain brief as one undoable edit.
    /// @throws std::invalid_argument when the brief is invalid (see riot::TerrainBrief::validate) or
    /// its extent too large.
    void setTerrain(std::optional<riot::TerrainBrief> brief);
    /// @brief Change how the level is seen (view angle and sun) as one undoable edit. The terrain is built
    /// for its view, so it is generated again unless a matching one was offered.
    /// @throws std::invalid_argument when the view is outside its limits.
    void setPerspective(const riot::Perspective& view);
    /// @brief Hand over a Full terrain generated on another thread, so the edit that sets its brief does
    /// not generate it again. Ignored by edits whose brief, view or extent differs.
    /// @code
    ///   worker.request(brief, riot::TerrainDetail::Full, session.terrain(), view, document.contentBounds());
    ///   // ... later, when the worker has finished:
    ///   session.offerTerrain(worker.take());
    ///   session.setTerrain(brief);                    // immediate: no generation here
    /// @endcode
    void offerTerrain(std::shared_ptr<const riot::LevelTerrain> terrain) {
        offered = std::move(terrain);
    }
    /// @return The terrain of the published revision, or null when the level has none.
    const std::shared_ptr<const riot::LevelTerrain>& terrain() const {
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
    const riot::LevelDocument& document() const {
        return current;
    }
    /// @return Borrowed cache of the currently published revision.
    const riot::ConstructionIslands& islands() const {
        return cache;
    }
    /// @brief Change one appearance assignment in history without invoking structural work.
    void assignSkin(riot::SkinScope scope, const riot::organic::Id& owner, const std::string& name);
    /// @return Exclusive stage measurements for the last committed edit.
    const riot::UpdateStats& stats() const {
        return latest;
    }
    /// @return Milliseconds spent preparing the last transaction before dependency analysis.
    double documentMs() const {
        return modificationMs;
    }

private:
    using RestoreGeometry = std::function<void(riot::LevelDocument&)>;
    struct GeometryStep {
        RestoreGeometry before, after;
    };
    struct Snapshot {
        std::unique_ptr<riot::LevelDocument> document;

        std::uint64_t revision;
        std::shared_ptr<const std::filesystem::path> archive{};
        std::shared_ptr<const GeometryStep> geometry{};
        bool visualOnly{};
    };
    /// Older authored snapshots spill to private, session-owned temporary files; undo never evicts them.
    /// Restore reads and validates before changing live state. Archive lifetime follows its history entry.
    void prepareHistory(std::vector<Snapshot>& history);
    std::shared_ptr<const std::filesystem::path> historyDirectory;
    static void reserveSnapshot(std::vector<Snapshot>& history);
    void edit(const std::function<void(riot::LevelDocument&)>& operation,
              const riot::organic::Id& geometryOwner = {}, bool visualOnly = false, bool amend = false);
    static RestoreGeometry captureGeometry(const riot::LevelDocument& doc, const riot::organic::Id& owner);
    bool restore(std::vector<Snapshot>& from, std::vector<Snapshot>& to);
    riot::LevelDocument current;
    /// @return The terrain of a document: the published one when its brief, view and extent are unchanged.
    std::shared_ptr<const riot::LevelTerrain> terrainOf(const riot::LevelDocument& document) const;
    void rebuild(const riot::LevelDocument& document, std::shared_ptr<const riot::LevelTerrain> terrain);
    std::shared_ptr<const riot::LevelTerrain> rock, offered;

    riot::ConstructionIslands cache;
    /// @brief Cast the current document's buildings again if their rooms, style, openings or walking
    /// lines changed.
    void refreshBuildings();
    std::vector<riot::buildings::Building> cast;
    std::vector<riot::buildings::Room> castRooms; ///< What `cast` was generated from.
    riot::buildings::Style castStyle{};
    std::vector<riot::buildings::Opening> castOpenings;
    std::vector<riot::Path> castGround;
    std::vector<Snapshot> past, future;
    riot::UpdateStats latest;
    std::uint64_t revision{}, savedRevision{}, sequence{};
    double modificationMs{};
};
} // namespace foundry
