/// @file
/// @brief The text in the corner of the picture, with buttons to click between it.
/// @details Rows from the top left corner down, a row's buttons first and its text after them; what a button
/// does is its own function. Headless: it says where everything lies, in drawable pixels, and which button a
/// click meets. `game/cornerDrawing.hpp` draws it.
///
/// @code
///   CornerPanel corner;
///   corner.place({{.text = "60 fps"},
///                 {.buttons = {{"-", [&] { less(); }}, {"+", [&] { more(); }}}, .text = "enemies"}});
///   for (const CornerPanel::Placed& one : corner.placed()) { ... } // every frame
///   if (corner.press({pixelX, pixelY})) { return; }                // a click that was meant for it
/// @endcode
#pragma once
#include "prkos/geometry/camera.hpp"

#include <functional>
#include <span>
#include <string>
#include <vector>

namespace seedAndSprocket {
struct CornerButton {
    std::string text;
    std::function<void()> press;
};
struct CornerRow {
    std::vector<CornerButton> buttons{};
    std::string text{};
};

class CornerPanel {
public:
    /// Every letter is a square this wide, drawn `scale` times as large.
    static constexpr double glyph = 8, scale = 2;
    struct Box {
        double x = 0, y = 0, width = 0, height = 0;
        bool holds(prkos::PixelPoint at) const {
            return at.x >= x && at.x < x + width && at.y >= y && at.y < y + height;
        }
    };
    struct Placed {
        Box box{};
        prkos::PixelPoint textAt{};
        std::string text{};
        std::function<void()> press{}; ///< Empty: only text.
    };
    /// @brief What it shows from now on.
    void place(std::vector<CornerRow> rows);
    std::span<const Placed> placed() const {
        return placed_;
    }
    /// @return All of it.
    const Box& back() const {
        return back_;
    }
    /// @brief A click: the button there does what it does.
    /// @return Whether the click was the panel's: it has buttons and the place is on it.
    bool press(prkos::PixelPoint at) const;

private:
    std::vector<Placed> placed_;
    Box back_{};
    bool buttons_ = false;
};
} // namespace seedAndSprocket
