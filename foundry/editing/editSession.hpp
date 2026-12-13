/// @file
/// @brief Native authoring transactions and history, independent of display or input devices.
#pragma once
#include "riot/level/constructionIslands.hpp"
#include "riot/level/geologicalPlan.hpp"
#include <functional>
namespace foundry {
/// @brief Owns one working document, its derived islands and authored-only undo states.
/// @details Each edit validates and builds before publication. A failed edit leaves the current
/// document and history intact. Only the editor thread accesses this object.
class EditSession {
public:
    enum class MorphologyScope { Document, Brush, Formation };
    /// @brief Fully validated candidate. Mesh pointers borrow immutable cache entries; revision guards
    /// publication.
    class MorphologyPreview {
    public:
        /// @return Candidate geometry for display until the originating session changes revision.
        const auto& geometry() const {
            return islands;
        }
        const auto& measurements() const {
            return stats;
        }
        bool validFor(const EditSession& session) const {
            return origin == &session && revision == session.currentRevision();
        }

    private:
        friend class EditSession;
        explicit MorphologyPreview(const EditSession& session)
            : origin(&session), revision(session.currentRevision()), document(session.document()),
              islands(session.islands()) {}
        const EditSession* origin;
        std::uint64_t revision;
        riot::LevelDocument document;
        riot::ConstructionIslands islands;
        riot::UpdateStats stats;
    };
    /// @brief Fit a preference change against the current cache without changing history or the displayed
    /// result.
    MorphologyPreview previewMorphology(MorphologyScope scope, const riot::organic::Id& walk,
                                        std::optional<riot::TerrainMorphology> choice) const;
    /// @brief Commit one current preview in one undo step. Reject superseded revisions.
    void commitMorphology(MorphologyPreview preview);
    /// @brief Pin or release every walk carried by the selected connected formation.
    void lockFormation(const riot::organic::Id& walk, bool lock);
    /// @brief Open a validated document, clear history and establish a clean save point.
    void replace(riot::LevelDocument document);
    /// @brief Load a sample as a single undoable authored edit. The caller retains its current file
    /// association.
    void useExample(riot::LevelDocument sample);
    /// @brief Assign selected walks to one generator as a single undoable edit.
    void assignGenerator(const std::set<riot::organic::Id>& owners, riot::SurfaceGenerator generator);
    /// @brief Switch the authored generator and its geological substrate in one undoable edit.
    /// @param upgradeComposition Opt in to contextual composition on an existing saved landscape.
    void setGeology(bool enabled, double bedrockY, bool upgradeComposition = false);
    /// @return Borrowed geological owners, support decisions and unresolved walks for the current revision.
    const riot::legacyTerrain::GeologicalPlan& geology() const {
        return cache.geology();
    }
    /// @return The published metric tread for picking and measurement, or null for an unknown owner.
    const riot::organic::Ring* walkProfile(const riot::organic::Id& id) const;
    /// @brief Set a measured space classification by boundary identity. Empty restores inference.
    void classifySpace(const std::string& key, const std::string& classification);
    /// @brief Explicitly reconnect a stale spatial classification to one selected boundary in one undo step.
    void rebindSpace(const std::string& previous, const std::string& replacement);
    /// @brief Set the survey's vertical datum in metres, without supplying a physical foundation.
    void setFoundationY(double metres);
    /// @brief Create an open metric tread. Points must progress left to right.
    riot::organic::Id addSurface(riot::organic::Ring points,
                                 std::optional<riot::SurfaceGenerator> generator = {});
    /// @brief Define an explicit physical mounting point in world meters.
    void addAnchor(riot::WorldPoint point, const riot::organic::Id& owner = {});
    /// @brief Reserve an axis-aligned box of gameplay space in meters.
    void reserve(riot::organic::Bounds bounds);
    /// @brief Commit one gesture with the resulting vertices of an existing surface.
    void reshape(const riot::organic::Id& id, riot::organic::Ring points);
    /// @brief Translate an authored mount or reserved area by a finite world-metre displacement.
    void translate(const riot::organic::Id& id, riot::WorldPoint delta);
    /// @brief Delete an authored path, mount or reservation and its interpreted settings.
    void erase(const riot::organic::Id& id);
    /// @brief Create a metric functional region and commit its placement as one undoable gesture.
    /// @param excavate Request a reversible cut under the usual footing and walking-clearance rules.
    /// Only physical room envelopes support this intent.
    riot::organic::Id addRegion(riot::organic::Bounds bounds, std::string purpose = "hall",
                                bool spaceFirst = false, bool excavate = false);
    /// @return The recorded refusal for a conflicted room, or null. Borrowed until the next edit.
    const riot::architecture::Decision* roomPlacementIssue(const riot::organic::Id& owner) const;
    /// @brief Commit geometry and properties together as one undoable authored operation.
    void updateRegion(riot::architecture::Region region);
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
    /// @brief Change one appearance assignment in history without invoking structural or geological work.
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
              const riot::organic::Id& geometryOwner = {}, bool visualOnly = false,
              MorphologyPreview* prepared = nullptr, bool checkMorphology = false);
    static RestoreGeometry captureGeometry(const riot::LevelDocument& doc, const riot::organic::Id& owner);
    bool restore(std::vector<Snapshot>& from, std::vector<Snapshot>& to);
    riot::LevelDocument current;
    void rebuild(const riot::LevelDocument& document);

    riot::ConstructionIslands cache;
    std::vector<Snapshot> past, future;
    riot::UpdateStats latest;
    std::uint64_t revision{}, savedRevision{}, sequence{};
    double modificationMs{};
};
} // namespace foundry
