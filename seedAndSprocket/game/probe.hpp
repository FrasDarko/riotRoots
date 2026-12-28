/// @file
/// @brief The numbers of every counted frame of a bounded run, written as a table (`--probe`).
/// @details The environment says how: PRKOS_PROBE_WARMUP is how many seconds the first complete picture is
/// shown before play begins, PRKOS_PROBE_SECONDS ends the run after so long, and PRKOS_PROBE_60HZ holds it to
/// sixty frames a second. A profiler that is loaded with the game is told which frame is being drawn
/// (`mark`). Without `--probe` nothing here does anything.
///
/// @code
///   Probe probe(options);
///   if (!probe.warmUp(events, draw)) return 1;     // the window was closed
///   probe.begin(SDL_GetTicksNS());
///   probe.mark(frameId); draw(); probe.mark(-1);   // every frame
///   if (probe.on()) probe.add({.id = frameId, ...});
///   probe.save();
/// @endcode
#pragma once
#include "game/options.hpp"
#include "prkos/platform/sdl.hpp"
#include "prkos/render/painterlyRenderer.hpp"
#include "prkos/runtime/vegetationScene.hpp"

#include <filesystem>
#include <functional>
#include <vector>

namespace seedAndSprocket {
class Probe {
public:
    /// @brief One counted frame.
    struct Frame {
        size_t id{}, step{}; ///< Of all drawn frames, and of the counted ones.
        Uint64 atNs{};       ///< When it was presented.
        double frameMs{};    ///< Making it.
        double grassMs{};    ///< Of that, the plants on the CPU.
        double latencyMs{};  ///< From an edit of the grass to its picture, in the frame that shows it.
        prkos::paint::RenderStats drawn{};
        prkos::paint::GrassStats plants{};
        bool grassShown = false;
    };
    explicit Probe(const Options& options);
    bool on() const {
        return !file_.empty();
    }
    /// @return The run is to be held to sixty frames a second.
    bool paced() const {
        return paced_;
    }
    /// @brief Show the first picture until pipelines, tiles and the device have settled, so that a replay
    /// starts at the same step of play on every adapter.
    /// @param events Handles the window's events. @param draw Draws the picture; whether it is complete.
    /// @return False when `events` said that the window was closed.
    /// @throws std::runtime_error when no picture is complete after half a minute.
    bool warmUp(const std::function<bool()>& events, const std::function<bool()>& draw) const;
    /// @param now SDL_GetTicksNS().
    void begin(Uint64 now);
    /// @return Whether the time the run was given is over.
    bool over(Uint64 now) const {
        return seconds_ > 0 && now - begun_ >= Uint64(seconds_) * 1000000000ull;
    }
    /// @param frame The one that is being drawn from now on; -1: none.
    void mark(long long frame) const {
        if (meter_) {
            *meter_ = frame;
        }
    }
    void add(const Frame& frame);
    /// @throws std::runtime_error when the table cannot be written.
    void save() const;

private:
    struct Row {
        Frame seen;
        double intervalMs; ///< Since the one before.
    };
    std::filesystem::path file_;
    std::vector<Row> rows_;
    long long* meter_ = nullptr; ///< Of the profiler, if there is one.
    int seconds_ = 0;
    bool paced_ = false;
    Uint64 begun_{}, last_{};
};
} // namespace seedAndSprocket
