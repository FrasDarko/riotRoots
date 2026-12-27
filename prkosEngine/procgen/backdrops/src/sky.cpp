// What shines: stars, a nebula, a galaxy and a bright star, all as colour on black.
#include "noise.hpp"
#include "painters.hpp"

#include <array>

namespace prkos::backdrops {
namespace {
constexpr float pi = 3.14159265F;
using Colour = std::array<float, 3>;

/// The colour of a hue in degrees at full brightness.
Colour ofHue(float degrees, float saturation) {
    Colour colour{};
    for (int i = 0; i < 3; ++i) {
        const float k = std::fmod(degrees / 60 + (i == 0 ? 0.F : i == 1 ? 4.F : 2.F), 6.F);
        colour[std::size_t(i)] = 1 - saturation * (1 - std::clamp(std::abs(k - 3) - 1, 0.F, 1.F));
    }
    return colour;
}
Colour mix(const Colour& a, const Colour& b, float t) {
    return {blend(a[0], b[0], t), blend(a[1], b[1], t), blend(a[2], b[2], t)};
}
/// Brightness without a hard end: 1 is reached only by infinite light.
float shown(float light) {
    return 1 - std::exp(-std::max(light, 0.F));
}
} // namespace

void paintStars(Picture& picture, std::uint32_t seed, const Numbers& n) {
    const int w = picture.width, h = picture.height;
    std::vector<Colour> light(std::size_t(w) * std::size_t(h));
    std::vector<float> phase(light.size()), strongest(light.size());
    const int count = int(n["count"]);
    const float faint = n["faint"], size = n["size"], colourful = n["colour"];
    constexpr Colour cool{.62F, .78F, 1}, warm{1, .72F, .46F}, white{1, 1, 1};
    for (int i = 0; i < count; ++i) {
        const float cx = chance(seed, i, 0) * float(w), cy = chance(seed, i, 1) * float(h);
        const float bright = std::pow(chance(seed, i, 2), faint);
        const float kind = chance(seed, i, 3), twinkle = chance(seed, i, 4);
        const Colour colour = mix(white, kind < .5F ? cool : warm, colourful * std::abs(2 * kind - 1));
        const float radius = size * (.55F + .75F * bright), strength = .30F + 2.F * bright;
        const int reach = int(std::ceil(radius * (bright > .5F ? 9 : 4)));
        for (int y = int(cy) - reach; y <= int(cy) + reach; ++y) {
            for (int x = int(cx) - reach; x <= int(cx) + reach; ++x) {
                const float dx = float(x) + .5F - cx, dy = float(y) + .5F - cy;
                const float d2 = (dx * dx + dy * dy) / (radius * radius);
                const float halo = bright > .5F ? .10F * (bright - .5F) * std::exp(-d2 / 14) : 0;
                const float value = strength * (std::exp(-d2) + halo);
                const std::size_t at =
                    std::size_t(((y % h) + h) % h) * std::size_t(w) + std::size_t(((x % w) + w) % w);
                for (std::size_t c = 0; c < 3; ++c) {
                    light[at][c] += value * colour[c];
                }
                if (value > strongest[at]) {
                    strongest[at] = value;
                    phase[at] = twinkle;
                }
            }
        }
    }
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const std::size_t at = std::size_t(y) * std::size_t(w) + std::size_t(x);
            put(picture, x, y, light[at][0], light[at][1], light[at][2], phase[at]);
        }
    }
}

void paintNebula(Picture& picture, std::uint32_t seed, const Numbers& n) {
    const int w = picture.width, h = picture.height, period = int(n["scale"]);
    const float swirl = n["swirl"], cover = n["cover"], dust = n["dust"], slant = n["slant"];
    const Colour thin = ofHue(n["hue"], n["saturation"]), dense = ofHue(n["hue2"], n["saturation"]);
    const float perPixel = float(period) / float(w);
    for (int y = 0; y < h; ++y) {
        const float v = (float(y) + .5F) / float(h);
        // Nothing glows at the upper and lower edge: the picture lies in the sky without a border.
        const float inside = smooth(0, .3F, v) * smooth(1, .7F, v);
        for (int x = 0; x < w; ++x) {
            const float px = (float(x) + .5F) * perPixel, py = (float(y) + .5F) * perPixel;
            const float wx = cloudy(seed + 1, px, py, period, 4), wy = cloudy(seed + 2, px, py, period, 4);
            const float qx = px + swirl * wx, qy = py + swirl * wy;
            const float gas = .5F + .5F * cloudy(seed + 3, qx, qy, period, 6, .55F) * 1.6F;
            const float wave = slant * std::sin(2 * pi * float(x) / float(w));
            const float band = std::exp(-std::pow((v - .5F - .5F * wave) / .24F, 2.F));
            const float amount = smooth(1 - cover, 1.35F - .5F * cover, gas * (.45F + .75F * band));
            const float lane = 1 - std::abs(cloudy(seed + 4, qx * 2, qy * 2, 2 * period, 5));
            const float clear = 1 - dust * smooth(.80F, .99F, lane) * smooth(.1F, .6F, amount);
            const float light = amount * clear * inside;
            const float knots = std::pow(std::max(0.F, gas - .55F) * 2.2F, 3.F);
            Colour c = mix(thin, dense, smooth(.25F, .85F, amount + .35F * wx));
            c = mix(c, {1, .93F, .9F}, std::min(.6F, .5F * knots));
            put(picture, x, y, shown(c[0] * light * (.75F + knots)), shown(c[1] * light * (.75F + knots)),
                shown(c[2] * light * (.75F + knots)), 1);
        }
    }
}

void paintGalaxy(Picture& picture, std::uint32_t seed, const Numbers& n) {
    const int w = picture.width, h = picture.height;
    const float arms = std::round(n["arms"]), twist = n["twist"], core = n["core"], dust = n["dust"];
    const float angle = n["angle"] * pi / 180, squeeze = std::cos(n["tilt"] * pi / 180);
    const float cosine = std::cos(angle), sine = std::sin(angle), half = float(std::min(w, h)) / 2;
    const Colour arm = ofHue(n["hue"], .55F);
    constexpr Colour old{1, .82F, .58F}, birth{1, .42F, .62F};
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const float sx = (float(x) + .5F - float(w) / 2) / half,
                        sy = (float(y) + .5F - float(h) / 2) / half;
            const float px = sx * cosine + sy * sine,
                        py = (-sx * sine + sy * cosine) / std::max(squeeze, .08F);
            const float r = std::sqrt(px * px + py * py) + 1e-4F, turn = std::atan2(py, px);
            const float ends = smooth(1, .55F, r) * smooth(1, .8F, std::sqrt(sx * sx + sy * sy));
            const float grain = cloudy(seed, 8 + 5 * px, 5 * py, 1 << 16, 6, .6F);
            const float along = arms * turn - twist * arms * std::log(r) + 1.1F * grain;
            const float wave = .5F + .5F * std::cos(along);
            const float open = smooth(.4F * core, 2.2F * core, r); // the arms begin outside the bulge
            const float spiral = blend(.4F, std::pow(wave, 2.2F), open), disc = std::exp(-r * 3.1F) * ends;
            const float speckle = std::max(0.F, 1 + 1.3F * grain);
            const float lane =
                dust * std::pow(.5F + .5F * std::cos(along + 1.1F), 6.F) * smooth(.06F, .22F, r);
            const float knot = smooth(.32F, .6F, cloudy(seed + 9, 8 + 14 * px, 14 * py, 1 << 16, 3)) * spiral;
            // The bulge is round, not flat as the disc is.
            const float bulgeR = std::sqrt(px * px + std::pow(py * std::max(squeeze, .45F), 2.F));
            const float bulge = 1.9F * std::exp(-bulgeR / core) * ends;
            const float body = (.35F + 2.6F * spiral * speckle) * disc * (1 - .8F * lane);
            Colour c{};
            for (std::size_t i = 0; i < 3; ++i) {
                const float disk = blend(arm[i], old[i], std::exp(-r * 5)) * body;
                c[i] = shown(disk + old[i] * bulge * (1 - .45F * lane) + 1.3F * birth[i] * knot * disc);
            }
            put(picture, x, y, c[0], c[1], c[2], 1);
        }
    }
}

void paintStar(Picture& picture, std::uint32_t seed, const Numbers& n) {
    const int w = picture.width, h = picture.height, rays = int(std::round(n["rays"]));
    const float core = n["core"], glow = n["glow"], companion = n["companion"];
    const float half = float(std::min(w, h)) / 2, lean = .12F + .3F * chance(seed, 0, 0);
    const Colour halo = ofHue(n["hue"], .65F);
    constexpr Colour warm{1, .62F, .34F};
    const float away = 4.2F * core + .03F, beside = 2 * pi * chance(seed, 1, 0);
    const float cx = away * std::cos(beside), cy = away * std::sin(beside);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const float px = (float(x) + .5F - float(w) / 2) / half,
                        py = (float(y) + .5F - float(h) / 2) / half;
            const float r = std::sqrt(px * px + py * py), ends = smooth(1, .45F, r);
            const float disc = 3 * smooth(core * 1.25F, core * .75F, r);
            float soft = glow * (.9F * std::exp(-r / (3.2F * core)) + .30F * std::exp(-r / .2F));
            for (int i = 0; i < rays; ++i) {
                const float a = lean + pi * float(i) / float(rays);
                const float across = std::abs(px * std::sin(a) - py * std::cos(a));
                soft += .7F * glow * std::exp(-across / (.22F * core)) *
                        std::exp(-r / (.16F + .07F * float(i % 2)));
            }
            const float dx = px - cx, dy = py - cy, q = std::sqrt(dx * dx + dy * dy);
            const float second =
                companion * (2 * smooth(core * .7F, core * .4F, q) + .5F * std::exp(-q / (1.4F * core)));
            Colour c{};
            for (std::size_t i = 0; i < 3; ++i) {
                c[i] = shown((disc + soft * halo[i] + second * warm[i]) * ends);
            }
            put(picture, x, y, c[0], c[1], c[2], 1);
        }
    }
}
} // namespace prkos::backdrops
