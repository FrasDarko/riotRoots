/// @file
/// @brief Which frame of a flipbook to show, and where it lies in its atlas.
/// @details For `N` valid frames starting at `first`, the continuous frame is `q = age * fps + phase` (clock
/// Fps) or `q = N * age / lifetime + phase` (clock Lifetime), phases counted in frames. Looping takes the
/// positive remainder of `q` by `N`; holding stops on the last frame; playing once hides the element from
/// `q >= N` on (its particle lives on). Then `i = floor(q)`, `f = q - i`, and the atlas cells are
/// `first + i` and its successor (the first again when looping, the last again otherwise). Cells past
/// `first + N` are never read. A static image needs no clock: one frame, always cell `first`.
///
/// Cells are read row by row (`column = index mod columns`, `row = index / columns`) or column by column.
/// Texture coordinates start at the top-left (v down), as SDL's GPU textures do; each cell is inset by its
/// padding so that a neighbour never bleeds into the edge of smoke, and the mip levels a renderer may use
/// are limited to those that keep half a pixel of that padding.
///
/// @code
///   using namespace prkos::aether;
///   TextureDef atlas{.columns = 4, .rows = 2, .first = 2, .frames = 5};
///   Animation anim{.fps = 10, .end = AnimationEnd::Loop, .interpolate = true};
///   FlipbookFrame f = flipbookFrame(atlas, anim, .55, 1, 0);   // q = 5.5: cells 2 + 0 and 2 + 1, blend .5
///   FrameRect r = frameRect(atlas, f.a, {512, 256});            // where cell f.a lies in the image
/// @endcode
#pragma once
#include "prkos/aether/definition.hpp"
#include "prkos/aether/types.hpp"

namespace prkos::aether {
/// @brief Two atlas cells and how far between them.
struct FlipbookFrame {
    int a = 0, b = 0;    ///< Atlas cell indices, `first` already added.
    float blend = 0;     ///< Weight of `b`: 0 shows `a` alone. Always 0 without interpolation.
    bool visible = true; ///< False after the end of a play-once animation.
};

/// @brief The frame at a particle's (or a standalone element's) age.
/// @param age Seconds since birth. @param lifetime Seconds, positive (only the Lifetime clock reads it).
/// @param extraPhaseFrames Added to the animation's own phase (a random phase per particle).
FlipbookFrame flipbookFrame(const TextureDef& texture, const Animation& animation, double age,
                            double lifetime, double extraPhaseFrames);

/// @brief A cell's rectangle in texture coordinates (0 to 1, v down).
struct FrameRect {
    float u0 = 0, v0 = 0, u1 = 1, v1 = 1;
};
/// @param imagePixels The image's size; with it the rectangle is inset by the padding, without it (0 x 0)
/// it is the whole cell.
FrameRect frameRect(const TextureDef& texture, int cell, GridSize imagePixels);

/// @return The coarsest mip level a renderer may sample for this texture: the stated `maxMip`, or what the
/// padding allows (a level where it is still half a pixel wide), and never below a 1-pixel cell.
int safestMip(const TextureDef& texture, GridSize imagePixels);
} // namespace prkos::aether
