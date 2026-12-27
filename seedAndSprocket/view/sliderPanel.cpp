#include "view/sliderPanel.hpp"

#include <algorithm>
#include <utility>

namespace seedAndSprocket {
namespace {
constexpr double margin = 4 * CornerPanel::scale, letter = CornerPanel::glyph * CornerPanel::scale,
                 line = letter + margin;
/// A column is no narrower, pixels, but for a very small picture.
constexpr double columnLeast = 310;
constexpr std::size_t columnsLeast = 3;

/// @param text UTF-8: cut to so many letters.
void cut(std::string& text, std::size_t letters) {
    for (std::size_t i = 0; i < text.size(); ++i) {
        if ((text[i] & 0xC0) != 0x80 && letters-- == 0) {
            text.resize(i);
        }
    }
}
} // namespace

void SliderPanel::place(std::vector<PanelSlider> sliders, double width, double height) {
    if (sliders.size() != placed_.size()) {
        held_.reset();
    }
    placed_.clear();
    if (sliders.empty()) {
        back_ = {};
        return;
    }
    const std::size_t columns = std::max(columnsLeast, std::size_t(std::max(0., width) / columnLeast));
    const std::size_t rows = (sliders.size() + columns - 1) / columns;
    const double column = (width - margin) / double(columns);
    const double high = line * double(rows) + margin;
    back_ = {0, height - high, width, high};
    for (std::size_t i = 0; i < sliders.size(); ++i) {
        cut(sliders[i].text, std::size_t(std::max(0., (column - 3 * margin) / letter)));
        const double x = margin + column * double(i / rows);
        const double y = back_.y + margin + line * double(i % rows);
        placed_.push_back(
            {{x, y - margin / 2, column - margin, line - 2}, {x + margin, y}, std::move(sliders[i])});
    }
}

bool SliderPanel::press(prkos::PixelPoint at) {
    if (!back_.holds(at)) {
        return false;
    }
    const auto hit = std::ranges::find_if(placed_, [&](const Placed& one) { return one.box.holds(at); });
    if (hit != placed_.end()) {
        held_ = std::size_t(hit - placed_.begin());
        drag(at);
    }
    return true;
}

void SliderPanel::drag(prkos::PixelPoint at) const {
    if (held_) {
        const Placed& one = placed_[*held_];
        one.slider.set(std::clamp((at.x - one.box.x) / one.box.width, 0., 1.));
    }
}
} // namespace seedAndSprocket
