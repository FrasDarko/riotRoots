/// @file
/// @brief A small background queue for the documents' slow work (reading and writing files, scanning the
/// library, validating with Aether, diffs), whose results are applied on the UI thread.
/// @details A job is two steps. The work runs on the queue's thread with what it captured (copies:
/// immutable inputs) and returns a completion; the completion runs later on the UI thread inside
/// `drain()`, in the order the jobs finished, and is the only part that may touch documents. A result that
/// is no longer wanted is recognised by a `Generation`: whoever submits asks for a new generation, the
/// work and the completion compare theirs with the current one, and a stale result is dropped (and stale
/// work may return early). A completion also finds its document by id, so a result that arrives after the
/// document closed touches nothing.
///
/// Jobs run one at a time in submission order (one thread), so a Save All that submits effects before the
/// scenes that use them also writes them in that order. `Mode::Manual` runs no thread: jobs wait until a
/// test runs them with `runPending` in any order it likes, which is how out-of-order results are tested.
/// Destroying the queue drops jobs that have not started, waits for the running one and never runs their
/// completions. The preview worker has its own thread and does not use this queue.
///
/// @code
///   using namespace michelsonMorley;
///   JobQueue jobs;                                           // starts its thread
///   auto generation = std::make_shared<Generation>();
///   const std::uint64_t mine = generation->advance();
///   jobs.submit("validate explosion", [text, generation, mine]() -> JobQueue::Completion {
///       if (!generation->isCurrent(mine)) { return {}; }     // superseded before it started
///       auto result = std::make_shared<Outcome>(validate(text));
///       return [result, generation, mine] { if (generation->isCurrent(mine)) { apply(*result); } };
///   });
///   jobs.drain();                                            // each frame, on the UI thread
/// @endcode
#pragma once
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace michelsonMorley {
/// @brief The latest request for one thing; each new request makes the older ones stale. Safe to share
/// between the UI thread (which advances it) and jobs (which only read it).
class Generation {
public:
    /// @return The new current generation.
    std::uint64_t advance() {
        return value.fetch_add(1) + 1;
    }
    std::uint64_t current() const {
        return value.load();
    }
    bool isCurrent(std::uint64_t generation) const {
        return value.load() == generation;
    }

private:
    std::atomic<std::uint64_t> value{0};
};

class JobQueue {
public:
    /// Runs on the UI thread inside `drain()`; may be empty (nothing to apply).
    using Completion = std::function<void()>;
    /// Runs on the job thread; must not touch documents; must not throw (an exception drops the result).
    using Work = std::function<Completion()>;

    enum class Mode {
        Thread, ///< One background thread runs the jobs in submission order.
        Manual  ///< No thread: `runPending` runs a chosen job on the calling thread (tests).
    };

    explicit JobQueue(Mode mode = Mode::Thread);
    ~JobQueue();
    JobQueue(const JobQueue&) = delete;
    JobQueue& operator=(const JobQueue&) = delete;

    /// @brief Queue work. `label` names it for the status bar and tests.
    void submit(std::string label, Work work);
    /// @brief Run the completions of finished jobs on the calling (UI) thread.
    /// @return How many ran.
    std::size_t drain();
    /// @brief Block until no job is waiting or running (Manual: runs every waiting job, oldest first,
    /// including those their completions do not submit). Completions still wait for `drain`.
    void waitIdle();
    /// @return Whether nothing waits, runs or waits to be drained.
    bool idle() const;
    /// @return Labels of the jobs that have not started, oldest first.
    std::vector<std::string> pendingLabels() const;
    /// @brief Manual mode: run the waiting job at `index` (0 the oldest) now. @return Whether one ran.
    bool runPending(std::size_t index = 0);
    /// @brief Drop the waiting jobs, wait for the running one, stop the thread. Completions never run.
    void shutdown();

private:
    struct Job {
        std::string label;
        Work work;
    };
    void run();
    void execute(Job& job);

    Mode mode;
    mutable std::mutex lock;
    std::condition_variable wake;
    std::condition_variable settled;
    std::deque<Job> waiting;
    std::vector<Completion> finished;
    bool running = false;
    bool stopping = false;
    std::thread thread;
};
} // namespace michelsonMorley
