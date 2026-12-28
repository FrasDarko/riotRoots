#include "atlas/rhizome/runner.hpp"
#include <algorithm>

namespace atlas::rhizome {
RunResult runCase(const Library& library, const CaseKey& key, Control& control) {
    RunResult result;
    result.key = key;
    const auto began = std::chrono::steady_clock::now();
    const auto* test = findTest(key.test);
    control.ticks = 0;
    try {
        if (!test) {
            throw CannotRun("there is no test " + key.test);
        }
        if (std::ranges::find(test->variants, key.variant) == test->variants.end()) {
            throw CannotRun(key.test + " has no variant " + key.variant);
        }
        result.version = test->version;
        result.status = Status::Running;
        Probe probe(library, result, control);
        test->run(probe);
        // A run that looked at nothing has proved nothing.
        const bool looked = !result.assertions.empty();
        const bool held = std::ranges::all_of(result.assertions, &Assertion::passed);
        result.status = looked && held ? Status::Passed : Status::Failed;
        if (!looked) {
            result.reason = "it checked nothing";
        }
    } catch (const CannotRun& e) {
        const bool broken = std::ranges::any_of(result.assertions, [](const auto& a) { return !a.passed; });
        result.status = broken ? Status::Failed : Status::Blocked;
        result.reason = e.what();
    } catch (const BrokenOff&) {
        result.status = Status::Aborted;
        result.reason = "broken off";
    } catch (const std::exception& e) {
        result.status = Status::Failed;
        result.reason = std::string("it threw: ") + e.what();
    }
    result.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
    return result;
}

Runner::Runner(const Library& library) : library_(library), thread_([this] { work(); }) {}
Runner::~Runner() {
    {
        const std::lock_guard guard(lock_);
        ending_ = true;
        control_.stop = true;
    }
    wake_.notify_all();
    thread_.join();
}

void Runner::start(std::vector<CaseKey> keys) {
    {
        const std::lock_guard guard(lock_);
        if (next_ >= queue_.size() && running_ == std::size_t(-1)) {
            queue_.clear();
            next_ = 0;
            began_ = std::chrono::steady_clock::now();
        }
        for (auto& key : keys) {
            const auto found = std::ranges::find(results_, key, &RunResult::key);
            const auto k = std::size_t(found - results_.begin());
            if (found == results_.end()) {
                results_.push_back({});
                results_.back().key = std::move(key);
            } else if (k == running_ || std::ranges::find(queue_.begin() + std::ptrdiff_t(next_),
                                                          queue_.end(), k) != queue_.end()) {
                continue; // it is about to run anyway
            } else {
                auto again = RunResult{};
                again.key = std::move(key);
                results_[k] = std::move(again);
            }
            queue_.push_back(k);
        }
        if (running_ == std::size_t(-1)) {
            control_.stop = false;
        }
        control_.hold = false;
    }
    wake_.notify_all();
}
void Runner::hold(bool on) {
    control_.hold = on;
    wake_.notify_all();
}
void Runner::stop() {
    const std::lock_guard guard(lock_);
    queue_.resize(std::min(queue_.size(), next_));
    control_.stop = running_ != std::size_t(-1);
    control_.hold = false;
}
void Runner::clear() {
    stop();
    const std::lock_guard guard(lock_);
    if (running_ == std::size_t(-1)) {
        results_.clear();
        queue_.clear();
        next_ = 0;
    }
}
void Runner::goOn() {
    std::vector<CaseKey> keys;
    read([&](const View& view) {
        for (const auto& result : view.results) {
            if (result.status == Status::Waiting || result.status == Status::Aborted) {
                keys.push_back(result.key);
            }
        }
    });
    start(std::move(keys));
}
bool Runner::busy() const {
    const std::lock_guard guard(lock_);
    return running_ != std::size_t(-1) || next_ < queue_.size();
}
void Runner::read(const std::function<void(const View&)>& look) const {
    const std::lock_guard guard(lock_);
    View view;
    view.results = results_;
    view.running = running_;
    view.waiting = queue_.size() - std::min(next_, queue_.size());
    view.ticks = control_.ticks;
    view.seconds = running_ != std::size_t(-1)
                       ? std::chrono::duration<double>(std::chrono::steady_clock::now() - began_).count()
                       : seconds_;
    for (const auto& result : results_) {
        ++view.count[std::size_t(result.status)];
    }
    look(view);
}

void Runner::work() {
    std::unique_lock guard(lock_);
    for (;;) {
        wake_.wait(guard, [&] { return ending_ || (next_ < queue_.size() && !control_.hold); });
        if (ending_) {
            return;
        }
        running_ = queue_[next_++];
        results_[running_].status = Status::Running;
        const auto key = results_[running_].key;
        control_.stop = false;
        guard.unlock();
        auto result = runCase(library_, key, control_);
        if (finished && result.status != Status::Aborted) {
            finished(result);
        }
        guard.lock();
        if (running_ < results_.size()) {
            results_[running_] = std::move(result);
        }
        running_ = std::size_t(-1);
        seconds_ = std::chrono::duration<double>(std::chrono::steady_clock::now() - began_).count();
        control_.stop = false;
    }
}
} // namespace atlas::rhizome
