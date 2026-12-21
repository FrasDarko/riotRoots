#include "studio/previewWorker.hpp"

#include <algorithm>
#include <exception>

namespace michelsonMorley {
PreviewWorker::PreviewWorker(RunCallbacks callbacks)
    : run(std::move(callbacks)), thread([this] { loop(); }) {}

PreviewWorker::~PreviewWorker() {
    {
        std::lock_guard<std::mutex> l(lock);
        stopping = true;
    }
    wake.notify_all();
    thread.join();
}

std::uint64_t PreviewWorker::submit(PreviewRequest request) {
    std::uint64_t generation;
    {
        std::lock_guard<std::mutex> l(lock);
        generation = ++generations;
        waiting = std::move(request); // an older request not yet taken is dropped here
        waitingGeneration = generation;
    }
    wake.notify_all();
    return generation;
}

std::shared_ptr<const PreviewResult> PreviewWorker::latest() const {
    std::lock_guard<std::mutex> l(lock);
    return newest;
}

std::uint64_t PreviewWorker::submitted() const {
    std::lock_guard<std::mutex> l(lock);
    return generations;
}

WorkerProgress PreviewWorker::progress() const {
    std::lock_guard<std::mutex> l(lock);
    return now;
}

std::int64_t PreviewWorker::reachedStep() const {
    std::lock_guard<std::mutex> l(lock);
    return newest ? newest->step : 0;
}

std::shared_ptr<const PreviewResult> PreviewWorker::waitFor(std::uint64_t generation,
                                                            std::chrono::milliseconds timeout) const {
    std::unique_lock<std::mutex> l(lock);
    published.wait_for(l, timeout, [&] { return newest && newest->generation >= generation; });
    return newest && newest->generation >= generation ? newest : nullptr;
}

void PreviewWorker::publish(std::shared_ptr<const PreviewResult> result) {
    {
        std::lock_guard<std::mutex> l(lock);
        // Generation order: a slow older request never replaces a newer result.
        if (!newest || result->generation >= newest->generation) {
            newest = std::move(result);
        }
    }
    published.notify_all();
}

void PreviewWorker::loop() {
    for (;;) {
        PreviewRequest request;
        std::uint64_t generation = 0;
        {
            std::unique_lock<std::mutex> l(lock);
            wake.wait(l, [&] { return stopping || waiting.has_value(); });
            if (stopping) {
                return;
            }
            request = std::move(*waiting);
            waiting.reset();
            generation = waitingGeneration;
            now = {.generation = generation,
                   .done = 0,
                   .total = 0,
                   .step = run.step(),
                   .replaying = false,
                   .busy = true};
        }
        try {
            process(request, generation);
        } catch (const std::exception& error) {
            // A broken input must not end the preview: report it as the result and wait for the next request.
            auto result = std::make_shared<PreviewResult>();
            result->generation = generation;
            result->step = run.step();
            result->error = error.what();
            publish(std::move(result));
        }
        ready = run.system() != nullptr;
        std::lock_guard<std::mutex> l(lock);
        now.busy = false;
        now.step = run.step();
    }
}

void PreviewWorker::process(const PreviewRequest& first, std::uint64_t firstGeneration) {
    PreviewRequest current = first;
    std::uint64_t generation = firstGeneration;
    bool replayed = false;
    auto adopt = [&](const PreviewRequest& r) {
        if (!r.scenario) {
            return;
        }
        // Inspect Lighting keeps the history the run has, whatever the request's scenario says.
        if (r.inspect && run.scenario() && r.scenario->historyKey() != run.historyKey()) {
            return;
        }
        replayed = run.setScenario(r.scenario) || replayed;
    };
    if (!current.scenario && !run.scenario()) {
        auto result = std::make_shared<PreviewResult>();
        result->generation = generation;
        result->error = "no scenario";
        publish(std::move(result));
        return;
    }
    adopt(current);
    std::uint64_t seenGeneration = 0, seenKey = 0;
    std::int64_t target = current.inspectOnly ? run.step() : std::max<std::int64_t>(0, current.targetStep);
    if (target < run.step()) {
        run.restart();
        replayed = true;
    }
    std::int64_t from = run.step();
    while (run.step() < target) {
        {
            std::lock_guard<std::mutex> l(lock);
            now.done = run.step() - from;
            now.total = target - from;
            now.step = run.step();
            now.replaying = replayed;
            if (stopping) {
                return;
            }
            if (waiting) {
                // A newer request: redirect when it keeps this history and its target is still ahead;
                // otherwise stop here (the loop takes it next).
                if (seenGeneration != waitingGeneration) {
                    seenGeneration = waitingGeneration;
                    seenKey = waiting->scenario ? waiting->scenario->historyKey() : 0;
                }
                const std::int64_t next = waiting->inspectOnly ? run.step() : waiting->targetStep;
                const bool sameHistory = run.scenario() && seenKey == run.historyKey();
                if (!sameHistory || waiting->inspect || next < run.step()) {
                    return;
                }
                current = std::move(*waiting);
                waiting.reset();
                generation = waitingGeneration;
                now.generation = generation;
                target = next;
                from = run.step();
            }
        }
        if (current.scenario && current.scenario != run.scenario()) {
            run.setScenario(current.scenario); // same history: only its optical parts are new
        }
        if (run.step() >= target) {
            break; // redirected to the step it stands on
        }
        run.seek(run.step() + 1);
    }

    auto result = std::make_shared<PreviewResult>();
    result->generation = generation;
    result->step = run.step();
    result->seconds = run.seconds();
    result->reachedTarget = run.step() == target;
    result->replayed = replayed;
    result->historyKey = run.historyKey();
    if (current.render) {
        result->frame = run.render(current.view, current.inspect.get());
    }
    result->stageReports = run.stageReports();
    result->notes = run.notes();
    result->applied = run.applied();
    publish(std::move(result));
}
} // namespace michelsonMorley
