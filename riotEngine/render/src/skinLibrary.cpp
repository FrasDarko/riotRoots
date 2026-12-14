#include "riot/render/skinLibrary.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <nlohmann/json.hpp>
#include <numbers>

namespace riot::paint {
namespace {
using Json = nlohmann::json;
constexpr std::array roleNames{"structural", "wall", "rear",   "floor", "ceiling", "edge", "trim",  "frame",
                               "glass",      "seam", "detail", "door",  "deck",    "roof", "recess"};
float bounded(float value, float low, float high) {
    if (!std::isfinite(value) || value < low || value > high) {
        throw std::runtime_error("Skin parameter outside its documented range");
    }
    return value;
}
SkinFinish readFinish(const Json& data, const Catalog& catalog, const std::filesystem::path& folder,
                      std::map<std::string, Registration>& textures) {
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
    if (!data.contains("material") && !data.contains("maps")) {
        return f;
    }
    auto base = std::ranges::find(catalog, data.at("material").get<std::string>(), &Registration::id);
    if (base == catalog.end()) {
        throw std::runtime_error("Unknown industrial material");
    }
    f.material = static_cast<Material>(base - catalog.begin());
    if (!data.contains("maps")) {
        return f;
    }
    auto registration = *base;
    registration.pixels = data.value("masterPx", base->pixels);
    for (auto side : registration.pixels) {
        if (side < 1 || side > 4096) {
            throw std::runtime_error("Invalid map dimensions");
        }
    }
    for (const auto& [channel, value] : data.at("maps").items()) {
        constexpr std::array<std::string_view, 6> channels{"albedo",    "normal",     "height",
                                                           "roughness", "brass-mask", "transmission"};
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
    if (registration.maps == base->maps && registration.pixels == base->pixels) {
        return f;
    }
    // Include every channel revision in the upload identity. Skins differing only in tint or
    // scale share their sampled textures; changing one PNG replaces only the affected map set.
    Json key = {registration.maps, registration.pixels, int(registration.repeat)};
    for (const auto& [channel, file] : registration.maps) {
        key.push_back(std::filesystem::last_write_time(folder / file).time_since_epoch().count());
    }
    f.textureKey = key.dump();
    textures.emplace(f.textureKey, std::move(registration));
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
    std::sort(files.begin(), files.end());
    for (const auto& file : files) {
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
            std::map<std::string, Registration> textures;
            for (const auto& [key, row] : data.at("roles").items()) {
                auto it = std::ranges::find(roleNames, key);
                if (it == roleNames.end()) {
                    throw std::runtime_error("Unknown architectural role: " + key);
                }
                skin.roles[size_t(it - roleNames.begin())] = readFinish(row, catalog, materials, textures);
            }
            out.textures.merge(textures);
            out.skins.emplace(id, std::move(skin));
        } catch (const std::exception& e) {
            out.diagnostics.push_back(file.filename().string() + ": " + e.what());
        }
    }
    out.skins.try_emplace("foundry-steel", ArchitecturalSkin{"Foundry steel"});
    return out;
}
const SkinFinish& SkinLibrary::finish(const std::string& name, SkinRole role) const {
    const auto it = skins.find(name);
    return (it == skins.end() ? skins.at("foundry-steel") : it->second).roles.at(static_cast<size_t>(role));
}
} // namespace riot::paint
