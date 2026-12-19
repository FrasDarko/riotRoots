// The fine surface of the buildings' ceramic: how the slopes are derived from its height, and whether the
// maps in assets/materials/ceramic keep the rules of their manifest and README. Headless.
//
//     ceramic_tile_tests <assets/materials>
//
// Prints what it measured of the maps. The plain placeholders (128 everywhere) keep the rules too.
#include "render/src/ceramicTile.hpp"
#include "render/src/gpuResources.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <iterator>
#include <numbers>
#include <string>

using namespace prkos::paint;

namespace {
int failures = 0;
void expect(bool ok, const std::string& what) {
    if (!ok) {
        ++failures;
        std::cerr << "FAIL " << what << '\n';
    }
}

void slopes() {
    constexpr std::uint32_t n = 64;
    const std::vector<std::uint8_t> flat(n * n, 128);
    expect(std::ranges::all_of(repeatingSlopes(flat, n, .001, 1, .5), [](auto c) { return c == 128; }),
           "a level height has no slope, exactly");
    // A wave that repeats with the tile, running along u: 8 mm high over 1 m.
    std::vector<std::uint8_t> wave(n * n);
    for (std::uint32_t y = 0; y < n; ++y) {
        for (std::uint32_t x = 0; x < n; ++x) {
            wave[y * n + x] =
                std::uint8_t(std::lround(128 + 120 * std::sin(2 * std::numbers::pi * double(x) / n)));
        }
    }
    const auto s = repeatingSlopes(wave, n, .004 / 120, 1, .05);
    bool right = true;
    for (std::uint32_t y = 0; y < n; ++y) {
        for (std::uint32_t x = 0; x < n; ++x) { // a step of the height is 2.7 codes
            const double expected =
                .004 * 2 * std::numbers::pi * std::cos(2 * std::numbers::pi * double(x) / n) / .05 * 127;
            right =
                right && std::abs(s[(y * n + x) * 2] - 128 - expected) < 3 && s[(y * n + x) * 2 + 1] == 128;
        }
    }
    expect(right,
           "the slope is the height's, rising positive along u, in metres per metre, over the edges too");
}

struct Grey {
    std::vector<std::uint8_t> at;
    std::uint32_t n{};
};
// A map that must be a greyscale PNG of 8 bits without transparency.
Grey read(const std::filesystem::path& file, std::uint32_t pixels) {
    std::ifstream stream(file, std::ios::binary);
    const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(stream), {}};
    const auto name = file.filename().string();
    expect(bytes.size() > 26 && bytes[24] == 8 && bytes[25] == 0, name + " is an 8-bit greyscale PNG");
    std::vector<Uint8> rgba;
    Uint32 w = 0, h = 0;
    Grey grey{{}, pixels};
    if (!decodePng(bytes, rgba, w, h) || w != pixels || h != pixels) {
        expect(false, name + " decodes to the manifest's size");
        grey.at.assign(size_t(pixels) * pixels, 128);
        return grey;
    }
    for (size_t i = 0; i < rgba.size(); i += 4) {
        grey.at.push_back(rgba[i]);
    }
    return grey;
}
void rules(const std::string& name, const Grey& map) {
    const size_t n = map.n;
    double sum = 0, squares = 0;
    for (const auto v : map.at) {
        sum += v;
        squares += double(v) * v;
    }
    const double mean = sum / double(n * n),
                 deviation = std::sqrt(std::max(0., squares / double(n * n) - mean * mean));
    // Steps from texel to texel: those over the tile's edges against all the others.
    double inside = 0, across = 0;
    for (size_t k = 0; k < n; ++k) {
        for (size_t j = 0; j < n; ++j) {
            const double step = std::abs(map.at[k * n + j] - map.at[k * n + (j + 1) % n]) +
                                std::abs(map.at[j * n + k] - map.at[(j + 1) % n * n + k]);
            (j + 1 == n ? across : inside) += step / 2;
        }
    }
    inside /= double(n * (n - 1));
    across /= double(n);
    // Nothing as large as a patch of pigment: every sixteenth of the tile is as light as the whole.
    double largest = 0;
    const size_t part = n / 4;
    for (size_t by = 0; by < 4; ++by) {
        for (size_t bx = 0; bx < 4; ++bx) {
            double block = 0;
            for (size_t y = 0; y < part; ++y) {
                for (size_t x = 0; x < part; ++x) {
                    block += map.at[(by * part + y) * n + bx * part + x];
                }
            }
            largest = std::max(largest, std::abs(block / double(part * part) - mean));
        }
    }
    std::cout << name << ": mean " << mean << ", deviation " << deviation << ", steps " << inside
              << " inside and " << across << " over the edges, a sixteenth at most " << largest
              << " off the mean\n";
    expect(std::abs(mean - 128) <= 1.5, name + " has a mean of 128");
    expect(across <= 1.5 * inside + .5, name + " repeats without a seam");
    expect(largest <= 8, name + " has no large patches");
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "Usage: ceramic_tile_tests <assets/materials>\n";
        return 2;
    }
    try {
        slopes();
        const std::filesystem::path materials = argv[1];
        const auto plain = loadCeramicTile(materials / "no such folder");
        expect(plain.surface == std::vector<std::uint8_t>{128, 0, 128, 128} && plain.toneShare == 0,
               "without a ceramic the tile is plain");
        std::ifstream stream(materials / "ceramic/manifest.json");
        const auto surface = nlohmann::json::parse(stream).at("surface");
        const auto pixels = surface.at("pixels").get<std::uint32_t>();
        const auto tone =
                       read(materials / "ceramic" / surface.at("maps").at("tone").get<std::string>(), pixels),
                   height = read(materials / "ceramic" / surface.at("maps").at("height").get<std::string>(),
                                 pixels);
        rules("tone", tone);
        rules("height", height);
        const auto tile = loadCeramicTile(materials);
        expect(tile.surface.size() == size_t(pixels) * pixels * 4 && tile.wearPixels > 1,
               "the tile and its wear are packed");
        std::vector<double> degrees;
        for (size_t i = 0; i < tile.surface.size(); i += 4) {
            const double u = (tile.surface[i + 2] - 128) / 127. * tile.slopeRange,
                         v = (tile.surface[i + 3] - 128) / 127. * tile.slopeRange;
            degrees.push_back(std::atan(std::hypot(u, v)) * 180 / std::numbers::pi);
        }
        std::ranges::sort(degrees);
        const auto quantile = [&](double q) { return degrees[size_t(q * double(degrees.size() - 1))]; };
        std::cout << "relief: the surface leans " << quantile(.5) << " degrees at the median, "
                  << quantile(.95) << " at 95 % and " << quantile(.999) << " at 99.9 %\n";
        expect(quantile(.95) <= 8, "95 % of the surface leans no more than 8 degrees");
        expect(quantile(.999) <= 18, "99.9 % of the surface leans no more than 18 degrees");
    } catch (const std::exception& error) {
        std::cerr << "FAIL " << error.what() << '\n';
        return 1;
    }
    std::cout << (failures ? "failed\n" : "the ceramic keeps its rules\n");
    return failures ? 1 : 0;
}
