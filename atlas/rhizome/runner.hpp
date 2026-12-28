/// @file
/// @brief Runs cases one after the other on a thread of its own, each in a scene of its own.
/// @details Nothing of the game is touched and nobody waits: ATLAS reads what is done and asks for more. A
/// case that fails or throws ends alone; the next begins from nothing.
///
/// @code
///   Runner runner(library);
///   runner.start(package("quick"));
///   runner.hold(true);  runner.hold(false);  runner.stop();
///   runner.read([](const Runner::View& view) { ... view.results ... });
/// @endcode
#pragma once
#include "atlas/rhizome/catalog.hpp"
#include "atlas/rhizome/library.hpp"
#include <chrono>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace atlas::rhizome {
/// @brief Run one case here and now. Throws nothing.
RunResult runCase(const Library& library, const CaseKey& key, Control& control);

class Runner {
public:
    explicit Runner(const Library& library);
    ~Runner(); ///< Breaks off what runs.

    /// @brief Put cases behind those that wait. One that was run before runs again and replaces its result.
    void start(std::vector<CaseKey> keys);
    void hold(bool on);
    void stop(); ///< What runs is broken off, what waits stays Waiting and can be started again.
    void clear();
    /// @brief Everything that waits or was broken off.
    void goOn();
    bool busy() const;
    bool held() const {
        return control_.hold;
    }

    /// Called on the runner's thread with every result, in their order: for a report that is written as it
    /// goes.
    std::function<void(const RunResult&)> finished;

    struct View {
        std::span<const RunResult> results; ///< In the order the cases were first asked for.
        std::size_t running = std::size_t(-1);
        std::size_t waiting{};
        std::uint64_t ticks{}; ///< Of the case that runs.
        double seconds{};      ///< Since start().
        std::array<std::size_t, statusCount> count{};
    };
    /// @brief Look at the results. Keep it short: a case that ends waits for it.
    void read(const std::function<void(const View&)>& look) const;

private:
    void work();
    const Library& library_;
    mutable std::mutex lock_;
    std::condition_variable wake_;
    std::vector<RunResult> results_;
    std::vector<std::size_t> queue_; ///< Into results_, the next at `next_`.
    std::size_t next_{}, running_ = std::size_t(-1);
    Control control_;
    bool ending_{};
    std::chrono::steady_clock::time_point began_{};
    double seconds_{};
    std::thread thread_;
};
} // namespace atlas::rhizome
