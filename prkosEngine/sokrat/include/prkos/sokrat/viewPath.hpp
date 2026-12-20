/// @file
/// @brief The way of a view from one place to another, near or far: out, across and in again in one movement.
/// @details The centre goes evenly from one to the other and starts and ends at rest; the width goes by its
/// logarithm, so that zooming looks equally fast at every scale. On the way the view becomes as wide as it
/// takes to hold both places, and no wider: between two places that are in view together it only slides. A
/// view that already moves keeps its speed at first and loses it soon, so a change of mind halfway is no
/// jerk. The place it goes to may move meanwhile: it arrives there with that place's own speed. How long it
/// takes follows from how far it has to zoom and how many of its widths it has to cross.
///
/// @code
///   using namespace prkos::sokrat;
///   ViewPath path;                                     // or ViewPath({.longest = 1.2})
///   path.begin(view, rate, other);                     // rate: how the view moves now, a second
///   while (path.underWay()) {
///       path.advance(1.0 / 120);
///       show(path.now(other));                         // `other` as it is by now
///       prepare(path.after(0.3, other));               // where it will be
///   }
/// @endcode
#pragma once

namespace prkos::sokrat {
/// @brief What a view shows: its centre and how many metres across. As a rate: metres a second, and by what
/// share the width grows in a second (the change of its natural logarithm).
struct PathView {
    double x{}, y{}, width{};
};
/// @brief How a ViewPath goes. Trial values: to be tuned by playing.
struct ViewPathTuning {
    double shortest = .3; ///< Seconds it takes at least.
    double longest = 1.8; ///< And at most, however far.
    double perDoubling =
        .3;               ///< Seconds more for each time the width doubles on the way out and halves again.
    double perWidth = .3; ///< Seconds more for each of its greatest widths it crosses.
    double margin = 1.15; ///< On the way the view holds both places with so much room, of their distance.
    double widest = 800;  ///< Metres: it gets no wider, even where it then does not hold both.
    double aspect = 1.6;  ///< Its width over its height.
    double settles = .35; ///< Seconds after which nothing is left of the speed it had at the start.
};
/// @brief A view on its way.
class ViewPath {
public:
    ViewPath() = default;
    explicit ViewPath(const ViewPathTuning& tuning) : tuned(tuning) {}
    /// @brief Start over from `from`, which moves at `rate`, towards `to`; also in the middle of another way.
    void begin(const PathView& from, const PathView& rate, const PathView& to);
    /// @brief Only slow down, from wherever the view is and however it moves, until it rests a little further
    /// on.
    /// @return That place: the goal to ask now() and after() with.
    PathView settle(const PathView& from, const PathView& rate);
    void advance(double seconds);
    /// @brief It stays where it is taken over: no longer under way.
    void stop() {
        left = 0;
    }
    bool underWay() const {
        return left > 0;
    }
    /// @return Seconds until it arrives.
    double remaining() const {
        return left;
    }
    /// @return Seconds the whole way takes.
    double duration() const {
        return takes;
    }
    /// @return The view now; `to` is the place it goes to, as it is now. At the end exactly that.
    PathView now(const PathView& to) const {
        return after(0, to);
    }
    /// @return The view so many seconds from now, if `to` stays where it is.
    PathView after(double seconds, const PathView& to) const;

private:
    ViewPathTuning tuned;
    PathView start, speed;
    double takes{}, left{};
    double settling = 1; ///< Seconds the speed at the start takes to settle.
    double rise{};       ///< How much wider than between the two ends it becomes halfway, as a logarithm.
    double waits{};      ///< The share of the way at each end during which the centre stays.
};
} // namespace prkos::sokrat
