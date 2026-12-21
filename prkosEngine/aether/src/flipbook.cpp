#include "prkos/aether/flipbook.hpp"

#include <algorithm>
#include <cmath>

namespace prkos::aether {
FlipbookFrame flipbookFrame(const TextureDef& texture, const Animation& animation, double age,
                            double lifetime, double extraPhaseFrames) {
    FlipbookFrame out;
    const int n = std::max(texture.frames, 1);
    if (n == 1) {
        out.a = out.b = texture.first; // a static image needs no clock
        return out;
    }
    double q = animation.clock == AnimationClock::Fps ? age * animation.fps
                                                      : n * age / (lifetime > 0 ? lifetime : 1);
    q += animation.phaseFrames + extraPhaseFrames;
    if (!std::isfinite(q)) {
        q = 0;
    }

    int i = 0;
    double f = 0;
    switch (animation.end) {
    case AnimationEnd::Loop: {
        q = std::fmod(q, double(n));
        if (q < 0) {
            q += n; // positive remainder: a negative phase counts back from the last frame
        }
        i = std::min(int(std::floor(q)), n - 1); // fmod may give n - epsilon rounding to n
        f = q - i;
        break;
    }
    case AnimationEnd::Hold:
    case AnimationEnd::Once:
        if (animation.end == AnimationEnd::Once && q >= n) {
            out.visible = false;
            out.a = out.b = texture.first + n - 1;
            return out;
        }
        q = std::max(q, 0.0);
        if (q >= n - 1) {
            i = n - 1; // on the last frame: nothing after it to blend towards
            f = 0;
        } else {
            i = int(std::floor(q));
            f = q - i;
        }
        break;
    }
    const int next = animation.end == AnimationEnd::Loop ? (i + 1) % n : std::min(i + 1, n - 1);
    out.a = texture.first + i;
    out.b = texture.first + next;
    out.blend = animation.interpolate ? float(f) : 0.f;
    if (!animation.interpolate) {
        out.b = out.a;
    }
    return out;
}

FrameRect frameRect(const TextureDef& texture, int cell, GridSize imagePixels) {
    int column = 0, row = 0;
    if (texture.order == ReadOrder::Rows) {
        column = cell % texture.columns;
        row = cell / texture.columns;
    } else {
        row = cell % texture.rows;
        column = cell / texture.rows;
    }
    FrameRect r{float(column) / float(texture.columns), float(row) / float(texture.rows),
                float(column + 1) / float(texture.columns), float(row + 1) / float(texture.rows)};
    if (imagePixels.width > 0 && imagePixels.height > 0 && texture.paddingPx > 0) {
        const float du = float(texture.paddingPx) / float(imagePixels.width);
        const float dv = float(texture.paddingPx) / float(imagePixels.height);
        r.u0 += du;
        r.u1 -= du;
        r.v0 += dv;
        r.v1 -= dv;
    }
    return r;
}

int safestMip(const TextureDef& texture, GridSize imagePixels) {
    int level = 0;
    // Padding p pixels stays at least half a pixel wide down to level floor(log2(2p)).
    for (int p = texture.paddingPx * 2; p > 1; p /= 2) {
        level++;
    }
    if (imagePixels.width > 0 && imagePixels.height > 0) {
        int cell = std::min(imagePixels.width / texture.columns, imagePixels.height / texture.rows);
        int cellLevels = 0;
        for (; cell > 1; cell /= 2) {
            cellLevels++;
        }
        level = std::min(level, cellLevels);
    }
    return texture.maxMip >= 0 ? std::min(texture.maxMip, level) : level;
}
} // namespace prkos::aether
