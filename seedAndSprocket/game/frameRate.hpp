/// @file
/// @brief The frame rate in the corner of the picture (F3).
///
/// @code
///   FrameRate rate;
///   rate.begin(SDL_GetTicksNS());
///   if (rate.count(done, workMs, rock.coverage)) rate.text += more;   // every frame; a period is over
/// @endcode
#pragma once
#include "prkos/platform/sdl.hpp"
#include "prkos/render/terrainLayer.hpp"

#include <string>

namespace seedAndSprocket {
class FrameRate {
public:
    bool shown = false;
    std::string text;     ///< Of the last period; empty before the first one ends.
    std::string lighting; ///< How the light is set for a trial; empty: as usual.

    /// @brief A period begins.
    void begin(Uint64 now) {
        since_ = now;
        frames_ = 0;
        workMs_ = worstMs_ = 0;
    }
    /// @brief Count a frame that ended at `now`.
    /// @param workMs Making it, without the wait for the frame limit.
    /// @return Whether a period ended with it, and `text` is new.
    bool count(Uint64 now, double workMs, const prkos::paint::TerrainCoverage& rock);

private:
    static constexpr double periodSeconds = .5;
    Uint64 since_{};
    int frames_{};
    double workMs_{}, worstMs_{};
};
} // namespace seedAndSprocket
