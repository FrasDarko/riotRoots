/// @file
/// @brief When a moving view will need a place, and for how long.
/// @details Each edge of the view moves at its own even speed, so that the same rectangle stands for a view
/// that slides, zooms or both. Where it will meet a tile follows exactly from that, without steps in time.
///
/// @code
///   using namespace prkos::sokrat;
///   MovingView view{.edge = {0, 0, 6, 4}, .speed = {0, 30, 0, 30}};   // falls 30 cells a second
///   Stay stay = stayOf(view, {2, 10, 3, 11});     // enters after (10 - 4) / 30 s, leaves after 11 / 30 s
///   if (!stay.ever()) { /* the view never meets it */ }
///   MovingSpeed speed(0.1);
///   speed.follow(view.edge, secondsSinceLast);    // every frame: measures .speed from where the edges are
/// @endcode
#pragma once
#include "prkos/sokrat/coverage.hpp"

#include <array>
#include <limits>
#include <optional>

namespace prkos::sokrat {
/// @brief The edges of a view in cells: left, top, right, bottom, and how fast each moves, cells a second.
struct MovingView {
    std::array<double, 4> edge{}, speed{};
    /// @return Where its edges are after `seconds`, standing still from there on.
    MovingView after(double seconds) const;
};
/// @brief From when to when, in seconds from now, something is in view.
struct Stay {
    double enters = std::numeric_limits<double>::infinity();
    double leaves = -std::numeric_limits<double>::infinity();
    bool ever() const {
        return enters < leaves;
    }
    /// @brief Also take in another stay: from the earlier start to the later end.
    void join(const Stay& other);
};
/// @return When `view` holds a part of `cells`, from now on; `enters` is 0 for what it holds already,
/// `leaves` infinite for what it goes on holding.
Stay stayOf(const MovingView& view, const Cells& cells);

/// @brief Measures how fast a view's edges move from where they are frame by frame.
class MovingSpeed {
public:
    /// @param seconds How long a change of speed takes to be followed (the time to 63 % of it).
    explicit MovingSpeed(double seconds) : smoothing(seconds) {}
    /// @brief Take in where the edges are now. A pause, or a jump by more than the view's own size, says
    /// nothing about where the view will go: the speed starts again from zero.
    void follow(const std::array<double, 4>& edge, double secondsSinceLast);
    /// @return The speed of each edge, cells a second.
    const std::array<double, 4>& speed() const {
        return now;
    }

private:
    static constexpr double longestGap = .25; ///< Seconds: a longer one is a pause.
    double smoothing;
    std::optional<std::array<double, 4>> last;
    std::array<double, 4> now{};
};
} // namespace prkos::sokrat
