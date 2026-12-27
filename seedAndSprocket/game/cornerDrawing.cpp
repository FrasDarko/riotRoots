#include "game/cornerDrawing.hpp"

namespace seedAndSprocket {
static_assert(CornerPanel::glyph == SDL_DEBUG_TEXT_FONT_CHARACTER_SIZE);

void drawCorner(SDL_Renderer* renderer, const CornerPanel& corner) {
    using prkos::platform::checkSdl;
    constexpr float scale = float(CornerPanel::scale);
    const auto rect = [](const CornerPanel::Box& box) {
        return SDL_FRect{float(box.x), float(box.y), float(box.width), float(box.height)};
    };
    const SDL_FRect back = rect(corner.back());
    checkSdl(SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND), "Blend the corner");
    checkSdl(SDL_SetRenderDrawColor(renderer, 0, 0, 0, 170), "Colour the corner's ground");
    checkSdl(SDL_RenderFillRect(renderer, &back), "Draw the corner's ground");
    checkSdl(SDL_SetRenderDrawColor(renderer, 70, 105, 120, 255), "Colour the buttons");
    for (const CornerPanel::Placed& one : corner.placed()) {
        if (const SDL_FRect box = rect(one.box); one.press) {
            checkSdl(SDL_RenderFillRect(renderer, &box), "Draw a button");
        }
    }
    checkSdl(SDL_SetRenderScale(renderer, scale, scale), "Scale the corner's text");
    checkSdl(SDL_SetRenderDrawColor(renderer, 235, 240, 235, 255), "Colour the corner's text");
    for (const CornerPanel::Placed& one : corner.placed()) {
        checkSdl(SDL_RenderDebugText(renderer, float(one.textAt.x) / scale, float(one.textAt.y) / scale,
                                     one.text.c_str()),
                 "Write in the corner");
    }
    checkSdl(SDL_SetRenderScale(renderer, 1, 1), "Scale back");
    checkSdl(SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE), "Blend no more");
}
} // namespace seedAndSprocket
