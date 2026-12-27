/// @file
/// @brief What the camera should show, whom it shows and when: the plain values the director's parts
/// exchange.
/// @details Metres, y downwards, seconds. The director knows no character and no level: the game says where
/// somebody is, how fast they go and where they will land (`Subject`), and gets a view.
///
/// @code
///   Subject her{.id = 0, .feet = {112, 20}, .velocity = {9.6, 0}, .onGround = true};
///   Framing around{.centre = {112, 18.8}, .widthM = 25};
///   double tall = around.heightM();                      // 15.6 m
/// @endcode
#pragma once
#include "prkos/geometry/camera.hpp"

#include <optional>

namespace seedAndSprocket::director {
/// @brief What a camera shows: a point of the level and how many metres across.
struct Framing {
    prkos::WorldPoint centre{};
    double widthM = 8;
    /// @return How much of the height is in the picture on every window: `prkos::Camera` fits 16 x 10 parts
    /// of a view, and a window of another shape shows more on two sides.
    double heightM() const {
        return widthM * 10 / 16;
    }
};

/// @brief Where somebody in the air comes down.
struct Landing {
    double y = 0;       ///< Of the ground there.
    double seconds = 0; ///< Until then.
};

/// @brief Whom play is about, in one frame.
struct Subject {
    int id = 0; ///< Another number is somebody else: the camera travels there.
    prkos::WorldPoint feet{};
    prkos::WorldPoint velocity{}; ///< Metres a second.
    double heightM = 1.8;
    bool onGround = true;
    std::optional<Landing> landing{}; ///< In the air, when it is known.
};

/// @brief One simulation step as a shot sees it.
struct Moment {
    Subject subject;
    double playWidthM = 8; ///< How wide the player wants play shown.
    double step = 0;       ///< Seconds since the last one.
    double elapsed = 0;    ///< Seconds since the shot began, with this step.
    bool cut = true;       ///< Nothing came before: be at once where the shot would come to rest.
};
} // namespace seedAndSprocket::director
