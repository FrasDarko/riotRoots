#include "prkos/procgen/vegetation/grass.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <fstream>
#include <nlohmann/json.hpp>
#include <stdexcept>

namespace prkos::grass {
Palette loadPalette(const std::filesystem::path& file) {
    try {
        std::ifstream in(file);
        const auto j = nlohmann::json::parse(in);
        auto require = [](bool ok, const char* key) {
            if (!ok) {
                throw std::runtime_error(std::string("Invalid grass palette ") + key);
            }
        };
        auto colour = [&](const char* key) {
            const std::string text = j.at(key);
            std::uint32_t value = 0;
            const auto* end = text.data() + text.size();
            require(text.size() == 7 && text[0] == '#', key);
            const auto read = std::from_chars(text.data() + 1, end, value, 16);
            require(read.ec == std::errc{} && read.ptr == end, key);
            return value;
        };
        auto number = [&](const char* key, double low, double high) {
            const double value = j.at(key);
            require(value >= low && value <= high, key);
            return value;
        };
        require(j.at("format") == "prkos.grass-palette" && j.at("version") == 1, "format");
        return {colour("root"),
                colour("middle"),
                colour("tip"),
                number("tipStart", 0, .95),
                number("blendStrength", 0, 1),
                number("clumpVariation", 0, .5)};
    } catch (const std::exception& e) {
        throw std::runtime_error(file.string() + " - " + e.what());
    }
}
double meanLight(const Atlas& atlas, int layers) {
    if (atlas.size() != atlasBytes || layers < 1 || layers > atlasLayers) {
        throw std::invalid_argument("Incomplete grass atlas");
    }
    // The channels are multiplied by coverage, so the sums weigh each texel by how much of it is leaf.
    double light = 0, coverage = 0;
    for (int layer = 0; layer < layers; ++layer) {
        const auto* pixel = atlas.data() + size_t(layer) * (atlasBytes / atlasLayers);
        for (int i = 0; i < atlasWidth * atlasHeight; ++i, pixel += 4) {
            if (pixel[0]) {
                coverage += pixel[0];
                light += pixel[1] * std::lerp(.78, 1.08, double(pixel[2]) / pixel[0]); // grass.frag: inClump
            }
        }
    }
    return coverage > 0 ? light / coverage : 1;
}
} // namespace prkos::grass
