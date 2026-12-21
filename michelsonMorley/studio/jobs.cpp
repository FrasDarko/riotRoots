#include "studio/jobs.hpp"

#include <utility>

namespace michelsonMorley {
JobQueue::JobQueue(Mode queueMode) : mode(queueMode) {
    if (mode == Mode::Thread) {
        thread = std::thread([this] { run(); });
    }
}

JobQueue::~JobQueue() {
    shutdown();
}

void JobQueue::submit(std::string label, Work work) {
    {
        std::lock_guard<std::mutex> guard(lock);
        if (stopping) {
            return;
        }
        waiting.push_back({std::move(label), std::move(work)});
    }
    wake.notify_one();
}

void JobQueue::execute(Job& job) {
    Completion completion;
    try {
        completion = job.work();
    } catch (...) {
        completion = {}; // the contract says work does not throw; if it does, its result is dropped
    }
    std::lock_guard<std::mutex> guard(lock);
    if (completion && !stopping) {
        finished.push_back(std::move(completion));
    }
}

void JobQueue::run() {
    for (;;) {
        Job job;
        {
            std::unique_lock<std::mutex> guard(lock);
            wake.wait(guard, [this] { return stopping || !waiting.empty(); });
            if (stopping) {
                return;
            }
            job = std::move(waiting.front());
            waiting.pop_front();
            running = true;
        }
        execute(job);
        {
            std::lock_guard<std::mutex> guard(lock);
            running = false;
        }
        settled.notify_all();
    }
}

std::size_t JobQueue::drain() {
    std::vector<Completion> ready;
    {
        std::lock_guard<std::mutex> guard(lock);
        ready.swap(finished);
    }
    for (Completion& completion : ready) {
        completion();
    }
    return ready.size();
}

void JobQueue::waitIdle() {
    if (mode == Mode::Manual) {
        while (runPending(0)) {
        }
        return;
    }
    std::unique_lock<std::mutex> guard(lock);
    settled.wait(guard, [this] { return stopping || (waiting.empty() && !running); });
}

bool JobQueue::idle() const {
    std::lock_guard<std::mutex> guard(lock);
    return waiting.empty() && !running && finished.empty();
}

std::vector<std::string> JobQueue::pendingLabels() const {
    std::lock_guard<std::mutex> guard(lock);
    std::vector<std::string> labels;
    for (const Job& job : waiting) {
        labels.push_back(job.label);
    }
    return labels;
}

bool JobQueue::runPending(std::size_t index) {
    if (mode != Mode::Manual) {
        return false;
    }
    Job job;
    {
        std::lock_guard<std::mutex> guard(lock);
        if (index >= waiting.size()) {
            return false;
        }
        job = std::move(waiting[index]);
        waiting.erase(waiting.begin() + std::ptrdiff_t(index));
    }
    execute(job);
    return true;
}

void JobQueue::shutdown() {
    {
        std::lock_guard<std::mutex> guard(lock);
        stopping = true;
        waiting.clear();
        finished.clear();
    }
    wake.notify_all();
    settled.notify_all();
    if (thread.joinable()) {
        thread.join();
    }
}
} // namespace michelsonMorley
