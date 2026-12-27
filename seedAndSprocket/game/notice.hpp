/// @file
/// @brief A few words to the player over the picture, for a short while: "ROOM CLEAN".
/// @details It stands still, then fades. Its time is the session's, so that it stops with a pause.
///
/// @code
///   Notice notice;
///   notice.say("ROOM CLEAN", session.simulatedSeconds());
///   notice.draw(renderer, width, height, session.simulatedSeconds());     // at the end of every frame
/// @endcode
#pragma once
#include "prkos/platform/sdl.hpp"

#include <string>

namespace seedAndSprocket {
class Notice {
public:
    /// @param now Seconds.
    void say(std::string text, double now) {
        text_ = std::move(text);
        since_ = now;
    }
    /// @brief Nothing is drawn when its time is over.
    /// @param width,height Of the picture, pixels.
    void draw(SDL_Renderer* renderer, int width, int height, double now) const;

private:
    std::string text_;
    double since_ = 0;
};
} // namespace seedAndSprocket
