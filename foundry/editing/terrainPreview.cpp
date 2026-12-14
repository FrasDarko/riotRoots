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

void TerrainPreview::request(const riot::TerrainBrief& brief, riot::TerrainDetail detail,
                             std::shared_ptr<const riot::LevelTerrain> previous,
                             const riot::Perspective& view) {
    {
        std::lock_guard lock(mutex);
        if (lastRequested && lastRequested->detail == detail && lastRequested->brief == brief &&
            lastRequested->view == view) {
            return;
        }
        waiting = Job{brief, view, detail, std::move(previous), ++requested};
        lastRequested = waiting;
        if (!worker.joinable()) {
            worker = std::thread([this] { work(); });
        }
    }
    wake.notify_one();
}

std::shared_ptr<const riot::LevelTerrain> TerrainPreview::take() {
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
        std::shared_ptr<const riot::LevelTerrain> terrain;
        std::string problem;
        try {
            terrain = riot::generateTerrain(job.brief, job.detail, job.previous.get(), job.view);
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
