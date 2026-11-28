/// @file
/// @brief Native authoring transactions and history, independent of display or input devices.
#pragma once
#include "riot/constructionIslands.hpp"
#include <functional>
namespace foundry {
/// @brief Owns one working document, its derived islands and authored-only undo states.
/// @details Each edit validates and builds before publication. A failed edit leaves the current
/// document and history intact. Only the editor thread accesses this object.
class EditSession {
public:
    /// @brief Open a validated document, clear history and establish a clean save point.
    void replace(riot::LevelDocument document);
    /// @brief Create an open metric tread. Points must progress left to right.
    riot::organic::Id addSurface(riot::organic::Ring points);
    /// @brief Define an explicit physical mounting point in world meters.
    void addAnchor(riot::WorldPoint point);
    /// @brief Reserve an axis-aligned box of gameplay space in meters.
    void reserve(riot::organic::Bounds bounds);
    /// @brief Commit one gesture with the resulting vertices of an existing surface.
    void reshape(const riot::organic::Id& id, riot::organic::Ring points);
    /// @brief Translate an authored mount or reserved area by a finite world-metre displacement.
    void translate(const riot::organic::Id& id, riot::WorldPoint delta);
    /// @brief Delete an authored path, mount or reservation and its interpreted settings.
    void erase(const riot::organic::Id& id);
    /// @brief Create a freely sized metric functional region with an independent stable ID.
    riot::organic::Id addRegion(riot::organic::Bounds bounds);
    /// @brief Commit geometry and properties together as one undoable authored operation.
    void updateRegion(riot::architecture::Region region);
    /// @brief Set or clear a local, stable facade field correction. An empty role restores automatic
    /// selection.
    void correctField(const riot::organic::Id& field, std::string role);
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
    /// @return Exclusive stage measurements for the last committed edit.
    const riot::UpdateStats& stats() const {
        return latest;
    }
    /// @return Milliseconds spent preparing the last transaction before dependency analysis.
    double documentMs() const {
        return modificationMs;
    }

private:
    struct Snapshot {
        riot::LevelDocument document;
        std::uint64_t revision;
    };
    static void reserveSnapshot(std::vector<Snapshot>& history);
    void edit(const std::function<void(riot::LevelDocument&)>& operation);
    bool restore(std::vector<Snapshot>& from, std::vector<Snapshot>& to);
    riot::LevelDocument current;
    riot::ConstructionIslands cache;
    std::vector<Snapshot> past, future;
    riot::UpdateStats latest;
    std::uint64_t revision{}, savedRevision{}, sequence{};
    double modificationMs{};
};
} // namespace foundry
