// The pigment of the buildings' material (prkos/procgen/buildings/material.hpp): how much of the mass has
// each colour, that the field has no steps and no seams along the axes, how wide the edges between two
// colours are, and that a level's values are kept within their ranges. The shader is held to the same field
// by terrain_shading_tests. Prints the shares and the edges it measured.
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
    bool same = true, moved = false;
    for (int k = 0; k < 200; ++k) {
        const Place p{at[0] + .31f * float(k), at[1], at[2]};
        same = same && pigmentShares(a, p) == pigmentShares(b, p);
        Material other;
        other.seed = 1;
        moved = moved || furthest(pigmentShares(a, p), pigmentShares(other, p)) > .5f;
    }
    expect(same, "the palette, the strength, the relief and the wear leave the pattern where it is");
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
               refused([](Material& m) { m.wear = nan; }) && refused([](Material& m) { m.patchM = nan; }),
           "a value outside its range is not");
}
} // namespace

int main() {
    shares();
    continuity();
    choices();
    if (failures == 0) {
        std::printf("building material: ok\n");
    }
    return failures == 0 ? 0 : 1;
}
