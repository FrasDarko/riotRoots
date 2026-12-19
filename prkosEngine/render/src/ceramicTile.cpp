#include "ceramicTile.hpp"
#include "gpuResources.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <stdexcept>

namespace prkos::paint {
namespace {
using Json = nlohmann::json;
// The grey values of a square PNG.
std::vector<std::uint8_t> readGrey(const std::filesystem::path& file, std::uint32_t pixels) {
    std::ifstream stream(file, std::ios::binary);
    const std::vector<std::uint8_t> encoded{std::istreambuf_iterator<char>(stream), {}};
    std::vector<Uint8> rgba;
    Uint32 w = 0, h = 0;
    if (!stream || !decodePng(encoded, rgba, w, h)) {
        throw std::runtime_error("Cannot read the ceramic map " + file.string());
    }
    if (w != pixels || h != pixels) {
        throw std::runtime_error("The ceramic map " + file.string() +
                                 " is not as large as its manifest says");
    }
    std::vector<std::uint8_t> grey(size_t(w) * h);
    for (size_t i = 0; i < grey.size(); ++i) {
        grey[i] = rgba[i * 4];
    }
    return grey;
}
double positive(const Json& record, const char* key) {
    const double value = record.at(key).get<double>();
    if (!(value > 0) || !std::isfinite(value)) {
        throw std::runtime_error(std::string("The ceramic manifest's ") + key + " must be positive");
    }
    return value;
}
std::uint32_t side(const Json& record) {
    const auto pixels = record.at("pixels").get<std::uint32_t>();
    if (pixels < 1 || pixels > 4096) {
        throw std::runtime_error("The ceramic manifest's pixels are out of range");
    }
    return pixels;
}
} // namespace

std::vector<std::uint8_t> repeatingSlopes(std::span<const std::uint8_t> values, std::uint32_t pixels,
                                          double unit, double periodM, double range) {
    const size_t n = pixels;
    const double perStep = unit / (2 * periodM / double(n)) / range * 127;
    const auto code = [&](std::uint8_t before, std::uint8_t after) {
        return std::uint8_t(
            std::lround(128 + std::clamp((double(after) - double(before)) * perStep, -127., 127.)));
    };
    std::vector<std::uint8_t> slopes(n * n * 2);
    for (size_t y = 0; y < n; ++y) {
        for (size_t x = 0; x < n; ++x) {
            slopes[(y * n + x) * 2] = code(values[y * n + (x + n - 1) % n], values[y * n + (x + 1) % n]);
            slopes[(y * n + x) * 2 + 1] = code(values[(y + n - 1) % n * n + x], values[(y + 1) % n * n + x]);
        }
    }
    return slopes;
}

CeramicTile loadCeramicTile(const std::filesystem::path& materials) {
    CeramicTile tile;
    tile.surface = {128, 0, 128, 128};
    tile.wear = {0, 0, 128, 128};
    const auto folder = materials / "ceramic";
    std::ifstream stream(folder / "manifest.json");
    if (!stream) {
        return tile;
    }
    const Json data = Json::parse(stream);
    if (data.at("version") != 1) {
        throw std::runtime_error("Unsupported ceramic manifest");
    }
    const auto map = [&](const Json& record, const char* name, std::uint32_t pixels) {
        return readGrey(folder / record.at("maps").at(name).get<std::string>(), pixels);
    };
    const auto pack = [](std::span<const std::uint8_t> r, std::span<const std::uint8_t> g,
                         std::span<const std::uint8_t> slopes) {
        std::vector<std::uint8_t> rgba(r.size() * 4);
        for (size_t i = 0; i < r.size(); ++i) {
            rgba[i * 4] = r[i];
            rgba[i * 4 + 1] = g.empty() ? std::uint8_t(0) : g[i];
            rgba[i * 4 + 2] = slopes[i * 2];
            rgba[i * 4 + 3] = slopes[i * 2 + 1];
        }
        return rgba;
    };
    const auto& surface = data.at("surface");
    tile.pixels = side(surface);
    tile.periodM = positive(surface, "sizeM");
    tile.toneShare = positive(surface, "toneShare");
    tile.surface = pack(map(surface, "tone", tile.pixels), {},
                        repeatingSlopes(map(surface, "height", tile.pixels), tile.pixels,
                                        positive(surface, "reliefM") / 127, tile.periodM, tile.slopeRange));
    if (data.contains("wear")) {
        const auto& wear = data.at("wear");
        tile.wearPixels = side(wear);
        tile.wearPeriodM = positive(wear, "sizeM");
        const auto chips = map(wear, "chips", tile.wearPixels);
        tile.wear =
            pack(chips, map(wear, "scratches", tile.wearPixels),
                 repeatingSlopes(chips, tile.wearPixels, 1 / 255., tile.wearPeriodM, tile.growthRange));
    }
    return tile;
}
} // namespace prkos::paint
