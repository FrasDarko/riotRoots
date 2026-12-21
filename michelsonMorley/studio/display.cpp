#include "studio/display.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace michelsonMorley {
namespace aether = prkos::aether;

namespace {
/// One box pass of half width `r` along rows (horizontal) or columns, edges clamped.
void boxPass(aether::Grid<aether::Rgb>& image, int r, bool horizontal) {
    const int w = image.size.width, h = image.size.height;
    const int lines = horizontal ? h : w, length = horizontal ? w : h;
    std::vector<aether::Rgb> line(static_cast<std::size_t>(length));
    const float norm = 1.f / float(2 * r + 1);
    for (int l = 0; l < lines; ++l) {
        auto at = [&](int i) -> aether::Rgb& { return horizontal ? image.at(i, l) : image.at(l, i); };
        for (int i = 0; i < length; ++i) {
            line[std::size_t(i)] = at(i);
        }
        aether::Rgb sum{};
        for (int i = -r; i <= r; ++i) {
            sum += line[std::size_t(std::clamp(i, 0, length - 1))];
        }
        for (int i = 0; i < length; ++i) {
            at(i) = sum * norm;
            const aether::Rgb in = line[std::size_t(std::clamp(i + r + 1, 0, length - 1))];
            const aether::Rgb out = line[std::size_t(std::clamp(i - r, 0, length - 1))];
            sum = {sum.r + in.r - out.r, sum.g + in.g - out.g, sum.b + in.b - out.b};
        }
    }
}

/// A Gaussian of standard deviation `sigma` pixels, as three box passes each way.
void blur(aether::Grid<aether::Rgb>& image, double sigma) {
    if (!(sigma > .3) || image.size.cells() == 0) {
        return;
    }
    // Three boxes of width w have the variance 3 (w^2 - 1) / 12 of one Gaussian: w = sqrt(4 sigma^2 + 1).
    const int r = std::max(1, int(std::lround((std::sqrt(4 * sigma * sigma + 1) - 1) / 2)));
    for (int pass = 0; pass < 3; ++pass) {
        boxPass(image, r, true);
        boxPass(image, r, false);
    }
}

float toneMapped(float x, ToneMap t) {
    x = std::max(0.f, std::isfinite(x) ? x : 0.f);
    return t == ToneMap::Reinhard ? x / (1 + x) : std::min(x, 1.f);
}

std::string numberText(double v) {
    char text[32];
    std::snprintf(text, sizeof text, "%.3g", v);
    return text;
}
} // namespace

const char* toneMapName(ToneMap toneMap) {
    return toneMap == ToneMap::Reinhard ? "reinhard" : "clip";
}

std::uint8_t encodeSrgb(float linear) {
    const float c = std::clamp(std::isfinite(linear) ? linear : 0.f, 0.f, 1.f);
    const float s = c <= .0031308f ? 12.92f * c : 1.055f * std::pow(c, 1 / 2.4f) - .055f;
    return std::uint8_t(std::lround(std::clamp(s, 0.f, 1.f) * 255));
}

aether::Grid<aether::Rgb> composedHdr(const aether::ReferenceFrame& reference,
                                      std::span<const Silhouette> silhouettes, aether::Rgb background,
                                      const DisplaySettings& settings) {
    const aether::GridSize size = reference.output.size;
    const aether::GridMap& map = reference.map;
    aether::Grid<aether::Rgb> scene(size, settings.standInScene ? background : aether::Rgb{});
    // 1. The stand-in scene: flat silhouettes, 3 x 3 samples per pixel for their edges.
    if (settings.standInScene && map.valid()) {
        constexpr int n = 3;
        const double pw = map.cellWidth(), ph = map.cellHeight();
        for (const Silhouette& s : silhouettes) {
            const aether::PlaneRect b = partsBounds(s.parts);
            if (s.parts.empty() || b.empty()) {
                continue;
            }
            const WorldPoint lo = map.toCells({b.left, b.top}), hi = map.toCells({b.right, b.bottom});
            const int i0 = std::max(0, int(std::floor(lo.x))), j0 = std::max(0, int(std::floor(lo.y)));
            const int i1 = std::min(size.width - 1, int(std::floor(hi.x)));
            const int j1 = std::min(size.height - 1, int(std::floor(hi.y)));
            for (int j = j0; j <= j1; ++j) {
                for (int i = i0; i <= i1; ++i) {
                    int inside = 0;
                    for (int sy = 0; sy < n; ++sy) {
                        for (int sx = 0; sx < n; ++sx) {
                            const WorldPoint p{map.area.left + (i + (sx + .5) / n) * pw,
                                               map.area.top + (j + (sy + .5) / n) * ph};
                            inside +=
                                std::any_of(s.parts.begin(), s.parts.end(),
                                            [&](const SolidPart& part) { return partContains(part, p); })
                                    ? 1
                                    : 0;
                        }
                    }
                    if (inside > 0) {
                        const float c = float(inside) / float(n * n);
                        aether::Rgb& px = scene.at(i, j);
                        px = px * (1 - c) + s.colour * c;
                    }
                }
            }
        }
    }
    // 2. Aether over the scene: out = aether + (1 - a) scene.
    aether::Grid<aether::Rgb> out(size);
    for (std::size_t k = 0; k < out.cells.size(); ++k) {
        const aether::Rgba a = reference.output.cells[k].colour;
        out.cells[k] = a.rgb() + scene.cells[k] * (1 - a.a);
    }
    // 3. Bloom from Aether's bloom share, in one place.
    if (settings.bloom && settings.bloomStrength > 0 && map.valid()) {
        aether::Grid<aether::Rgb> halo(size);
        for (std::size_t k = 0; k < halo.cells.size(); ++k) {
            halo.cells[k] = reference.output.cells[k].bloom;
        }
        blur(halo, settings.bloomRadiusM / map.cellWidth());
        for (std::size_t k = 0; k < out.cells.size(); ++k) {
            out.cells[k] += halo.cells[k] * settings.bloomStrength;
        }
    }
    return out;
}

DisplayImage displayFinal(const aether::ReferenceFrame& reference, std::span<const Silhouette> silhouettes,
                          aether::Rgb background, const DisplaySettings& settings) {
    DisplayImage picture;
    picture.map = reference.map;
    picture.width = reference.output.size.width;
    picture.height = reference.output.size.height;
    const aether::Grid<aether::Rgb> hdr = composedHdr(reference, silhouettes, background, settings);
    const float exposure = std::exp2(settings.exposureEv);
    picture.rgba.resize(hdr.cells.size() * 4);
    for (std::size_t k = 0; k < hdr.cells.size(); ++k) {
        const aether::Rgb c = hdr.cells[k] * exposure;
        picture.rgba[4 * k + 0] = encodeSrgb(toneMapped(c.r, settings.toneMap));
        picture.rgba[4 * k + 1] = encodeSrgb(toneMapped(c.g, settings.toneMap));
        picture.rgba[4 * k + 2] = encodeSrgb(toneMapped(c.b, settings.toneMap));
        picture.rgba[4 * k + 3] = 255;
    }
    picture.label =
        "final: Aether over the stand-in scene, exposure " + numberText(settings.exposureEv) + " EV, " +
        (settings.bloom ? "bloom " + numberText(settings.bloomStrength) : std::string("no bloom")) + ", " +
        toneMapName(settings.toneMap) + ", sRGB";
    return picture;
}

DisplayImage displayFinal(const PreviewFrame& frame, const DisplaySettings& settings) {
    return displayFinal(frame.reference, frame.silhouettes, frame.background, settings);
}

DisplayImage displayChannel(const aether::ViewImage& image, aether::View view, ChannelScale scale) {
    DisplayImage picture;
    picture.map = image.map;
    if (image.image.size.cells() == 0) {
        picture.label = std::string(aether::viewName(view)) + ": not kept by this frame";
        return picture;
    }
    // Channels Aether already maps to 0..1 (coverage, density as rho / (1 + rho), transmittance, velocity)
    // stay at scale 1 when automatic; HDR channels have their brightest value put at white.
    const bool unitRange = view == aether::View::Coverage || view == aether::View::Density ||
                           view == aether::View::Transmittance || view == aether::View::Velocity;
    float s = scale.scale;
    if (scale.automatic) {
        float peak = 0;
        for (const aether::Rgba& c : image.image.cells) {
            peak = std::max(peak, std::isfinite(c.r) ? std::max({c.r, c.g, c.b}) : 0.f);
        }
        s = unitRange || !(peak > 0) ? 1.f : 1.f / peak;
    }
    picture.width = image.image.size.width;
    picture.height = image.image.size.height;
    picture.rgba.resize(image.image.cells.size() * 4);
    for (std::size_t k = 0; k < image.image.cells.size(); ++k) {
        const aether::Rgba c = image.image.cells[k];
        picture.rgba[4 * k + 0] = encodeSrgb(c.r * s);
        picture.rgba[4 * k + 1] = encodeSrgb(c.g * s);
        picture.rgba[4 * k + 2] = encodeSrgb(c.b * s);
        picture.rgba[4 * k + 3] = 255;
    }
    picture.label = std::string(aether::viewName(view)) + " x" + numberText(s) + " (display scale" +
                    (scale.automatic ? ", automatic" : "") + "; not a measurement)" +
                    (view == aether::View::Density ? ", density shown as rho / (1 + rho)" : "");
    return picture;
}

ImageFit fitImage(double panelLeft, double panelTop, double panelWidth, double panelHeight, int imageWidth,
                  int imageHeight, double viewZoom, WorldPoint viewPan) {
    ImageFit fit;
    fit.imageWidth = imageWidth;
    fit.imageHeight = imageHeight;
    if (imageWidth <= 0 || imageHeight <= 0 || !(panelWidth > 0) || !(panelHeight > 0)) {
        return fit;
    }
    const double scale =
        std::min(panelWidth / imageWidth, panelHeight / imageHeight) * std::max(viewZoom, 1e-6);
    fit.width = imageWidth * scale;
    fit.height = imageHeight * scale;
    fit.left = panelLeft + (panelWidth - fit.width) / 2 + viewPan.x;
    fit.top = panelTop + (panelHeight - fit.height) / 2 + viewPan.y;
    return fit;
}

std::optional<WorldPoint> panelToWorld(const ImageFit& fit, double x, double y,
                                       const aether::GridMap& imageMap) {
    if (!(fit.width > 0) || !(fit.height > 0) || !imageMap.valid()) {
        return std::nullopt;
    }
    const double u = (x - fit.left) / fit.width, v = (y - fit.top) / fit.height;
    if (u < 0 || v < 0 || u >= 1 || v >= 1) {
        return std::nullopt; // on an empty bar or outside the panel
    }
    return WorldPoint{imageMap.area.left + u * imageMap.area.width(),
                      imageMap.area.top + v * imageMap.area.height()};
}

WorldPoint worldToPanel(const ImageFit& fit, WorldPoint world, const aether::GridMap& imageMap) {
    const WorldPoint uv = imageMap.toUv(world);
    return {fit.left + uv.x * fit.width, fit.top + uv.y * fit.height};
}
} // namespace michelsonMorley
