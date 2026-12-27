#include "view/cornerPanel.hpp"

#include <algorithm>
#include <string_view>
#include <utility>

namespace seedAndSprocket {
namespace {
constexpr double margin = 4 * CornerPanel::scale, letter = CornerPanel::glyph * CornerPanel::scale,
                 line = letter + margin;

/// One like the degree sign has two bytes.
double widthOf(std::string_view text) {
    return letter * double(std::ranges::count_if(text, [](char c) { return (c & 0xC0) != 0x80; }));
}
} // namespace

void CornerPanel::place(std::vector<CornerRow> rows) {
    placed_.clear();
    buttons_ = false;
    back_ = {0, 0, 0, line * double(rows.size()) + margin};
    double y = margin;
    for (CornerRow& row : rows) {
        double x = margin;
        for (CornerButton& button : row.buttons) {
            const double wide = widthOf(button.text) + 2 * margin;
            placed_.push_back({{x, y - margin / 2, wide, line - 2},
                               {x + margin, y},
                               std::move(button.text),
                               std::move(button.press)});
            x += wide + margin;
            buttons_ = true;
        }
        const double wide = widthOf(row.text);
        placed_.push_back({{x, y, wide, letter}, {x, y}, std::move(row.text), {}});
        back_.width = std::max(back_.width, x + wide + margin);
        y += line;
    }
}

bool CornerPanel::press(prkos::PixelPoint at) const {
    if (!buttons_ || !back_.holds(at)) {
        return false;
    }
    const auto hit =
        std::ranges::find_if(placed_, [&](const Placed& one) { return one.press && one.box.holds(at); });
    if (hit != placed_.end()) {
        const auto press = hit->press; // (it may place the panel anew)
        press();
    }
    return true;
}
} // namespace seedAndSprocket
