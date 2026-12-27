#include "game/sliderDrawing.hpp"

#include <algorithm>

namespace seedAndSprocket {
void drawSliders(SDL_Renderer* renderer, const SliderPanel& panel) {
    using prkos::platform::checkSdl;
    if (panel.placed().empty()) {
        return;
    }
    constexpr float scale = float(CornerPanel::scale);
    const auto fill = [&](const SliderPanel::Box& box, double share) {
        const SDL_FRect rect{float(box.x), float(box.y), float(box.width * std::clamp(share, 0., 1.)),
                             float(box.height)};
        checkSdl(SDL_RenderFillRect(renderer, &rect), "Draw a slider");
    };
    checkSdl(SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND), "Blend the sliders");
    checkSdl(SDL_SetRenderDrawColor(renderer, 0, 0, 0, 170), "Colour the sliders' ground");
    fill(panel.back(), 1);
    checkSdl(SDL_SetRenderDrawColor(renderer, 45, 62, 70, 255), "Colour the bars");
    for (const SliderPanel::Placed& one : panel.placed()) {
        fill(one.box, 1);
    }
    checkSdl(SDL_SetRenderDrawColor(renderer, 70, 120, 140, 255), "Colour what is full of the bars");
    for (const SliderPanel::Placed& one : panel.placed()) {
        fill(one.box, one.slider.share);
    }
    checkSdl(SDL_SetRenderScale(renderer, scale, scale), "Scale the sliders' text");
    checkSdl(SDL_SetRenderDrawColor(renderer, 235, 240, 235, 255), "Colour the sliders' text");
    for (const SliderPanel::Placed& one : panel.placed()) {
        checkSdl(SDL_RenderDebugText(renderer, float(one.textAt.x) / scale, float(one.textAt.y) / scale,
                                     one.slider.text.c_str()),
                 "Write on a slider");
    }
    checkSdl(SDL_SetRenderScale(renderer, 1, 1), "Scale back");
    checkSdl(SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE), "Blend no more");
}
} // namespace seedAndSprocket
