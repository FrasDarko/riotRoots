#include "contactWorker.hpp"

#include <exception>
#include <utility>

namespace foundry {
ContactWorker::~ContactWorker() {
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

void ContactWorker::request(Level level) {
    {
        std::lock_guard lock(mutex);
        waiting = Job{std::move(level), ++requested};
        finished.reset();
        if (!worker.joinable()) {
            worker = std::thread([this] { work(); });
        }
    }
    wake.notify_one();
}

std::optional<ContactWorker::Done> ContactWorker::take() {
    std::lock_guard lock(mutex);
    if (!finished) {
        return std::nullopt;
    }
    taken = requested;
    return std::exchange(finished, std::nullopt);
}

bool ContactWorker::busy() const {
    std::lock_guard lock(mutex);
    return taken != requested;
}

void ContactWorker::work() {
    std::shared_ptr<const prkos::terrainContact::TerrainContact> last;
    prkos::buildings::Extruder extruder; // draws again only the buildings that changed

    std::unique_lock lock(mutex);
    for (;;) {
        wake.wait(lock, [this] { return stopping || waiting.has_value(); });
        if (stopping) {
            return;
        }
        const Job job = std::move(*waiting);
        waiting.reset();
        lock.unlock();
        const Level& level = job.level;
        Done done{level.terrain, nullptr, {}, {}, {}};
        try {
            done.contact = last = prkos::terrainContact::build({.scene = &level.terrain->scene,
                                                                .frontZ = level.terrain->frontZ,
                                                                .buildings = level.buildings,
                                                                .walks = level.walks,
                                                                .previous = last.get()});
            done.mesh = extruder.layers(level.buildings, level.style, level.view).front;
            done.shell = prkos::terrainContact::refineShell(done.mesh, *done.contact);
        } catch (const std::exception& error) {
            done = {level.terrain, nullptr, {}, {}, error.what()};
        }
        lock.lock();
        if (job.number == requested) {
            finished = std::move(done);
        }
    }
}
} // namespace foundry
