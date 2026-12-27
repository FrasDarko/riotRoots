/// @file
/// @brief The bat's arc over the character view: its way drawn in the world, and its keys as handles the
/// mouse takes hold of.
/// @details The hand's and the tip's way from the start of the strike to its end, the arm and the bat at
/// each key, and the contact marked. The arm and the bat of one key are shown bright - the one nearest in
/// time, or the one held - with a handle at the elbow, the hand and the tip; the small dots of the other
/// keys are handles too. In the orbit the ways are drawn with the plane of play, and the view takes the
/// mouse.
///
/// @code
///   view.draw("##view", size, {.body = ..., .holdStill = arcs.holdsMouse()});
///   arcs.draw(view, pivot, arcHandles(body, animation, aim, side, box), seconds, animation);
/// @endcode
#pragma once
#include "view/characterView.hpp"
#include "workbench/arcHandles.hpp"

#include <optional>

namespace puppetworks {

class ArcEditor {
public:
    /// @return Whether the mouse is on a handle: a drag is the handle's then, not the view's.
    bool holdsMouse() const {
        return hot_.has_value();
    }
    /// @brief Draw the arc over the view just drawn, and let the mouse edit it.
    /// @param seconds The time from the contact that is shown.
    void draw(const CharacterView& view, prkos::math::Vec3 pivotM, const ArcHandles& arc, double seconds,
              prkos::layers::Animation& animation);

private:
    std::optional<ArcHandle> hot_; ///< Under the mouse, or held.
    bool held_ = false;
};

} // namespace puppetworks
