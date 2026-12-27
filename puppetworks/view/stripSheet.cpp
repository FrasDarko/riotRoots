#include "view/stripSheet.hpp"

#include <algorithm>
#include <cstddef>

namespace puppetworks {
using prkos::platform::checkSdl;

namespace {
constexpr SDL_Color shadedGround{88, 104, 112, 255}, silhouetteGround{236, 236, 236, 255},
    contactMark{230, 110, 60, 255};

Uint32 mapped(SDL_Surface* sheet, SDL_Color c) {
    return SDL_MapSurfaceRGBA(sheet, c.r, c.g, c.b, c.a);
}
} // namespace

void StripSheet::set(int index, int count, SDL_Surface* picture, bool marked) {
    if (!sheet_ || sheet_->w != count * cellWidth) {
        sheet_.reset(SDL_CreateSurface(count * cellWidth, 2 * cellHeight, SDL_PIXELFORMAT_RGBA32));
        checkSdl(sheet_ != nullptr, "Create the strip");
    }
    prkos::platform::SdlOwner<SDL_Surface, SDL_DestroySurface> cell(
        SDL_CreateSurface(cellWidth, cellHeight, SDL_PIXELFORMAT_RGBA32));
    checkSdl(cell != nullptr && SDL_SetSurfaceBlendMode(picture, SDL_BLENDMODE_NONE), "Lay out a strip");
    // The middle of it, all of its height where it is wide enough.
    const int height = std::min(picture->h, picture->w * cellHeight / cellWidth);
    const int width = height * cellWidth / cellHeight;
    const SDL_Rect middle{(picture->w - width) / 2, (picture->h - height) / 2, width, height};
    checkSdl(SDL_BlitSurfaceScaled(picture, &middle, cell.get(), nullptr, SDL_SCALEMODE_LINEAR),
             "Lay out a strip");
    for (int row = 0; row < 2; ++row) {
        const SDL_Color ground = row == 0 ? shadedGround : silhouetteGround;
        for (int y = 0; y < cellHeight; ++y) {
            const Uint8* from = static_cast<const Uint8*>(cell->pixels) + std::ptrdiff_t(y) * cell->pitch;
            Uint8* to = static_cast<Uint8*>(sheet_->pixels) +
                        std::ptrdiff_t(row * cellHeight + y) * sheet_->pitch +
                        std::ptrdiff_t(index) * cellWidth * 4;
            for (int x = 0; x < cellWidth; ++x, from += 4, to += 4) {
                const Uint8 grounds[3]{ground.r, ground.g, ground.b};
                for (int c = 0; c < 3; ++c) { // (what was painted on nothing has its share in its colour)
                    const int painted = row == 0 ? from[c] : 0;
                    to[c] = Uint8(std::min(255, painted + grounds[c] * (255 - from[3]) / 255));
                }
                to[3] = 255;
            }
        }
        const SDL_Rect edge{index * cellWidth, row * cellHeight, 1, cellHeight};
        checkSdl(SDL_FillSurfaceRect(sheet_.get(), &edge, mapped(sheet_.get(), {128, 128, 128, 255})),
                 "Lay out a strip");
        if (marked) {
            const SDL_Rect mark{index * cellWidth, (row + 1) * cellHeight - 6, cellWidth, 6};
            checkSdl(SDL_FillSurfaceRect(sheet_.get(), &mark, mapped(sheet_.get(), contactMark)),
                     "Lay out a strip");
        }
    }
}

void StripSheet::save(const std::string& path) const {
    checkSdl(SDL_SavePNG(sheet_.get(), path.c_str()), "Save the strip");
}

} // namespace puppetworks
