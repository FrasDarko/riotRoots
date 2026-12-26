/// @file
/// @brief Sliders along the bottom of the picture, to change numbers in the running game.
/// @details They fill columns from the left, each from the top down, as many columns as the picture has room
/// for. A slider is a bar that is full as far as its number is between its least and its most, with its text
/// on it, cut off where the bar ends. A press on a bar sets the number there and holds on to it until it is
/// let go, wherever the pointer goes meanwhile. Headless: it says where everything lies, in drawable pixels.
/// `game/sliderDrawing.hpp` draws it.
///
/// @code
///   SliderPanel panel;
///   panel.place({{.text = "Orb speed 2.2x", .share = .4,
///                 .set = [&](double share) { speed = share * 5; }}}, 1920, 1080);   // every frame
///   if (panel.press({pixelX, pixelY})) { return; }     // a press that was meant for it
///   panel.drag({pixelX, pixelY});                      // the pointer moved
///   panel.release();                                   // the button is up
/// @endcode
#pragma once
#include "view/cornerPanel.hpp"

#include <cstddef>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace seedAndSprocket {
struct PanelSlider {
    std::string text{};
    double share = 0;                  ///< Where the number is between its least (0) and its most (1).
    std::function<void(double)> set{}; ///< Sets it to a share.
};

class SliderPanel {
public:
    using Box = CornerPanel::Box;
    struct Placed {
        Box box{};
        prkos::PixelPoint textAt{};
        PanelSlider slider{};
    };
    /// @brief What it shows from now on, over the bottom of a picture so large. What is held stays held as
    /// long as there are as many sliders.
    void place(std::vector<PanelSlider> sliders, double pictureWidth, double pictureHeight);
    std::span<const Placed> placed() const {
        return placed_;
    }
    /// @return All of it; empty without sliders.
    const Box& back() const {
        return back_;
    }
    /// @return Whether the press was the panel's. On a bar it sets the number and takes hold of it.
    bool press(prkos::PixelPoint at);
    /// @brief The pointer went there: what is held follows it.
    void drag(prkos::PixelPoint at) const;
    void release() {
        held_.reset();
    }

private:
    std::vector<Placed> placed_;
    Box back_{};
    std::optional<std::size_t> held_;
};
} // namespace seedAndSprocket
