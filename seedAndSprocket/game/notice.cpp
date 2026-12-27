#include "game/notice.hpp"

#include <algorithm>

namespace seedAndSprocket {
void Notice::draw(SDL_Renderer* renderer, int width, int height, double now) const {
    using prkos::platform::checkSdl;
    constexpr double seconds = 2.5, fades = .6;
    const double left = seconds - (now - since_);
    if (text_.empty() || left <= 0 || left > seconds) {
        return;
    }
    const auto alpha = [&](double full) { return Uint8(full * std::clamp(left / fades, 0., 1.)); };
    const float scale = std::max(2.f, float(height / 180)); // whole pixels: 6 at 1080 lines
    const float glyph = SDL_DEBUG_TEXT_FONT_CHARACTER_SIZE * scale;
    const float wide = glyph * float(text_.size()), x = (float(width) - wide) / 2, y = float(height) * .24f;
    const SDL_FRect back{x - glyph, y - glyph * .75f, wide + 2 * glyph, glyph * 2.5f};
    checkSdl(SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND), "Blend the notice");
    checkSdl(SDL_SetRenderDrawColor(renderer, 0, 0, 0, alpha(150)), "Colour the notice's ground");
    checkSdl(SDL_RenderFillRect(renderer, &back), "Draw the notice's ground");
    checkSdl(SDL_SetRenderScale(renderer, scale, scale), "Scale the notice");
    checkSdl(SDL_SetRenderDrawColor(renderer, 255, 226, 150, alpha(255)), "Colour the notice");
    checkSdl(SDL_RenderDebugText(renderer, x / scale, y / scale, text_.c_str()), "Write the notice");
    checkSdl(SDL_SetRenderScale(renderer, 1, 1), "Scale back");
    checkSdl(SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE), "Blend no more");
}
} // namespace seedAndSprocket
