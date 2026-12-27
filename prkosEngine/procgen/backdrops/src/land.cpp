// What is lit: clouds and mountains, as light from the left, light from the right, snow and coverage.
#include "noise.hpp"
#include "painters.hpp"

#include <array>

namespace prkos::backdrops {
void paintClouds(Picture& picture, std::uint32_t seed, const Numbers& n) {
    const int w = picture.width, h = picture.height, period = int(n["scale"]);
    const float cover = n["cover"], soft = n["soft"], perPixel = float(period) / float(w), flat = n["flat"];
    const auto density = [&](float x, float y) {
        const float warp = cloudy(seed + 5, x, y, period, 3);
        return .5F + .85F * cloudy(seed, x + .35F * warp, y + .25F * warp, period, 6, .52F);
    };
    for (int y = 0; y < h; ++y) {
        const float v = (float(y) + .5F) / float(h);
        const float inside = smooth(0, .35F, v) * smooth(1, .7F, v);
        for (int x = 0; x < w; ++x) {
            const float px = (float(x) + .5F) * perPixel, py = (float(y) + .5F) * perPixel * flat;
            const float here = density(px, py);
            const float a = smooth(1 - cover, 1 - cover + soft, here) * inside;
            // The side towards the light is where the cloud gets thinner. What is not covered has it too: a
            // filter mixes it into the edge.
            const float left = .55F + 2.2F * (here - density(px - .06F, py - .16F));
            const float right = .55F + 2.2F * (here - density(px + .06F, py - .16F));
            put(picture, x, y, left, right, 0, a);
        }
    }
}

// A range is a field of heights over the ground (x across, depth away from the viewer), looked at from the
// front and a little from above. Every column goes from the nearest depth to the farthest and paints what
// rises over all that is nearer, so ridges stand before ridges and the light falls on real slopes.
void paintMountains(Picture& picture, std::uint32_t seed, const Numbers& n) {
    const int w = picture.width, h = picture.height, period = int(n["peaks"]);
    const float low = n["low"], sharp = n["sharp"], rough = n["rough"], relief = n["relief"],
                snow = n["snow"];
    constexpr int depths = 220;
    constexpr float deep = 2.4F; // depth of the field, in distances between peaks
    const float across = float(period) / float(w), away = deep / depths;
    const auto fold = [&](float x, float y) {
        const float wx = .22F * noise(seed + 41, x, y, period), wy = .22F * noise(seed + 42, x, y, period);
        x += wx;
        y += wy;
        float sum = 0, strength = 1, all = 0, before = 1;
        int repeat = period;
        for (int i = 0; i < 7; ++i) {
            const float v = noise(seed + std::uint32_t(i) * 7, x, y, repeat);
            const float ridge = 1 - std::min(1.F, 1.35F * std::sqrt(v * v + .004F)); // (a crest, not a blade)
            const float layer = blend(.5F + .5F * v, ridge * ridge, sharp);
            sum += strength * layer * before; // finer folds only on the heights, valleys stay smooth
            all += strength;
            before = std::clamp(.25F + layer, 0.F, 1.F);
            strength *= rough;
            x *= 2;
            y *= 2;
            repeat *= 2;
        }
        return sum / all;
    };
    // The heights are taken on a grid as wide as the picture; their slopes come from its neighbours.
    std::vector<float> field(std::size_t(w) * depths);
    float highest = 0;
    for (int d = 0; d < depths; ++d) {
        const float t = float(d) / (depths - 1), y = float(d) * away;
        const float rise = smooth(0, .62F, t); // foothills first, the crest behind them
        for (int x = 0; x < w; ++x) {
            const float height = fold(float(x) * across, y);
            const float value = rise * (.18F + height);
            field[std::size_t(d) * std::size_t(w) + std::size_t(x)] = value;
            highest = std::max(highest, value);
        }
    }
    // Raise the passes to `low`: the crest of every column decides how much.
    std::vector<float> crest(std::size_t(w), 0.F);
    float lowest = highest;
    for (int x = 0; x < w; ++x) {
        for (int d = 0; d < depths; ++d) {
            crest[std::size_t(x)] =
                std::max(crest[std::size_t(x)], field[std::size_t(d) * std::size_t(w) + std::size_t(x)]);
        }
        lowest = std::min(lowest, crest[std::size_t(x)]);
    }
    const float stretch = (1 - low) / std::max(highest - lowest, 1e-4F);
    const auto shownHeight = [&](float value) {
        return std::max(0.F, low + (value - lowest) * stretch) * .97F;
    };
    const auto at = [&](int x, int d) {
        return field[std::size_t(std::clamp(d, 0, depths - 1)) * std::size_t(w) +
                     std::size_t(((x % w) + w) % w)];
    };
    struct Shade {
        float left, right, snow;
    };
    const float steep = .55F * relief;
    const auto shade = [&](int x, int d) {
        const float gx = (at(x + 1, d) - at(x - 1, d)) / (2 * across) * steep;
        const float gy = (at(x, d + 1) - at(x, d - 1)) / (2 * away) * steep;
        const float length = std::sqrt(gx * gx + gy * gy + 1);
        const auto lit = [&](float side) { // from the side, from above and a little from the viewer
            return std::max(0.F, (-gx * side * .78F + gy * .28F + .5F) / length);
        };
        const float height = shownHeight(at(x, d)) +
                             .06F * noise(seed + 77, float(x) * across * 6, float(d) * away * 6, 6 * period);
        const float lies =
            smooth(snow, snow + .16F, height) * smooth(.30F, .62F, 1 / length) * (snow < 1 ? 1.F : 0.F);
        return Shade{lit(-1), lit(1), lies};
    };
    for (int x = 0; x < w; ++x) {
        float covered = 0; // painted up to here, pixels from the bottom
        Shade below = shade(x, 0);
        for (int d = 0; d < depths; ++d) {
            const float top = shownHeight(at(x, d)) * float(h);
            if (top <= covered) {
                continue;
            }
            const Shade here = shade(x, d);
            // A crest that comes out from behind a nearer one starts with its own light.
            const bool joined = d == 0 || shownHeight(at(x, d - 1)) * float(h) >= covered - .5F;
            const Shade from = joined ? below : here;
            for (int row = int(covered); row < std::min(h, int(std::ceil(top))); ++row) {
                const float t = std::clamp((float(row) + .5F - covered) / (top - covered), 0.F, 1.F);
                const float cover = std::clamp(top - float(row), 0.F, 1.F);
                // Rock between two depths: folds running down and sideways, finer than the field.
                const float fx = float(x) * across * 9, fy = float(row) * across * 9;
                const float grain =
                    .16F * relief *
                    cloudy(seed + 90, fx, fy + .6F * noise(seed + 91, fx, fy, 9 * period), 9 * period, 3);
                put(picture, x, h - 1 - row, blend(from.left, here.left, t) + grain,
                    blend(from.right, here.right, t) - grain, blend(from.snow, here.snow, t),
                    row < int(covered) + 1 && covered > 0 ? 1 : cover);
            }
            covered = top;
            below = here;
        }
        // Above the crest its light goes on with no coverage, so that filtering leaves no dark edge there.
        for (int row = int(std::ceil(covered)); row < h; ++row) {
            put(picture, x, h - 1 - row, below.left, below.right, below.snow, 0);
        }
    }
}
} // namespace prkos::backdrops
