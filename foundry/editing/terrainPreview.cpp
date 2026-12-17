#include "terrainPreview.hpp"

#include <exception>

namespace foundry {
TerrainPreview::~TerrainPreview() {
    {
        std::lock_guard lock(mutex);
        stopping = true;
        waiting.reset();
    }
    wake.notify_all();
    if (worker.joinable()) {
        worker.join();
    }
}

void TerrainPreview::request(const prkos::TerrainBrief& brief, prkos::TerrainDetail detail,
                             std::shared_ptr<const prkos::LevelTerrain> previous,
                             const prkos::Perspective& view, const std::optional<prkos::Bounds>& content) {
    {
        std::lock_guard lock(mutex);
        // Content matters only through the extent, which moves in whole blocks.
        if (lastRequested && lastRequested->detail == detail && lastRequested->brief == brief &&
            lastRequested->view == view &&
            prkos::terrainExtent(lastRequested->brief, lastRequested->content) ==
                prkos::terrainExtent(brief, content)) {
            return;
        }
        waiting = Job{brief, view, content, detail, std::move(previous), ++requested};
        lastRequested = waiting;
        if (!worker.joinable()) {
            worker = std::thread([this] { work(); });
        }
    }
    wake.notify_one();
}

std::shared_ptr<const prkos::LevelTerrain> TerrainPreview::take() {
    std::lock_guard lock(mutex);
    return std::move(finished);
}

void TerrainPreview::cancel() {
    std::lock_guard lock(mutex);
    waiting.reset();
    lastRequested.reset();
    finished.reset();
    completed = ++requested; // the job in progress, if any, is now stale
}

bool TerrainPreview::busy() const {
    std::lock_guard lock(mutex);
    return completed != requested || finished != nullptr;
}

std::string TerrainPreview::error() const {
    std::lock_guard lock(mutex);
    return failure;
}

void TerrainPreview::work() {
    std::unique_lock lock(mutex);
    for (;;) {
        wake.wait(lock, [this] { return stopping || waiting.has_value(); });
        if (stopping) {
            return;
        }
        Job job = std::move(*waiting);
        waiting.reset();
        lock.unlock();
        std::shared_ptr<const prkos::LevelTerrain> terrain;
        std::string problem;
        try {
            terrain =
                prkos::generateTerrain(job.brief, job.detail, job.previous.get(), job.view, job.content);
        } catch (const std::exception& error) {
            problem = error.what();
        }
        lock.lock();
        if (job.number > completed) {
            // Publish only what is newer than everything published or cancelled so far.
            completed = job.number;
            failure = std::move(problem);
            if (terrain) {
                finished = std::move(terrain);
            }
        }
    }
}
} // namespace foundry
