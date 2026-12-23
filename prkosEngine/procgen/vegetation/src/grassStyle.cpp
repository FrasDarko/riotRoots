#include "grassAtlas.hpp"
#include "prkos/procgen/vegetation/grass.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <fstream>
#include <nlohmann/json.hpp>

namespace prkos::grass {
using Json = nlohmann::json;
std::span<const Parameter> parameters() {
    static const Parameter fields[] = {{"length", &Style::length, .125, 32, "m", 'K'},
                                       {"width", &Style::width, .125, 8, "m", 'K'},
                                       {"angle", &Style::angle, -180, 180, "deg", 'K'},
                                       {"irregularity", &Style::irregularity, 0, .4, "", 'K'},
                                       {"height", &Style::height, .04, .90, "m", 'M'},
                                       {"edgeHeight", &Style::edgeHeight, .1, .8, "", 'M'},
                                       {"edgeWidth", &Style::edgeWidth, .06, .6, "m", 'M'},
                                       {"crownPower", &Style::crownPower, .35, 3, "", 'M'},
                                       {"heightVariation", &Style::heightVariation, 0, .45, "", 'M'},
                                       {"variationScale", &Style::variationScale, .15, 3, "m", 'M'},
                                       {"fanSpread", &Style::fanSpread, 0, 1, "", 'A', 2},
                                       {"tipDrop", &Style::tipDrop, 0, 1, "", 'A', 2},
                                       {"undergrowth", &Style::undergrowth, 0, 1, "", 'A', 2},
                                       {"bladeWidth", &Style::bladeWidth, .004, .04, "m", 'A'},
                                       {"lean", &Style::lean, -.08, .08, "m", 'A'},
                                       {"leanJitter", &Style::leanJitter, 0, .06, "m", 'A'},
                                       {"repeatLength", &Style::repeatLength, .25, 1.5, "m", 'A'},
                                       {"alphaCutoff", &Style::alphaCutoff, .25, .7, "", 'A'},
                                       {"edgeThinning", &Style::edgeThinning, 0, 1, "", 'U'},
                                       {"tintVariation", &Style::tintVariation, 0, .25, "", 'U'},
                                       {"windAmplitude", &Style::windAmplitude, 0, .3, "", 'U'},
                                       {"frequency", &Style::frequency, 0, 1.5, "Hz", 'U'},
                                       {"wavelength", &Style::wavelength, .5, 12, "m", 'U'},
                                       {"baseStrength", &Style::baseStrength, 0, 1, "", 'G'},
                                       {"turfMix", &Style::turfMix, 0, 1, "", 'G', 4},
                                       {"lowGrowth", &Style::lowGrowth, 0, 1, "", 'G', 4},
                                       {"soilExposure", &Style::soilExposure, 0, 1, "", 'G', 4},
                                       {"humus", &Style::humus, 0, 1, "", 'G', 4},
                                       {"contactShadow", &Style::contactShadow, 0, 1, "", 'G', 4},
                                       {"groundFade", &Style::groundFade, .05, 1, "", 'G', 4},
                                       {"edgeBreakup", &Style::edgeBreakup, 0, 1, "", 'G', 4},
                                       {"tileSize", &Style::tileSize, .35, 4, "m", 'G', 4},
                                       {"detailContrast", &Style::detailContrast, 0, 1.5, "", 'G', 4}};
    return fields;
}
namespace {
void require(bool ok, const std::string& field) {
    if (!ok) {
        throw std::runtime_error("Invalid Grass Patch " + field);
    }
}
Json record(const Style& p, unsigned version = 4) {
    require(!p.id.empty(), "id");
    require(p.lobes >= 2 && p.lobes <= 9, "lobes");
    require(p.accentsPerM >= 0 && p.accentsPerM <= 3, "accentsPerM");
    require(p.bladesPerRepeat >= 8 && p.bladesPerRepeat <= 160, "bladesPerRepeat");
    require(version >= 2 || (p.height <= .45 && p.bladesPerRepeat <= 80), "version");
    Json j = {{"version", version},
              {"id", p.id},
              {"seed", p.seed},
              {"brushSeed", p.brushSeed},
              {"lobes", p.lobes},
              {"accentsPerM", p.accentsPerM},
              {"bladesPerRepeat", p.bladesPerRepeat},
              {"mossColor", p.mossColor},
              {"rootColor", p.rootColor},
              {"midColor", p.midColor},
              {"tipColor", p.tipColor},
              {"atlasKey", p.id + (version >= 3   ? ".rgba8"
                                   : version == 2 ? ".rg8"
                                                  : ".r8")}};
    if (version >= 4) {
        require(p.soilColor <= 0xffffff, "soilColor");
        j["soilColor"] = p.soilColor;
    }
    for (auto f : parameters()) {
        auto v = p.*f.field;
        require(v >= f.low && v <= f.high, f.key);
        if (unsigned(f.version) <= version) {
            j[f.key] = v;
        }
    }
    return j;
}
std::string checksum(const Json& j, const Atlas& atlas) {
    std::uint64_t h = 14695981039346656037ull;
    for (unsigned char c : j.dump()) {
        h = (h ^ c) * 1099511628211ull;
    }
    for (auto b : atlas) {
        h = (h ^ b) * 1099511628211ull;
    }
    return std::to_string(h);
}
// Keep the entire mip chain in the profile. A literal pixel uses eight hex
// digits, a span of transparent pixels uses a dash followed by its length.
// Avoid constructing one JSON number for every byte of a high-resolution atlas.
std::string encode(std::span<const std::uint8_t> pixels) {
    constexpr char digits[] = "0123456789abcdef";
    std::string text;
    auto byte = [&](unsigned value) {
        text.push_back(digits[(value >> 4) & 15]);
        text.push_back(digits[value & 15]);
    };
    for (size_t i = 0; i < pixels.size();) {
        if (!pixels[i]) {
            size_t end = i + 4;
            while (end < pixels.size() && !pixels[end] && end - i < 65535 * 4) {
                end += 4;
            }
            auto count = unsigned((end - i) / 4);
            text.push_back('-');
            byte(count >> 8);
            byte(count);
            i = end;
        } else {
            for (int j = 0; j < 4; ++j) {
                byte(pixels[i++]);
            }
        }
    }
    return text;
}
void decode(std::string_view text, std::span<std::uint8_t> pixels) {
    size_t i = 0;
    while (!text.empty()) {
        bool skip = text.front() == '-';
        if (skip) {
            text.remove_prefix(1);
        }
        unsigned size = skip ? 4 : 8;
        if (text.size() < size || i >= pixels.size()) {
            throw std::runtime_error("Invalid atlas span");
        }
        unsigned value = 0;
        auto end = text.data() + size;
        auto parsed = std::from_chars(text.data(), end, value, 16);
        if (parsed.ec != std::errc{} || parsed.ptr != end) {
            throw std::runtime_error("Invalid atlas pixel");
        }
        text.remove_prefix(size);
        if (skip) {
            if (!value) {
                throw std::runtime_error("Empty atlas span");
            }
            i += value * 4;
        } else {
            for (int shift : {24, 16, 8, 0}) {
                pixels[i++] = std::uint8_t(value >> shift);
            }
        }
    }
    require(i == pixels.size(), "atlas size");
}
// Coverage is continuous in the shader. Filter all material channels in
// premultiplied form, including the final 3 x 2 footprint of the 1 x 1 mip.
void reduce(const std::uint8_t* src, std::uint8_t* dst, int w, int h) {
    int dx = w == 3 ? 3 : 2;
    for (int y = 0; y < h; y += 2) {
        for (int x = 0; x < w; x += dx) {
            auto a = src + 4 * (y * w + x);
            auto b = a + w * 4;
            for (int k = 0; k < 4; ++k) {
                int sum = a[k] + a[k + 4] + b[k] + b[k + 4];
                if (dx == 3) {
                    sum += a[k + 8] + b[k + 8];
                }
                *dst++ = std::uint8_t((sum + dx) / (2 * dx));
            }
        }
    }
}
} // namespace
Atlas bake(const Style& p) {
    record(p);
    Atlas result(atlasBytes);
    for (int layer = 0; layer < atlasLayers; ++layer) {
        auto src = result.data() + layer * (atlasBytes / atlasLayers);
        paintFan(p, layer, {src, atlasWidth * atlasHeight * 4});
        int w = atlasWidth, h = atlasHeight;
        for (int level = 1; level < atlasLevels; ++level) {
            auto dst = src + w * h * 4;
            reduce(src, dst, w, h);
            w /= 2;
            h /= 2;
            src = dst;
        }
    }
    return result;
}
void save(const Style& style, const std::filesystem::path& file) {
    auto j = record(style);
    auto atlas = bake(style);
    j["hash"] = checksum(j, atlas);
    auto& layers = j["atlasRGBA8"];
    constexpr auto bytes = atlasBytes / atlasLayers;
    for (int i = 0; i < atlasLayers; ++i) {
        layers.push_back(encode({atlas.data() + i * bytes, bytes}));
    }
    auto tmp = file;
    tmp += ".tmp";
    std::ofstream out(tmp);
    out << j.dump() << '\n';
    out.close();
    require(bool(out), file.string());
    std::filesystem::rename(tmp, file);
}
Style load(const std::filesystem::path& file, Atlas* atlas) {
    try {
        std::ifstream in(file);
        Json j = Json::parse(in);
        Style p;
        auto number = [&](const char* key, unsigned limit = UINT32_MAX) {
            auto& v = j.at(key);
            require(v.is_number_unsigned() && v.get<std::uint64_t>() <= limit, key);
            return v.get<unsigned>();
        };
        const auto version = number("version", 4);
        require(version >= 1, "version");
        p.id = j.at("id");
        p.seed = number("seed");
        p.brushSeed = number("brushSeed");
        p.lobes = number("lobes", 9);
        p.bladesPerRepeat = number("bladesPerRepeat", 160);
        p.accentsPerM = number("accentsPerM", 3);
        p.mossColor = number("mossColor", 0xffffff);
        p.rootColor = number("rootColor", 0xffffff);
        p.midColor = number("midColor", 0xffffff);
        p.tipColor = number("tipColor", 0xffffff);
        if (version >= 4) {
            p.soilColor = number("soilColor", 0xffffff);
        }
        for (auto f : parameters()) {
            if (unsigned(f.version) > version) {
                continue;
            }
            require(j.at(f.key).is_number(), f.key);
            p.*f.field = j.at(f.key);
        }
        auto source = record(p, version);
        require(j.at("atlasKey") == source["atlasKey"], "atlasKey");
        size_t bytes = atlasBytes;
        Atlas pixels;
        if (version >= 3) {
            const auto& layers = j.at("atlasRGBA8");
            require(layers.is_array() && layers.size() == atlasLayers, "atlas layers");
            pixels.resize(bytes);
            constexpr auto stride = atlasBytes / atlasLayers;
            for (int layer = 0; layer < atlasLayers; ++layer) {
                decode(layers.at(layer).get_ref<const std::string&>(),
                       {pixels.data() + layer * stride, stride});
            }
        } else {
            bytes = 0;
            for (int i = 0; i <= 9; ++i) {
                bytes += std::max(1, 512 >> i) * std::max(1, 128 >> i);
            }
            bytes *= version == 2 ? 2 : 1;
            pixels.reserve(bytes);
            const char* key = version == 2 ? "atlasRG8" : "atlasR8";
            for (auto& v : j.at(key)) {
                require(v.is_number_unsigned() && v.get<std::uint64_t>() <= (bytes + 1) * 256, key);
                unsigned run = v;
                require((run >> 8) > 0 && pixels.size() + (run >> 8) <= bytes, key);
                pixels.insert(pixels.end(), run >> 8, run & 255);
            }
        }
        require(pixels.size() == bytes && j.at("hash") == checksum(source, pixels), "hash");
        if (atlas) {
            // Verify legacy bytes first, then upgrade to the shared crown atlas.
            *atlas = version < 3 ? bake(p) : std::move(pixels);
        }
        return p;
    } catch (const std::exception& e) {
        throw std::runtime_error(file.string() + " - " + e.what());
    }
}
} // namespace prkos::grass
