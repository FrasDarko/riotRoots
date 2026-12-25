/// @file
/// @brief What the window shows while a level loads: a bar, what is being done, the share that is done and
/// how long it will still take.
/// @details The stages and their arithmetic are LoadProgress (view/loadProgress.hpp). The durations of each
/// level's last loading are kept in the player's preference folder; for the first loading of a level they
/// are estimated from its rooms. The generators run on a worker thread while this draws; what must stay on
/// the main thread shows its stage before it starts. An automated run keeps no durations.
///
/// @code
///   LoadingScreen loading(window, graphics, levelFile, !options.hidden);
///   std::unique_ptr<World> world = loading.wait(std::async(std::launch::async, [&] {
///       return std::make_unique<World>(levelFile, loading.listener(), loading.roomCounter());
///   }));
///   if (!world) { return 0; }                         // the window was closed
///   loading.begin(LoadStage::Characters);              // on the main thread, before the work
///   loading.report(painted / double(tiles));           // a stage that knows its share
///   loading.finish();
/// @endcode
#pragma once
#include "view/loadProgress.hpp"

#include "prkos/platform/graphicsDevice.hpp"
#include "prkos/platform/window.hpp"

#include <atomic>
#include <chrono>
#include <filesystem>
#include <functional>
#include <future>
#include <string>

namespace seedAndSprocket {
class LoadingScreen {
public:
    /// @param window,graphics Borrowed: must outlive this object.
    /// @param remembers Read and keep this level's durations. Automated runs leave the player's alone.
    LoadingScreen(prkos::platform::Window& window, prkos::platform::GraphicsDevice& graphics,
                  const std::filesystem::path& level, bool remembers);

    /// @return What a worker calls when it begins a stage. Safe from any thread while this object lives.
    std::function<void(LoadStage)> listener() {
        return [this](LoadStage stage) { announced = int(stage); };
    }
    /// @return What a worker calls with the number of the level's rooms. Safe like `listener`.
    std::function<void(std::size_t)> roomCounter() {
        return [this](std::size_t count) { rooms = int(count); };
    }
    /// @brief Draw until the worker is done. Rethrows what it threw.
    /// @return Its result; an empty one when the window was closed meanwhile.
    template <class Result> Result wait(std::future<Result> work) {
        while (work.wait_for(std::chrono::milliseconds(frameMs)) != std::future_status::ready) {
            if (!update()) {
                work.wait();
                return {};
            }
        }
        return work.get();
    }
    /// @brief A stage begins on the main thread.
    void begin(LoadStage stage);
    /// @brief The share of the current stage that is done; draws it.
    void report(double share);
    /// @brief Draw again while a stage on the main thread waits for a worker.
    void refresh() {
        draw();
    }
    /// @brief Loading has ended: log the durations and remember them.
    void finish();

private:
    static constexpr int frameMs = 16;
    static double now();
    /// @brief Take the worker's news and the window's events, and draw. @return False: closed.
    bool update();
    void draw();

    prkos::platform::Window& window;
    prkos::platform::GraphicsDevice& graphics;
    std::string level;
    std::filesystem::path memory; ///< Where this level's durations are kept; empty: nowhere.
    LoadProgress progress;
    std::atomic<int> announced{-1};
    std::atomic<int> rooms{-1};
    int taken = -1; ///< The last announced stage that `progress` knows of.
};
} // namespace seedAndSprocket
