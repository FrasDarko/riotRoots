#include "prkos/render/skinLibrary.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <nlohmann/json.hpp>
#include <numbers>

namespace prkos::paint {
namespace {
using Json = nlohmann::json;
constexpr std::array roleNames{"structural", "wall",   "rear", "floor",       "ceiling",    "edge", "trim",
                               "frame",      "glass",  "seam", "detail",      "deck",       "roof", "recess",
                               "wainscot",   "splice", "cap",  "splice-long", "splice-tall"};
static_assert(roleNames.size() == size_t(SkinRole::Count));
float bounded(float value, float low, float high) {
    if (!std::isfinite(value) || value < low || value > high) {
        throw std::runtime_error("Skin parameter outside its documented range");
    }
    return value;
}
// "#RRGGBB" in sRGB, as linear RGB.
std::array<float, 3> colour(const Json& value) {
    const auto text = value.get<std::string>();
    if (text.size() != 7 || text[0] != '#') {
        throw std::runtime_error("A colour is written #RRGGBB");
    }
    std::array<float, 3> linear{};
    for (size_t c = 0; c < 3; ++c) {
        const float s = float(std::stoi(text.substr(1 + 2 * c, 2), nullptr, 16)) / 255.f;
        linear[c] = s <= .04045f ? s / 12.92f : std::pow((s + .055f) / 1.055f, 2.4f);
    }
    return linear;
}
SkinFinish readFinish(const Json& data, const Catalog& catalog, const LayerPack& pack,
                      const std::filesystem::path& folder, std::vector<SkinTexture>& textures) {
    SkinFinish f;
    f.tint = data.value("tint", f.tint);
    for (float c : f.tint) {
        bounded(c, 0, 3);
    }
    const auto scale = data.value("scale", std::array<float, 2>{1, 1});
    f.scaleX = bounded(scale[0], .1, 12);
    f.scaleY = bounded(scale[1], .1, 12);
    const float angle =
        bounded(data.value("rotationDeg", 0.f), -360, 360) * std::numbers::pi_v<float> / 180.f;
    f.cosine = std::cos(angle);
    f.sine = std::sin(angle);
    f.relief = bounded(data.value("relief", 1.f), 0, 3);
    f.wear = bounded(data.value("wear", 0.f), 0, 1);
    f.opacity = bounded(data.value("opacity", 1.f), 0, 1);
    f.transmission = bounded(data.value("transmission", 1.f), 0, 2);
    f.returnShade = bounded(data.value("returnShade", .16f), .02, .5);
    f.daylightReach = bounded(data.value("daylightReach", .64f), .10, 1.);
    f.roughness = bounded(data.value("roughness", 1.f), .2, 2);
    if ((data.contains("sizeM") || data.contains("reliefM")) && !data.contains("maps")) {
        throw std::runtime_error("sizeM and reliefM describe the role's own maps");
    }
    f.weathering = {bounded(data.value("stains", 0.f), 0, 1), bounded(data.value("damage", 0.f), 0, 1),
                    bounded(data.value("corrosion", 0.f), 0, 1), bounded(data.value("peel", 0.f), 0, 1)};
    if (data.contains("stainColour")) {
        f.stainColour = colour(data.at("stainColour"));
    }
    const LayeredBase* layered = nullptr;
    if (data.contains("base")) {
        if (data.contains("maps") || (data.contains("paint") && data.contains("tint"))) {
            throw std::runtime_error("A layered base brings its own maps, and a paint replaces its tint");
        }
        const auto it = pack.bases.find(data.at("base").get<std::string>());
        if (it == pack.bases.end()) {
            throw std::runtime_error("Unknown layered base: " + data.at("base").get<std::string>());
        }
        layered = &it->second;
        f.layered = true;
        f.layers = {layered->substrates[0], layered->substrates[1], layered->corrosion[0],
                    layered->corrosion[1]};
        if (data.contains("paint")) {
            if (!layered->paintable) {
                throw std::runtime_error("Only a paintable base takes a paint");
            }
            // The base is neutral paint of sRGB 178: scale it to the paint's colour, and the older coats
            // to theirs. Fewer than three coats repeat, as when a colour was painted over twice.
            const float neutral = std::pow((178.f / 255.f + .055f) / 1.055f, 2.4f);
            const auto onBase = [&](const Json& hex) {
                const auto linear = colour(hex);
                std::array<float, 3> tint{};
                for (size_t c = 0; c < 3; ++c) {
                    tint[c] = bounded(linear[c] / neutral, 0, 3);
                }
                return tint;
            };
            f.tint = onBase(data.at("paint"));
            f.brushwork = layered->brushwork;
            const auto coats = data.value("coats", Json::array());
            if (coats.size() > 3 || (coats.empty() && f.weathering[3] > 0)) {
                throw std::runtime_error("A paint peels to one to three older coats");
            }
            for (size_t k = 0; k < 3 && !coats.empty(); ++k) {
                f.coats[k] = onBase(coats[k % coats.size()]);
            }
        }
    } else if (data.contains("paint")) {
        throw std::runtime_error("A paint colours a layered base");
    }
    if ((data.contains("coats") || f.weathering[3] > 0) && !data.contains("paint")) {
        throw std::runtime_error("Older coats lie under a paint");
    }
    if (!data.contains("material") && !data.contains("maps") && !layered) {
        return f;
    }
    auto base = std::ranges::find(catalog, data.at("material").get<std::string>(), &Registration::id);
    if (base == catalog.end()) {
        throw std::runtime_error("Unknown industrial material");
    }
    f.material = static_cast<Material>(base - catalog.begin());
    f.fitting = base->repeat == Repeat::None;
    if (!data.contains("maps") && !layered) {
        return f;
    }
    if (layered && f.fitting) {
        throw std::runtime_error("A fitting keeps its own sprite");
    }
    auto registration = layered ? layered->registration : *base;
    if (layered) {
        registration.id = base->id;
    }
    if (layered && (data.contains("masterPx") || data.contains("sizeM") || data.contains("reliefM"))) {
        throw std::runtime_error("A layered base keeps its registered size and relief");
    }
    registration.pixels = data.value("masterPx", registration.pixels);
    for (auto side : registration.pixels) {
        if (side < 1 || side > 4096) {
            throw std::runtime_error("Invalid map dimensions");
        }
    }
    // The physical size the maps were painted at. A fitting is drawn on its slot's registered
    // rectangle, so its image keeps that size.
    if (data.contains("sizeM")) {
        if (f.fitting) {
            throw std::runtime_error("A fitting keeps its registered size");
        }
        const auto size = data.at("sizeM").get<std::array<float, 2>>();
        registration.sizeM = {bounded(size[0], .01f, 64), bounded(size[1], .01f, 64)};
    }
    registration.reliefM = bounded(data.value("reliefM", float(registration.reliefM)), 0, .1f);
    const auto maps = data.value("maps", Json::object());
    for (const auto& [channel, value] : maps.items()) {
        constexpr std::array<std::string_view, 8> channels{
            "albedo", "normal", "height", "roughness", "brass-mask", "metal", "transmission", "id"};
        if (std::ranges::find(channels, channel) == channels.end()) {
            throw std::runtime_error("Unknown map channel: " + channel);
        }
        if (value.is_null() && channel != "albedo") {
            registration.maps.erase(channel);
            continue;
        }
        std::filesystem::path relative = value.get<std::string>();
        if (relative.empty() || relative.is_absolute() ||
            std::find(relative.begin(), relative.end(), std::filesystem::path("..")) != relative.end() ||
            relative.extension() != ".png" || !std::filesystem::is_regular_file(folder / relative)) {
            throw std::runtime_error("Missing or invalid registered PNG: " + relative.string());
        }
        registration.maps[channel] = relative.generic_string();
    }
    if (registration.maps == base->maps && registration.pixels == base->pixels &&
        registration.sizeM.x == base->sizeM.x && registration.sizeM.y == base->sizeM.y &&
        registration.reliefM == base->reliefM) {
        return f;
    }
    // Include every channel revision in the identity. Skins differing only in tint or scale share
    // their sampled textures; changing one PNG replaces only the affected map set.
    Json key = {registration.maps,    registration.pixels,  int(registration.repeat),
                registration.sizeM.x, registration.sizeM.y, registration.reliefM};
    for (const auto& [channel, file] : registration.maps) {
        key.push_back(std::filesystem::last_write_time(folder / file).time_since_epoch().count());
    }
    auto text = key.dump();
    auto same = std::ranges::find(textures, text, &SkinTexture::key);
    if (same == textures.end()) {
        same = textures.insert(textures.end(), {std::move(text), std::move(registration)});
    }
    f.texture = int(same - textures.begin());
    return f;
}
} // namespace
SkinLibrary loadSkins(const std::filesystem::path& materials, const Catalog& catalog) {
    SkinLibrary out;
    std::vector<std::filesystem::path> files;
    std::error_code error;
    for (const auto& file : std::filesystem::directory_iterator(materials / "skins", error)) {
        if (file.path().extension() == ".json") {
            files.push_back(file.path());
        }
    }
    if (error) {
        out.diagnostics.push_back("Cannot read skin directory: " + error.message());
    }
    try {
        out.layers = loadLayerPack(materials);
    } catch (const std::exception& e) {
        out.diagnostics.push_back(std::string("Layered material pack: ") + e.what());
    }
    std::sort(files.begin(), files.end());
    for (const auto& file : files) {
        // A rejected file leaves no image sets behind.
        const auto registered = out.textures.size();
        try {
            if (out.skins.size() >= 32 || std::filesystem::file_size(file) > 65536) {
                throw std::runtime_error("Skin library limit exceeded");
            }
            std::ifstream stream(file);
            Json data;
            stream >> data;
            if (data.at("version") != 1) {
                throw std::runtime_error("Unsupported skin version");
            }
            const auto id = data.at("id").get<std::string>();
            if (id.empty() || id.size() > 96 || out.skins.contains(id)) {
                throw std::runtime_error("Invalid or duplicate skin ID");
            }
            ArchitecturalSkin skin{data.at("label").get<std::string>()};
            skin.roles.fill({SkinFinish{}});
            const auto& roles = data.at("roles");
            for (const auto& [key, row] : roles.items()) {
                auto it = std::ranges::find(roleNames, key);
                if (it == roleNames.end()) {
                    throw std::runtime_error("Unknown architectural role: " + key);
                }
                auto& finishes = skin.roles[size_t(it - roleNames.begin())];
                if (!row.is_array()) {
                    finishes = {readFinish(row, catalog, out.layers, materials, out.textures)};
                    continue;
                }
                if (row.empty() || row.size() > 8) {
                    throw std::runtime_error("A role lists one to eight finishes");
                }
                finishes.clear();
                for (const auto& entry : row) {
                    finishes.push_back(readFinish(entry, catalog, out.layers, materials, out.textures));
                }
                skin.schemes = std::max(skin.schemes, finishes.size());
            }
            if (!roles.contains("wainscot")) {
                skin.roles[size_t(SkinRole::Wainscot)] = skin.roles[size_t(SkinRole::Rear)];
            }
            out.skins.emplace(id, std::move(skin));
        } catch (const std::exception& e) {
            out.textures.resize(registered);
            out.diagnostics.push_back(file.filename().string() + ": " + e.what());
        }
    }
    ArchitecturalSkin steel{"Foundry steel"};
    steel.roles.fill({SkinFinish{}});
    out.skins.try_emplace("foundry-steel", std::move(steel));
    return out;
}
const SkinFinish& SkinLibrary::finish(const std::string& name, SkinRole role, std::uint32_t variation) const {
    const auto it = skins.find(name);
    const auto& skin = it == skins.end() ? skins.at("foundry-steel") : it->second;
    const auto& finishes = skin.roles.at(static_cast<size_t>(role));
    return finishes[variation % skin.schemes % finishes.size()];
}
namespace {
std::uint32_t mix(std::uint32_t variation, std::uint32_t role, std::uint32_t element) {
    std::uint32_t h = variation * 0x9E3779B1u ^ (role + 1) * 0x85EBCA77u ^ element * 0xC2B2AE3Du;
    h ^= h >> 15;
    h *= 0x2C1B3C6Du;
    h ^= h >> 13;
    h *= 0x297A2D39u;
    return h ^ h >> 16;
}
} // namespace
std::array<float, 2> patternShift(SkinRole role, std::uint32_t variation) {
    if (role == SkinRole::Detail || role == SkinRole::Glass) {
        return {};
    }
    const auto h = mix(variation, std::uint32_t(role), 0);
    const float u = float(h & 0xFFFFu) / 65536.f, v = float(h >> 16) / 65536.f;
    const bool profile =
        role == SkinRole::Edge || role == SkinRole::Trim || role == SkinRole::Frame || role == SkinRole::Seam;
    return {u, profile ? 0.f : v};
}
std::uint32_t coatField(SkinRole role, std::uint32_t variation, size_t fields) {
    return fields ? mix(variation, std::uint32_t(role), 0x636F6174u) % std::uint32_t(fields) : 0;
}
std::array<float, 3> panelTone(SkinRole role, std::uint32_t variation, std::uint32_t element) {
    if (role == SkinRole::Detail || role == SkinRole::Glass) {
        return {1, 1, 1};
    }
    const auto h = mix(variation, std::uint32_t(role), element + 1);
    auto unit = [&](int shift) { return float((h >> shift) & 0xFFu) / 255.f - .5f; };
    // About five percent in value and two in hue, enough to part two sheets without a new colour.
    const float value = 1 + .1f * unit(0);
    return {value * (1 + .05f * unit(8)), value * (1 + .05f * unit(16)), value * (1 + .05f * unit(24))};
}
} // namespace prkos::paint
