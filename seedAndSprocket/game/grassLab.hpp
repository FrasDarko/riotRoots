/// @file
/// @brief The Grass Lab (`--grass-lab`): editing, inspecting and measuring grass in the running game.
/// @details Its keys join and cut the beds of the lab's level, change the style and the layers of the meadow,
/// show how the grass is made, and save and load a checkpoint. An edit is worked out on another thread and
/// shown once it is on the GPU. The scripted tests (Options::grassTest, Options::grassMode) go through the
/// same functions as the keys.
///
/// @code
///   GrassLab lab({options, plants, session, levelArena, tuning, camera, look, graphics, frameMs, startAt});
///   lab.begin();                                    // once the plants are there
///   if (lab.key(event.key.key)) ...                 // the key was one of the lab's
///   const bool warm = lab.direct(now, playing);     // every frame: the scripted tests
///   lab.poll();                                     // ... and before the plants are drawn
///   lab.drawHelp(shown.center.x);                   // ... and over the picture
/// @endcode
#pragma once
#include "director/director.hpp"
#include "game/plants.hpp"
#include "prkos/input/controls.hpp"

#include <functional>
#include <future>
#include <optional>
#include <utility>
#include <vector>

namespace seedAndSprocket {
class GrassLab {
public:
    /// @brief What the lab works on, borrowed from the game.
    struct Bench {
        Options& options;
        Plants& plants;
        play::Session& session;
        const arena::LevelArena& ground;
        const play::SessionTuning& tuning;
        director::Director& camera;
        prkos::paint::Appearance& look;
        const prkos::platform::GraphicsDevice& graphics;
        const std::vector<double>& frameMs;             ///< One entry per counted frame.
        std::function<void(prkos::WorldPoint)> startAt; ///< Puts the player's character there.
    };
    explicit GrassLab(Bench bench)
        : options_(bench.options), plants_(bench.plants), session_(bench.session), ground_(bench.ground),
          tuning_(bench.tuning), camera_(bench.camera), look_(bench.look), graphics_(bench.graphics),
          frameMs_(bench.frameMs), startAt_(std::move(bench.startAt)) {}

    /// @brief Make the edits Options::grassMode begins with. The plants are there.
    void begin();
    /// @return Whether it is a key of the lab.
    bool key(SDL_Keycode code);
    /// @brief Take in an edit or a reloaded meadow that is ready. Once a frame, before the plants are drawn.
    void poll();
    /// @brief Do what a scripted test does in this frame.
    /// @param playing The frame counts; a bounded run waits for the rock without playing.
    /// @return The test still warms up: this frame is not to be counted.
    bool direct(Uint64 now, bool playing);
    /// @brief A complete picture was shown: the first one starts a test's warm-up.
    void pictured();
    /// @brief Keep the numbers of a counted frame, in a test that measures.
    void measure(size_t shadowDraws);
    /// @brief The test that walks to the goal and back, then saves and loads.
    /// @param script What she does; it turns round at the goal.
    void walk(double seconds, prkos::input::ActionScript& script);
    /// @brief The lab's keys and numbers over the picture, when F1 shows them.
    /// @param middleX Of the view, metres.
    void drawHelp(double middleX);
    /// @brief A plate that opens and closes before the picture, for a change behind it.
    void drawShutter(int width, int height);
    /// @brief Write the measured frames to the log, 600 at a time.
    void report() const;

    /// @return Milliseconds from asking for the last edit to its picture, once; 0 when there was none since.
    double takeLatency() {
        return std::exchange(latency_, 0);
    }
    /// @return The other level of the lab was asked for (F6).
    bool switchesLevel() const {
        return switchLevel_;
    }
    /// @return The walking test is over.
    bool walked() const {
        return walked_;
    }

private:
    struct Measurement {
        double cpu, latency;
        prkos::paint::GrassStats stats;
        size_t shadows;
    };
    /// A scripted test runs that is about its frames' times.
    bool measures() const;
    /// Ask for the next state of the bridge, or of the dense bed.
    void edit(bool dense, bool reset = false);
    void startEdit();
    void reload();
    void save(bool load);

    Options& options_;
    Plants& plants_;
    play::Session& session_;
    const arena::LevelArena& ground_;
    const play::SessionTuning& tuning_;
    director::Director& camera_;
    prkos::paint::Appearance& look_;
    const prkos::platform::GraphicsDevice& graphics_;
    const std::vector<double>& frameMs_;
    std::function<void(prkos::WorldPoint)> startAt_;

    int bridge_ = 0;
    bool fragmented_ = false, help_ = false, switchLevel_ = false, returning_ = false, walked_ = false;
    double latency_{};
    Uint64 editStart_{}, warmup_{};
    Uint64 requested_[2]{}; ///< When an edit of the bridge and of the dense bed was asked for; 0: none.
    size_t active_{};       ///< The patch being edited.
    bool editingDense_{};
    std::future<prkos::paint::GrassObject> job_;
    std::optional<prkos::paint::GrassObject> pending_; ///< Edited, on its way to the GPU.
    std::future<prkos::paint::VegetationScene> planting_;
    std::vector<Measurement> samples_;
};
} // namespace seedAndSprocket
