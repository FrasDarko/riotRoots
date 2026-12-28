#include "prkos/aether/backdrop.hpp"

#include <algorithm>
#include <cmath>

namespace prkos::aether {
namespace {
using Four = BackdropPass::Four;

double between(double a, double b, double t) {
    return a + (b - a) * t;
}
Rgb between(Rgb a, Rgb b, double t) {
    return a * float(1 - t) + b * float(t);
}
template <class T> T at(const ByHour<T>& value, const BackdropView& view) {
    return between(between(value.night, value.day, view.day), value.twilight, view.twilight);
}
Four with(Rgb c, double fourth) {
    return {c.r, c.g, c.b, float(fourth)};
}

// ---- the pass on the CPU: line for line shaders/backdrop.frag --------------------------------------------
float smooth(float from, float to, float x) {
    const float t = std::clamp((x - from) / (to - from), 0.F, 1.F);
    return t * t * (3 - 2 * t);
}
float mix(float a, float b, float t) {
    return a + (b - a) * t;
}
Rgb mix(Rgb a, Rgb b, float t) {
    return a * (1 - t) + b * t;
}
Rgb rgb(const Four& f) {
    return {f[0], f[1], f[2]};
}
// Full moon in disc coordinates. The dark plains stay fixed on the disc as it crosses the sky.
float moonLight(float x, float y) {
    const float z = std::sqrt(std::max(0.F, 1 - x * x - y * y));
    const float relief = std::sin(7 * x + 2 * y) + std::cos(9 * y - 3 * x) +
                         .45F * std::sin(19 * x + 16 * y) + .25F * std::cos(31 * y - 24 * x);
    const float plains = smooth(.15F, .85F, relief - .8F * y);
    return (.57F + .43F * z) * (1 - .24F * plains);
}
/// Bilinear; `across`, `down`: goes on at the other edge.
Four sample(const backdrops::Picture& picture, float u, float v, bool across, bool down) {
    const float x = u * float(picture.width) - .5F, y = v * float(picture.height) - .5F;
    const float fx = std::floor(x), fy = std::floor(y);
    const auto texel = [&](int tx, int ty, std::size_t channel) {
        const int w = picture.width, h = picture.height;
        tx = across ? ((tx % w) + w) % w : std::clamp(tx, 0, w - 1);
        ty = down ? ((ty % h) + h) % h : std::clamp(ty, 0, h - 1);
        return float(picture.rgba[4 * (std::size_t(ty) * std::size_t(w) + std::size_t(tx)) + channel]) / 255;
    };
    const int ix = int(fx), iy = int(fy);
    Four out{};
    for (std::size_t c = 0; c < 4; ++c) {
        out[c] = mix(mix(texel(ix, iy, c), texel(ix + 1, iy, c), x - fx),
                     mix(texel(ix, iy + 1, c), texel(ix + 1, iy + 1, c), x - fx), y - fy);
    }
    return out;
}
} // namespace

bool repeatsAcross(const BackdropLayer& layer) {
    return !layer.sun && layer.picture.kind != "galaxy" && layer.picture.kind != "star";
}
bool repeatsDown(const BackdropLayer& layer) {
    return !layer.sun && layer.picture.kind == "stars";
}

BackdropPass placeBackdrop(const BackdropDefinition& backdrop, const BackdropView& view, int pixelHeight) {
    BackdropPass pass{};
    const std::size_t count = std::min(backdrop.layers.size(), mostBackdropLayers);
    // The drift needs no more than a few hours exactly, a float in the shader no more than a few minutes.
    pass.view = {float(count), float(std::fmod(view.seconds, 512)), float(view.aspect), float(pixelHeight)};
    const double horizon = backdrop.horizon;
    pass.sky = {with(at(backdrop.zenith, view), 0), with(at(backdrop.middle, view), horizon * .55),
                with(at(backdrop.low, view), horizon), with(at(backdrop.ground, view), 1)};
    pass.sunColour = with(view.sunColour, view.moon ? 1 : 0);
    const Rgb air = at(backdrop.air, view);
    for (std::size_t i = 0; i < count; ++i) {
        const BackdropLayer& layer = backdrop.layers[i];
        BackdropPass::Layer& out = pass.layers[i];
        const double across = layer.parallax * backdrop.speed, up = layer.parallaxY * backdrop.speed;
        // What is near grows more than what is far when the camera comes closer.
        const double grown = std::pow(backdrop.viewHeightM / view.heightM, std::min(across, 1.));
        out.shade = with(between(at(layer.colour, view), air, layer.haze), at(layer.opacity, view));
        out.lit = with(between(at(layer.lit, view), air, layer.haze), .5 + .5 * view.lightFrom);
        out.air = with(air, layer.mist);
        if (layer.sun) {
            pass.sun = {float((view.sunX - .5) * view.aspect), float(view.sunY), float(layer.height),
                        float(layer.glow * (view.moon ? .22 : 1))};
            out.shade[3] *= float(view.sunShown);
            out.rest[0] = 2;
            continue;
        }
        const double limit = backdrop.verticalLimit;
        const double shiftX = view.centre.x * across / backdrop.viewHeightM - layer.drift * view.seconds;
        const double shiftY =
            limit > 0 ? limit * std::tanh(view.centre.y * up / backdrop.viewHeightM / limit) : 0;
        const double height = layer.height;
        const double width = height * layer.picture.width / layer.picture.height;
        double begin = .5 + (shiftX - layer.x) / width;
        if (repeatsAcross(layer)) {
            begin -= std::floor(begin); // a long way from home a float would lose the pixels
        }
        out.map = {float(1 / (grown * width)), float(1 / (grown * height)), float(begin),
                   float(.5 + (shiftY - layer.y - horizon / grown) / height)};
        const bool lit = backdrops::kindOf(layer.picture.kind)->channels == backdrops::Channels::Relief;
        const double texels = layer.picture.height / (height * grown * std::max(pixelHeight, 1));
        out.rest = {lit ? 1.F : 0.F, float(std::max(0., std::log2(texels))), float(layer.twinkle),
                    float(layer.snow)};
    }
    return pass;
}

std::vector<backdrops::Picture> paintBackdrop(const BackdropDefinition& backdrop) {
    std::vector<backdrops::Picture> pictures;
    for (const BackdropLayer& layer : backdrop.layers) {
        pictures.push_back(layer.sun ? backdrops::Picture{} : backdrops::paint(layer.picture));
    }
    return pictures;
}

Grid<Rgb> renderBackdrop(const BackdropDefinition& backdrop, const BackdropPass& pass,
                         const std::vector<backdrops::Picture>& pictures, GridSize size) {
    Grid<Rgb> out(size);
    for (int row = 0; row < size.height; ++row) {
        for (int column = 0; column < size.width; ++column) {
            const float px = ((float(column) + .5F) / float(size.width) - .5F) * pass.view[2];
            const float py = (float(row) + .5F) / float(size.height);
            Rgb sum{}, through{1, 1, 1};
            for (int i = int(pass.view[0]) - 1; i >= 0 && through.peak() > .004F; --i) {
                const BackdropPass::Layer& layer = pass.layers[std::size_t(i)];
                const float opacity = layer.shade[3];
                if (opacity <= 0) {
                    continue;
                }
                if (layer.rest[0] == 2) {
                    const float far = std::hypot(px - pass.sun[0], py - pass.sun[1]), radius = pass.sun[2];
                    const float disc = smooth(radius * 1.04F, radius * .96F, far);
                    const float glow = pass.sun[3] * (.55F * std::exp(-far / (radius * 1.6F)) +
                                                      .30F * std::exp(-far / (radius * 7)));
                    const Rgb c = rgb(pass.sunColour);
                    Rgb face = mix(c, {1, 1, 1}, .3F);
                    if (pass.sunColour[3] > 0 && disc > 0) {
                        face = mix(c, {1, 1, 1}, .55F) *
                               moonLight((px - pass.sun[0]) / radius, (py - pass.sun[1]) / radius);
                    }
                    sum += through * face * (disc * opacity);
                    through = through * (1 - disc * opacity);
                    const auto shine = [&](float value) {
                        return std::clamp(opacity * value * glow, 0.F, 1.F);
                    };
                    const Rgb light{shine(c.r), shine(c.g), shine(c.b)};
                    sum += through * light;
                    through = through * Rgb{1 - light.r, 1 - light.g, 1 - light.b};
                    continue;
                }
                const backdrops::Picture& picture = pictures[std::size_t(i)];
                const float u = px * layer.map[0] + layer.map[2], v = py * layer.map[1] + layer.map[3];
                const bool lit = layer.rest[0] == 1;
                const Four t = sample(picture, u, v, repeatsAcross(backdrop.layers[std::size_t(i)]),
                                      repeatsDown(backdrop.layers[std::size_t(i)]));
                if (lit) {
                    const float light = mix(t[0], t[1], layer.lit[3]), cover = t[3] * opacity;
                    const Rgb shade = rgb(layer.shade), sunny = rgb(layer.lit);
                    Rgb c = mix(shade, sunny, light);
                    c = mix(c, mix(shade, (sunny + Rgb{1, 1, 1} * sunny.peak()) * .5F, .25F + .75F * light),
                            t[2] * layer.rest[3]);
                    c = mix(c, rgb(layer.air), layer.air[3] * smooth(.1F, 1, v));
                    sum += through * (c * cover);
                    through = through * (1 - cover);
                } else {
                    const float flicker =
                        1 + layer.rest[2] * std::sin(pass.view[1] * (1.5F + 3 * t[3]) + 40 * t[3]);
                    const auto shine = [&](float value) {
                        return std::clamp(value * opacity * flicker, 0.F, 1.F);
                    };
                    const Rgb light{shine(t[0] * layer.shade[0]), shine(t[1] * layer.shade[1]),
                                    shine(t[2] * layer.shade[2])};
                    sum += through * light;
                    through = through * Rgb{1 - light.r, 1 - light.g, 1 - light.b};
                }
            }
            Rgb sky = rgb(pass.sky[0]);
            for (std::size_t k = 1; k < pass.sky.size(); ++k) {
                sky = mix(sky, rgb(pass.sky[k]), smooth(pass.sky[k - 1][3], pass.sky[k][3], py));
            }
            out.at(column, row) = sum + through * sky;
        }
    }
    return out;
}
} // namespace prkos::aether
