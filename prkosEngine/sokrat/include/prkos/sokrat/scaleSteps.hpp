/// @file
/// @brief At what scale to make something for the screen while the view zooms: in steps, so that what was
/// made for the last frame can be kept, and exactly once the view has come to rest.
/// @details While the scale changes from frame to frame, the one in use is no finer than the screen's (by no
/// more than a two-hundredth), which would cost more than the exact one, and at most 1.63 times coarser. It
/// is taken from a ladder of fixed scales, so that zooming there and back uses the same ones, and a view that
/// swings about a step does not change with every turn. A view that has only drifted for some frames, as at
/// the end of an easing, gets its own scale and keeps it while the difference cannot be seen.
///
/// @code
///   prkos::sokrat::ScaleSteps steps;
///   const double scale = steps.follow(camera.pixelsPerMeter(viewport));   // once a frame
///   if (scale != madeAt) { /* make it anew */ } else { /* only what came into view */ }
/// @endcode
#pragma once

namespace prkos::sokrat {
class ScaleSteps {
public:
    /// @param wanted The screen's scale in this frame; above zero.
    /// @return The scale to use: `wanted` itself in the first frame and once the view has rested for eight.
    double follow(double wanted);

private:
    double last{}, used{};
    int drifted{}, rested{}; ///< Frames in a row in which the scale hardly changed, and not at all.
};
} // namespace prkos::sokrat
