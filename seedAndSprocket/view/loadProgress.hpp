/// @file
/// @brief How far the loading of a level is: its stage, the share that is done and the time that is left.
/// @details Stages take very different times from level to level, so the share is counted in time: each stage
/// has an expected duration, from the last time this level was loaded when that is known and a typical one
/// otherwise. A stage that can say how far it is (`report`) is believed; another one advances with the clock
/// and waits just short of its end. The share never goes back. Seconds left are given once the durations
/// are remembered ones or estimated from the level's rooms, which take nearly all of a large level's time.
///
/// Headless: the caller passes the time.
///
/// @code
///   LoadProgress progress(remembered);              // or LoadProgress{} for a level never loaded before
///   progress.begin(LoadStage::Terrain, now);
///   bar.draw(progress.share(now), LoadProgress::name(progress.stage()), progress.secondsLeft(now));
///   progress.finish(now);
///   remember(progress.durations());
/// @endcode
#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <optional>

namespace seedAndSprocket {
/// @brief What is done while a level loads, in this order.
enum class LoadStage { Terrain, Buildings, Meshes, Graphics, Characters, Plants, Rock };
inline constexpr std::size_t loadStages = 7;

class LoadProgress {
public:
    using Durations = std::array<double, loadStages>; ///< Seconds of each stage.

    /// @param remembered Of the last time this level was loaded.
    explicit LoadProgress(std::optional<Durations> remembered = {})
        : expected_(remembered.value_or(typical)), known_(remembered.has_value()) {
        for (double& seconds : expected_) {
            seconds = std::max(seconds, .01);
        }
    }

    static constexpr const char* name(LoadStage stage) {
        constexpr std::array names{"Generating terrain", "Casting buildings",  "Meshing buildings",
                                   "Preparing graphics", "Loading characters", "Planting vegetation",
                                   "Painting rock"};
        static_assert(names.size() == loadStages);
        return names[std::size_t(stage)];
    }

    /// @brief A stage begins, and the one before it has ended.
    void begin(LoadStage stage, double now) {
        close(now);
        stage_ = stage;
        since_ = now;
        reported_.reset();
        running_ = true;
    }
    /// @brief The level has been read: estimate from its rooms what no earlier loading has measured.
    void rooms(std::size_t count) {
        if (!known_) {
            expected_[std::size_t(LoadStage::Buildings)] = .01 + castingPerRoom * double(count);
            expected_[std::size_t(LoadStage::Meshes)] = .01 + meshingPerRoom * double(count);
            known_ = true;
        }
    }
    /// @brief The current stage knows its own share, 0 to 1.
    void report(double share) {
        reported_ = std::clamp(share, 0., 1.);
    }
    void finish(double now) {
        close(now);
        finished_ = true;
    }

    LoadStage stage() const {
        return stage_;
    }
    /// @return The share of all loading that is done, 0 to 1; 1 only once finished.
    double share(double now) {
        if (finished_) {
            return 1;
        }
        double done = 0, all = 0;
        for (std::size_t i = 0; i < loadStages; ++i) {
            all += expected_[i];
            done += i < std::size_t(stage_)    ? expected_[i]
                    : i == std::size_t(stage_) ? expected_[i] * stageShare(now)
                                               : 0;
        }
        shown_ = std::max(shown_, std::min(done / all, .99));
        return shown_;
    }
    /// @return Seconds until play; empty while nothing is known about the level.
    std::optional<double> secondsLeft(double now) const {
        if (!known_ || finished_) {
            return {};
        }
        double left = expected_[std::size_t(stage_)] * (1 - stageShare(now));
        for (std::size_t i = std::size_t(stage_) + 1; i < loadStages; ++i) {
            left += expected_[i];
        }
        return left;
    }
    /// @return What each stage took this time; 0 for one that was not entered.
    const Durations& durations() const {
        return taken_;
    }

private:
    /// A mid-sized level on a laptop, seconds.
    static constexpr Durations typical{1.2, .5, .8, .6, .8, .1, 1.2};
    /// Seconds a room takes, measured in Lantern Hall with its 270 rooms.
    static constexpr double castingPerRoom = .08, meshingPerRoom = .1;
    /// Where a stage that says nothing waits when it takes longer than expected.
    static constexpr double waitsAt = .95;

    double stageShare(double now) const {
        if (!running_) {
            return 0;
        }
        return reported_ ? *reported_
                         : std::clamp((now - since_) / expected_[std::size_t(stage_)], 0., waitsAt);
    }
    void close(double now) {
        if (running_) {
            taken_[std::size_t(stage_)] += now - since_;
        }
        running_ = false;
    }

    Durations expected_{}, taken_{};
    bool known_ = false, running_ = false, finished_ = false;
    LoadStage stage_ = LoadStage::Terrain;
    double since_ = 0, shown_ = 0;
    std::optional<double> reported_;
};
} // namespace seedAndSprocket
