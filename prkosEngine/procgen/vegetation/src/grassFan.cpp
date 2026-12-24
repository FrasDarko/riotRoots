#include "grassAtlas.hpp"
#include "prkos/core/localSeed.hpp"
#include <algorithm>
#include <cmath>

namespace prkos::grass {
namespace {
// Paint in local crown space. The subpixel buffer holds one layer at a time.
constexpr int scale = 2, width = scale * atlasWidth, height = scale * atlasHeight;
struct LeafPixel {
    std::uint8_t tone{}, depth{}, fold{};
};
struct Leaf {
    double foot, reach, rise, drop, breadth, light, depth, bow, twist, turn;
};
struct Point {
    double x, y;
};
Point centre(const Leaf& leaf, double t) {
    double u = 1 - t;
    // A shared bow sets the direction of a bunch. Independent handles let
    // individual blades open, cross and finally turn down at different times.
    double x = leaf.foot + leaf.reach * t * (.16 * u * u + (1.48 + .42 * leaf.drop) * u * t + t * t) +
               4 * u * t * (leaf.bow + leaf.turn * (t - .5));
    double y = leaf.rise * t *
               ((2.20 + .24 * leaf.drop) * u * u + (2.92 + 1.12 * leaf.drop) * u * t +
                (1 - .93 * leaf.drop) * t * t);
    return {x * width, y * height};
}
std::uint8_t channel(double value) {
    return std::uint8_t(std::clamp(int(255 * value + .5), 1, 255));
}
// Orthogonal distance from a tapered ribbon segment. Interpolate the blade
// coordinate along the segment as well as across it to avoid bands on the arch.
void paint(std::vector<LeafPixel>& canvas, const Leaf& leaf) {
    constexpr int steps = 64;
    auto a = centre(leaf, 0);
    for (int i = 1; i <= steps; ++i) {
        auto b = centre(leaf, double(i) / steps);
        double dx = b.x - a.x, dy = b.y - a.y;
        double length = std::sqrt(dx * dx + dy * dy);
        if (length < .00001) {
            a = b;
            continue;
        }
        dx /= length;
        dy /= length;
        double mid = (i - .5) / steps;
        // A folded blade narrows as it turns edge-on and opens again past the twist.
        double twist = std::clamp(leaf.twist + leaf.turn * 27 * (mid - .45), -1., 1.);
        double half = leaf.breadth * width * .5 * (.63 + .37 * std::abs(twist)) * (1 + .63 * mid);
        double radius = half * (1 - double(i - 1) / steps);
        int x0 = std::max(0, int(std::floor(std::min(a.x, b.x) - radius)));
        int x1 = std::min(width - 1, int(std::ceil(std::max(a.x, b.x) + radius)));
        int y0 = std::max(0, int(std::floor(std::min(a.y, b.y) - radius)));
        int y1 = std::min(height - 1, int(std::ceil(std::max(a.y, b.y) + radius)));
        for (int y = y0; y <= y1; ++y) {
            for (int x = x0; x <= x1; ++x) {
                double rx = x + .5 - a.x, ry = y + .5 - a.y;
                double along = rx * dx + ry * dy;
                double cross = rx * dy - ry * dx;
                double d = std::clamp(along, 0., length);
                double t = (i - 1 + d / length) / steps;
                double r = half * (1 - t);
                if (r <= 0 || cross * cross + (along - d) * (along - d) > r * r) {
                    continue;
                }
                auto& pixel = canvas[y * width + x];
                auto z = channel(leaf.depth + .055 * t);
                if (pixel.depth > z) {
                    continue;
                }
                double side = cross / r;
                double fold = std::clamp((side - .19 * twist) * 7., -1., 1.) * twist;
                double ridge = std::max(0., 1. - std::abs(side - .19 * twist) * 7.);
                double lit =
                    leaf.light * (.06 + .94 * std::min(1., t * 1.27)) * (1 - .28 * leaf.drop * t * t);
                double stroke = .91 + .10 * ridge - .10 * side * side + .035 * side;
                pixel = {channel(lit * stroke), z, channel(.5 + .49 * fold)};
            }
        }
        a = b;
    }
}
// Nearby blades closer to the viewer cast a short soft shadow. Only the
// shaded leaf changes colour. Air between the blades remains transparent.
void resolve(const std::vector<LeafPixel>& canvas, std::span<std::uint8_t> image) {
    for (int y = 0; y < height; y += scale) {
        for (int x = 0; x < width; x += scale) {
            int coverage = 0, tone = 0, depth = 0, fold = 0;
            for (int j = 0; j < scale; ++j) {
                for (int k = 0; k < scale; ++k) {
                    int n = (y + j) * width + x + k;
                    auto pixel = canvas[n];
                    if (!pixel.depth) {
                        continue;
                    }
                    int shadow = 0;
                    if (x >= 16 && x + 16 < width && y + 16 < height) {
                        for (int offset : {-6, 6, 6 * width - 11, 6 * width + 11, 14 * width - 2}) {
                            shadow += std::clamp(canvas[n + offset].depth - pixel.depth, 0, 55);
                        }
                    }
                    coverage += 255;
                    tone += pixel.tone * (1024 - shadow) / 1024;
                    depth += pixel.depth;
                    fold += pixel.fold;
                }
            }
            auto at = 4 * ((y / scale) * atlasWidth + x / scale);
            int i = 0;
            for (int total : {coverage, tone, depth, fold}) {
                image[at + i++] = std::uint8_t((total + scale * scale / 2) / (scale * scale));
            }
        }
    }
}
} // namespace
void paintFan(const Style& p, int layer, std::span<std::uint8_t> image) {
    std::vector<LeafPixel> canvas(width * height);
    int index = 0;
    auto random = [&]() { return localSeed(p.seed, {u"crown", layer, ++index}) / 4294967296.; };
    auto jitter = [&]() { return 2 * random() - 1; };
    if (p.profile && layer >= 4) {
        if (layer == 4) {
            // Folded blades of a single broad-leaf rosette.
            for (int i = -6; i <= 6; ++i) {
                double side = i / 6.;
                paint(canvas, {.5 + .04 * side, .40 * side, .97 - .20 * std::abs(side), .65 * side * side,
                               .074 * (1 + .30 * jitter()), .96 + .12 * jitter(), .83 - .48 * std::abs(side),
                               .02 * jitter(), jitter(), .02 * jitter()});
            }
        } else {
            // A narrow cutout. The flower centre and petals occupy the high fold codes.
            paint(canvas, {.50, 0, .81, 0, .055, .70, .2, 0, .15, 0});
            for (int sign : {-1, 1})
                paint(canvas, {.5, .4 * sign, .56, .40, .19, .95, .35, 0, .40, 0});
            for (int y = int(height * .63); y < height; ++y)
                for (int x = 0; x < width; ++x) {
                    double a = (double(x) / width - .5) / .43, b = (double(y) / height - .81) / .18;
                    double r = std::hypot(a, b);
                    if (r < .82 + .15 * std::cos(7 * std::atan2(b, a)))
                        canvas[y * width + x] = {channel(1 - .22 * r), 255, channel(r < .36 ? .1 : .9)};
                }
        }
        resolve(canvas, image);
        return;
    }
    double drift = .045 * jitter();
    double tilt = .10 * jitter();
    // The density control counts the primary blades in a pair of crowns.
    int blades = (p.bladesPerRepeat + layer % 2) / 2;
    for (int row = 0; row < 3; ++row) {
        int count = row == 0 ? blades / 3 : row == 1 ? blades - blades / 3 : int(blades * p.undergrowth + .5);
        for (int first = 0; first < count;) {
            int size = std::min(count - first, 3 + int(random() * 5));
            double sector = (first + .5 * size) / count * 2 - 1;
            double direction = std::clamp(sector + .095 * jitter(), -1., 1.);
            double root = .5 + .149 * sector + .026 * jitter();
            double bow = drift + .038 * jitter();
            double rise = (.87 + .105 * jitter()) * (1. - .13 * sector * sector + tilt * sector);
            double arch = .14 * random() + 1.24 * direction * direction;
            double light = .94 + .15 * jitter();
            double depth = .16 + .34 * row + .11 * jitter();
            if (row == 0) {
                rise *= .88;
                light *= .69;
            } else if (row == 2) {
                rise *= .39 + .34 * random();
                light *= .76;
            }
            for (int j = 0; j < size; ++j) {
                double spread = (j + .5) / size - .5;
                double foot = root + .038 * spread + .008 * jitter();
                double lean = (p.lean + p.leanJitter * jitter()) / p.repeatLength;
                double reach = (.063 + .26 * p.fanSpread) * (direction + .35 * spread) + lean;
                double drop = p.tipDrop * std::clamp(arch + .14 * jitter(), 0., 1.);
                double riseLeaf = std::clamp(rise * (1 + .125 * jitter()), .10, .99);
                double breadth = std::min(.12, p.bladeWidth / p.repeatLength * (1.20 + .40 * jitter()));
                if (row == 2) {
                    foot = .5 + (foot - .5) * 1.32;
                    reach *= .71;
                    breadth *= .82;
                }
                if (p.profile) {
                    breadth = p.bladeWidth / p.repeatLength * (1 + p.profile->widthVariation * jitter());
                    drop *= p.profile->curvature;
                }
                double limit = .493 - .5 * breadth;
                reach = std::clamp(foot + reach, .5 - limit, .5 + limit) - foot;
                paint(canvas, {foot, reach, riseLeaf, drop, breadth, light + .125 * jitter(),
                               depth + .045 * jitter(), bow + .02 * jitter(), jitter(), .067 * jitter()});
            }
            first += size;
        }
    }
    resolve(canvas, image);
}
} // namespace prkos::grass
