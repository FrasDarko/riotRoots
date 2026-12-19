// The pigment of the buildings' material (prkos/procgen/buildings/material.hpp): how much of the mass has
// each colour, that the field has no steps and no seams along the axes, how wide the edges between two
// colours are, and that a level's values are kept within their ranges. The relief of its skin: that the slope
// is the height's, that the height has no steps, how much is crackled, what each strength leaves, and that a
// coarse pixel takes it away. The shader is held to the same fields by terrain_shading_tests. Prints the
// shares, the edges and the slopes it measured.
#include "prkos/procgen/buildings/material.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

using namespace prkos::buildings;

namespace {
int failures = 0;
void expect(bool ok, const std::string& what) {
    if (!ok) {
        std::printf("FAILED: %s\n", what.c_str());
        ++failures;
    }
}
using Place = std::array<float, 3>;
using Shares = std::array<float, pigmentCount>;

float furthest(const Shares& a, const Shares& b) {
    float most = 0;
    for (size_t k = 0; k < pigmentCount; ++k) {
        most = std::max(most, std::abs(a[k] - b[k]));
    }
    return most;
}

// Over 60 x 40 x 10 m on either side of the level's origin, in several patterns.
void shares() {
    std::array<double, pigmentCount> sum{};
    int count = 0;
    bool whole = true;
    for (std::uint32_t seed = 0; seed < 12; ++seed) {
        Material material;
        material.seed = seed * 7919;
        for (float x = -30; x < 30; x += .83f) {
            for (float y = -20; y < 20; y += .79f) {
                for (float z = -1; z < 9; z += 1.37f) {
                    const auto s = pigmentShares(material, {x, y, z});
                    float all = 0;
                    for (size_t k = 0; k < pigmentCount; ++k) {
                        whole = whole && s[k] >= 0 && s[k] <= 1;
                        all += s[k];
                        sum[k] += s[k];
                    }
                    whole = whole && std::abs(all - 1) < 1e-5f;
                    ++count;
                }
            }
        }
    }
    expect(whole, "the shares lie from 0 to 1 and are 1 together");
    constexpr std::array<double, pigmentCount> wanted{.55, .25, .15, .05};
    std::printf("of the mass, %%:");
    for (size_t k = 0; k < pigmentCount; ++k) {
        std::printf(" %.1f", 100 * sum[k] / count);
        expect(std::abs(sum[k] / count - wanted[k]) < .02,
               "a pigment has the share of the mass it is meant to, within 2 %: " + std::to_string(k));
    }
    std::printf("\n");
}

// Along slanting and axis-parallel lines, a millimetre at a time.
void continuity() {
    const Material material;
    float most = 0;
    std::vector<double> edges;
    for (int line = 0; line < 60; ++line) {
        const Place from{-13.f + 1.7f * float(line % 11), -9.f + 2.3f * float(line % 7),
                         .4f * float(line % 9)};
        constexpr std::array<Place, 4> directions{{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {.6f, .64f, .48f}}};
        const Place& along = directions[size_t(line) % 4];
        Shares before{};
        double entered = std::numeric_limits<double>::quiet_NaN();
        for (int step = 0; step <= 8000; ++step) {
            const float t = float(step) * .001f;
            const auto s = pigmentShares(
                material, {from[0] + t * along[0], from[1] + t * along[1], from[2] + t * along[2]});
            if (step > 0) {
                most = std::max(most, furthest(s, before));
            }
            before = s;
            // how far the dominant pigment takes from a tenth to nine tenths, either way
            const bool between = s[0] > .1f && s[0] < .9f;
            if (between && std::isnan(entered)) {
                entered = t;
            } else if (!between && !std::isnan(entered)) {
                edges.push_back(t - entered);
                entered = std::numeric_limits<double>::quiet_NaN();
            }
        }
    }
    std::ranges::sort(edges);
    const double middle = edges[edges.size() / 2];
    std::printf("edges: %zu, the middle one %.1f cm wide; the greatest change in a millimetre %.3f\n",
                edges.size(), 100 * middle, double(most));
    expect(most < .25f, "no place where the pigment jumps");
    expect(middle > .01 && middle < .10, "an edge between two pigments is a few centimetres wide");
}

// Places strewn over 60 x 40 x 9 m, none of them on a lattice of the fields'.
std::vector<Place> places(int count) {
    std::vector<Place> found;
    for (int k = 0; k < count; ++k) {
        const auto along = [&](double step) { return float(std::fmod(double(k) * step, 1.)); };
        found.push_back({-30 + 60 * along(.754877666), -20 + 40 * along(.569840291), 9 * along(.362437)});
    }
    return found;
}
float length(const Place& v) {
    return std::hypot(v[0], v[1], v[2]);
}

void relief() {
    Material material;
    material.seed = 11;
    // The slope is the height's gradient, with the displacement's and the zones' share in it. Between two
    // borders equally near the height has a crease, where a difference straddles both sides.
    constexpr float step = .0005f;
    int alike = 0, steep = 0, sunk = 0;
    float steepest = 0, lowest = 0, highest = -1;
    const auto there = places(40000);
    for (const auto& p : there) {
        const auto r = reliefAt(material, p);
        Place difference{};
        for (size_t k = 0; k < 3; ++k) {
            Place before = p, after = p;
            before[k] -= step;
            after[k] += step;
            difference[k] = (reliefAt(material, after).height - reliefAt(material, before).height) /
                            (after[k] - before[k]);
        }
        const Place off{r.slope[0] - difference[0], r.slope[1] - difference[1], r.slope[2] - difference[2]};
        alike += length(off) < .01f;
        steep += length(r.slope) > .05f;
        sunk += r.height < -.0029f;
        steepest = std::max(steepest, length(r.slope));
        lowest = std::min(lowest, r.height);
        highest = std::max(highest, r.height);
    }
    const auto percent = [&](int count) { return 100. * count / double(there.size()); };
    std::printf("relief: %.2f%% of the slopes are the height's, %.1f%% steeper than 0.05, the steepest %.3f; "
                "from %.2f to %.2f mm, %.0f%% as low as a cell's inside\n",
                percent(alike), percent(steep), double(steepest), double(lowest) * 1000,
                double(highest) * 1000, percent(sunk));
    expect(percent(alike) > 99.5, "the slope is the gradient of the height");
    expect(percent(steep) > 2 && percent(steep) < 30, "cracks are there, and are lines");
    expect(lowest > -.0045f && lowest < -.003f && highest <= 0 && highest > -.0005f,
           "the height runs from a border down to a cell's inside and a fine crack in it");

    // Along lines, half a millimetre at a time: a point the search missed would show as a step.
    float most = 0;
    for (int line = 0; line < 12; ++line) {
        Place p{-9.f + 1.7f * float(line), 3.1f * float(line % 5), .7f * float(line % 4)};
        float before = reliefAt(material, p).height;
        for (int k = 0; k < 8000; ++k) {
            p[size_t(line) % 3] += step;
            const float height = reliefAt(material, p).height;
            most = std::max(most, std::abs(height - before));
            before = height;
        }
    }
    std::printf("the height changes by %.3f mm in half a millimetre at most\n", double(most) * 1000);
    expect(most < .3f * step, "no place where the height jumps");

    // How much is crackled, in several patterns.
    for (const double coverage : {0., .05, .35, .8, 1.}) {
        double crackled = 0, all = 0;
        bool none = true, whole = true;
        for (std::uint32_t seed = 0; seed < 12; ++seed) {
            Material m;
            m.seed = seed * 7919;
            m.crackleCoverage = coverage;
            for (const auto& p : places(8000)) {
                const float here = crackledAt(m, p);
                crackled += here > .5f;
                all += 1;
                none = none && here == 0;
                whole = whole && here == 1;
            }
        }
        expect(std::abs(crackled / all - coverage) < .02,
               "as much of space is crackled as the material says: " + std::to_string(coverage));
        expect(none == (coverage == 0) && whole == (coverage == 1), "and all or nothing at the ends");
    }

    // What is left when one part is taken away.
    const auto extent = [&](auto change) {
        Material m = material;
        change(m);
        float low = 0;
        for (const auto& p : there) {
            low = std::min(low, reliefAt(m, p).height);
        }
        return -low * 1000; // mm
    };
    expect(extent([](Material& m) { m.cellReliefM = m.crackleStrength = 0; }) == 0, "no relief at all");
    expect(std::abs(extent([](Material& m) { m.crackleStrength = 0; }) - 3) < .01f, "cells only");
    const float faint = extent([](Material& m) { m.cellReliefM = m.crackleCoverage = 0; });
    expect(faint > .2f && faint < .2501f, "without crackled zones a quarter of the large cracks");

    // Over a pixel: the mean of what it covers, and nothing of a network it is too coarse for.
    const auto steepness = [&](float pixelM) {
        double sum = 0;
        for (const auto& p : there) {
            const auto slope = reliefAt(material, p, {{pixelM, 0, 0}, {0, pixelM, 0}}).slope;
            sum += std::hypot(slope[0], slope[1]);
        }
        return sum / double(there.size());
    };
    const double fine = steepness(.001f), played = steepness(1 / 80.f), far = steepness(1 / 16.f);
    std::printf("mean slope over a pixel of 1, 12.5 and 62.5 mm: %.4f, %.4f, %.4f\n", fine, played, far);
    expect(fine > played && played > far && far > .001 && steepness(.6f) == 0,
           "the relief grows fainter with the pixel's size and goes");
}

void choices() {
    for (std::uint32_t k = 0; k < palettes.size(); ++k) {
        expect(paletteIndex(palettes[k].id) == k, "a palette is found by its name");
    }
    expect(!paletteIndex("chartreuse") && !paletteIndex(""), "an unknown name is no palette");

    const Place at{3.3f, -2.1f, 1.7f};
    Material a, b;
    b.palette = 3;
    b.strength = .5;
    b.relief = 0;
    b.wear = 1;
    b.cellM = 1.2;
    b.crackleCoverage = 0;
    bool same = true, moved = false, apart = false;
    Material patches;
    patches.palette = 2;
    patches.patchM = 5;
    patches.strength = 0;
    for (int k = 0; k < 200; ++k) {
        const Place p{at[0] + .31f * float(k), at[1], at[2]};
        same = same && pigmentShares(a, p) == pigmentShares(b, p);
        Material other;
        other.seed = 1;
        moved = moved || furthest(pigmentShares(a, p), pigmentShares(other, p)) > .5f;
        same = same && reliefAt(a, p).slope == reliefAt(patches, p).slope;
        apart = apart || reliefAt(a, p).slope != reliefAt(other, p).slope;
    }
    expect(same, "the palette, the strength, the relief and the wear leave the pattern where it is, and the "
                 "colours the relief");
    expect(apart, "another seed is another relief");
    expect(moved, "another seed is another pattern");

    expect(a.valid() && b.valid(), "values inside their ranges are valid");
    const auto refused = [](auto change) {
        Material m;
        change(m);
        return !m.valid();
    };
    constexpr double nan = std::numeric_limits<double>::quiet_NaN();
    expect(refused([](Material& m) { m.palette = std::uint32_t(palettes.size()); }) &&
               refused([](Material& m) { m.patchM = .5; }) && refused([](Material& m) { m.patchM = 9; }) &&
               refused([](Material& m) { m.strength = -.1; }) &&
               refused([](Material& m) { m.relief = 2.1; }) && refused([](Material& m) { m.wear = 1.1; }) &&
               refused([](Material& m) { m.wear = nan; }) && refused([](Material& m) { m.patchM = nan; }) &&
               refused([](Material& m) { m.cellM = .5; }) &&
               refused([](Material& m) { m.cellReliefM = .01; }) &&
               refused([](Material& m) { m.crackleM = .05; }) &&
               refused([](Material& m) { m.crackleStrength = -1; }) &&
               refused([](Material& m) { m.crackleCoverage = 1.1; }),
           "a value outside its range is not");
}
} // namespace

int main() {
    shares();
    continuity();
    relief();
    choices();
    if (failures == 0) {
        std::printf("building material: ok\n");
    }
    return failures == 0 ? 0 : 1;
}
