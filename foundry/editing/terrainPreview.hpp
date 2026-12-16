/// @file
/// @brief Generates terrain on a background thread while the designer is still editing.
/// @details Dragging a curve point or a parameter slider changes the terrain brief many times a
/// second; a full generation takes a few hundred milliseconds. This worker runs one generation at a
/// time, always of the newest brief it was given: briefs requested while it is busy replace each
/// other, so it never falls behind the pointer. The editor shows the newest finished terrain until
/// the gesture is committed.
///
/// @code
///   foundry::TerrainPreview preview;
///   // every frame of a drag
///   preview.request(draftBrief, riot::TerrainDetail::Preview, shown, view, document.contentBounds());
///   if (auto terrain = preview.take()) {
///       shown = terrain;           // newer than the one on screen
///   }
///   // gesture cancelled
///   preview.cancel();
/// @endcode
///
/// All member functions belong to one thread (the editor's). The worker is joined by the
/// destructor; a generation in progress is finished first (well under a second).
#pragma once
#include "riot/level/levelTerrain.hpp"

#include <condition_variable>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

namespace foundry {
class TerrainPreview {
public:
    TerrainPreview() = default;
    ~TerrainPreview();
    TerrainPreview(const TerrainPreview&) = delete;
    TerrainPreview& operator=(const TerrainPreview&) = delete;

    /// @brief Generate this brief next, replacing a brief that is still waiting. Starts the worker on
    /// first use. A request that would give the same terrain as the last one is ignored.
    /// @param previous The terrain the result will replace (see riot::generateTerrain), or null.
    /// @param view The level's perspective the rock is built for.
    /// @param content The bounds of the level's other content: the ground reaches under it.
    void request(const riot::TerrainBrief& brief, riot::TerrainDetail detail,
                 std::shared_ptr<const riot::LevelTerrain> previous = nullptr,
                 const riot::Perspective& view = {}, const std::optional<riot::Bounds>& content = {});
    /// @return The newest terrain finished since the last call, or null.
    std::shared_ptr<const riot::LevelTerrain> take();
    /// @brief Forget the waiting brief and discard what is being generated now.
    void cancel();
    /// @return Whether a requested terrain has not been taken yet.
    bool busy() const;
    /// @return Why the last requested brief could not be generated; empty when it could.
    std::string error() const;

private:
    struct Job {
        riot::TerrainBrief brief;
        riot::Perspective view;
        std::optional<riot::Bounds> content;
        riot::TerrainDetail detail{};
        std::shared_ptr<const riot::LevelTerrain> previous;
        std::uint64_t number{};
    };
    void work();

    mutable std::mutex mutex;
    std::condition_variable wake;
    std::optional<Job> waiting;
    std::optional<Job> lastRequested;
    std::shared_ptr<const riot::LevelTerrain> finished;
    std::string failure;
    std::uint64_t requested{}, completed{};
    bool stopping{};
    std::thread worker;
};
} // namespace foundry
