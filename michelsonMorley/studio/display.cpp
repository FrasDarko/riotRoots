#include "studio/display.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

namespace michelsonMorley {
namespace aether = prkos::aether;

namespace {
/// One horizontal and vertical box pass, both traversed in row order. Keep the sum per column
/// for the vertical pass so the next row reads contiguous pixels instead of striding over the image.
void boxPass(aether::Grid<aether::Rgb>& image, int r, aether::Grid<aether::Rgb>& temp,
             std::vector<aether::Rgb>& columns) {
    const int w = image.size.width, h = image.size.height;
    const float norm = 1.f / float(2 * r + 1);
    const auto slide = [](aether::Rgb sum, aether::Rgb in, aether::Rgb out) {
        return aether::Rgb{sum.r + in.r - out.r, sum.g + in.g - out.g, sum.b + in.b - out.b};
    };
    for (int j = 0; j < h; ++j) {
        aether::Rgb sum{};
        for (int i = -r; i <= r; ++i) {
            sum += image.at(std::clamp(i, 0, w - 1), j);
        }
        for (int i = 0; i < w; ++i) {
            temp.at(i, j) = sum * norm;
            sum = slide(sum, image.at(std::min(i + r + 1, w - 1), j), image.at(std::max(i - r, 0), j));
        }
    }
    std::fill(columns.begin(), columns.end(), aether::Rgb{});
    for (int j = -r; j <= r; ++j) {
        for (int i = 0; i < w; ++i) {
            columns[std::size_t(i)] += temp.at(i, std::clamp(j, 0, h - 1));
        }
    }
    for (int j = 0; j < h; ++j) {
        const int in = std::min(j + r + 1, h - 1), out = std::max(j - r, 0);
        for (int i = 0; i < w; ++i) {
            auto& sum = columns[std::size_t(i)];
            image.at(i, j) = sum * norm;
            sum = slide(sum, temp.at(i, in), temp.at(i, out));
        }
    }
}

/// A Gaussian of standard deviation `sigma` pixels, as three box passes each way.
void blur(aether::Grid<aether::Rgb>& image, double sigma) {
    const int r = bloomBoxRadius(sigma);
    if (r == 0 || image.size.cells() == 0) {
        return;
    }
    aether::Grid<aether::Rgb> temp(image.size);
    std::vector<aether::Rgb> columns(std::size_t(image.size.width));
    for (int pass = 0; pass < 3; ++pass) {
        boxPass(image, r, temp, columns);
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
    const auto encode = [](float x) {
        const float s = x <= .0031308f ? 12.92f * x : 1.055f * std::pow(x, 1 / 2.4f) - .055f;
        return std::uint8_t(std::lround(std::clamp(s, 0.f, 1.f) * 255));
    };
    // At its steepest, sRGB gains 255 * 12.92 codes per unit, so a 1/4096 bin crosses at
    // most one boundary. Locate each boundary at float precision once, using the same rounding
    // as the scalar conversion. Dark backgrounds then cost just as little as bright ones.
    struct Bin {
        float boundary = 2;
        std::uint8_t code = 0;
    };
    constexpr int bins = 4096;
    static const auto table = [encode] {
        std::array<Bin, bins + 1> values{};
        for (int i = 0; i < bins; ++i) {
            Bin& bin = values[std::size_t(i)];
            float lo = float(i) / bins, hi = float(i + 1) / bins;
            const auto next = encode(hi);
            values[std::size_t(i + 1)].code = next;
            if (next != bin.code) {
                for (;;) {
                    const float mid = (lo + hi) * .5f;
                    if (mid == lo || mid == hi) {
                        break;
                    }
                    if (encode(mid) == bin.code) {
                        lo = mid;
                    } else {
                        hi = mid;
                    }
                }
                bin.boundary = hi;
            }
        }
        return values;
    }();
    const auto& bin = table[std::size_t(c * bins)];
    return std::uint8_t(bin.code + int(c >= bin.boundary));
}

int bloomBoxRadius(double sigma) {
    // Three boxes of width w have the variance 3 (w^2 - 1) / 12 of one Gaussian.
    return sigma > .3 ? std::max(1, int(std::lround((std::sqrt(4 * sigma * sigma + 1) - 1) / 2))) : 0;
}

aether::Grid<aether::Rgb> standInImage(const aether::GridMap& map, std::span<const Silhouette> silhouettes,
                                       aether::Rgb background) {
    const aether::GridSize size = map.size;
    aether::Grid<aether::Rgb> scene(size, background);
    // 1. The stand-in scene: flat silhouettes, 3 x 3 samples per pixel for their edges.
    if (map.valid()) {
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
            // A solid axis-aligned block only needs the nine coverage samples at its edges.
            const bool block =
                s.parts.size() == 1 && s.parts.front().kind == PartKind::Quad &&
                std::ranges::all_of(s.parts.front().points, [&](WorldPoint p) {
                    return (p.x == b.left || p.x == b.right) && (p.y == b.top || p.y == b.bottom);
                });
            for (int j = j0; j <= j1; ++j) {
                for (int i = i0; i <= i1; ++i) {
                    if (block && i >= lo.x && i + 1 <= hi.x && j >= lo.y && j + 1 <= hi.y) {
                        scene.at(i, j) = s.colour;
                        continue;
                    }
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
    return scene;
}

aether::Grid<aether::Rgb> composedHdr(const aether::ReferenceFrame& reference,
                                      std::span<const Silhouette> silhouettes, aether::Rgb background,
                                      const DisplaySettings& settings) {
    const aether::GridSize size = reference.output.size;
    const aether::GridMap& map = reference.map;
    aether::GridMap sceneMap = map;
    sceneMap.size = size;
    auto scene = settings.standInScene ? standInImage(sceneMap, silhouettes, background)
                                       : aether::Grid<aether::Rgb>(size);
    // 2. Aether over the scene: out = aether + (1 - a) scene.
    auto& out = scene;
    bool hasBloom = false;
    for (std::size_t k = 0; k < out.cells.size(); ++k) {
        const auto& paint = reference.output.cells[k];
        const aether::Rgba a = paint.colour;
        out.cells[k] = a.rgb() + scene.cells[k] * (1 - a.a);
        hasBloom = hasBloom || paint.bloom != aether::Rgb{};
    }
    // 3. Bloom from Aether's bloom share, in one place.
    if (hasBloom && settings.bloom && settings.bloomStrength > 0 && map.valid()) {
        aether::Grid<aether::Rgb> halo(size);
        for (std::size_t k = 0; k < halo.cells.size(); ++k) {
            halo.cells[k] = reference.output.cells[k].bloom;
        }
        blur(halo, settings.bloomRadiusM / map.cellWidth());
        for (std::size_t k = 0; k < out.cells.size(); ++k) {
            out.cells[k] += halo.cells[k] * settings.bloomStrength;
        }
    }
    return scene;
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
