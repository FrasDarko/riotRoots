#include "riot/render/painterlyMesh.hpp"
#include <algorithm>
#include <fstream>
#include <nlohmann/json.hpp>
#include <stdexcept>
namespace riot::paint {
Catalog loadCatalog(const std::filesystem::path& file) {
    using Json = nlohmann::json;
    std::ifstream stream(file);
    Json root;
    stream >> root;
    if (root.at("version") != "slikarski-c-1") {
        throw std::runtime_error("Unsupported material registration");
    }
    auto rows = root.at("materials");
    // The twelve immutable industrial registrations retain their historical manifest and slot order.
    // Natural sources use the same loader, validation and device-scoped map cache.
    std::ifstream naturalFile(file.parent_path() / "geology.json");
    Json natural;
    naturalFile >> natural;
    if (natural.at("version") != "natural-1") {
        throw std::runtime_error("Unsupported geology registration");
    }
    for (const auto& row : natural.at("materials")) {
        rows.push_back(row);
    }
    constexpr std::array names{"cast-steel",         "brass-lip",      "deck-nose",   "shaft-band",
                               "foot-plate",         "fork-saddle",    "rivet-head",  "window-spring",
                               "glass-transmission", "hall-wall",      "hall-reveal", "hall-plinth",
                               "sandstone",          "weathered-rock", "earth",       "mineral-stone",
                               "scoured-face",       "stratified-face"};
    const std::map<std::string, Repeat> repeats{{"both", Repeat::Both},
                                                {"along", Repeat::Along},
                                                {"ends-fixed", Repeat::EndsFixed},
                                                {"none", Repeat::None}};
    if (rows.size() != names.size()) {
        throw std::runtime_error("Incomplete C material catalog");
    }
    auto point = [](const Json& pair) -> WorldPoint { return {pair.at(0), pair.at(1)}; };
    auto normalized = [](WorldPoint uv) { return uv.x >= 0 && uv.x <= 1 && uv.y >= 0 && uv.y <= 1; };
    Catalog catalog;
    for (size_t i = 0; i < names.size(); ++i) {
        const auto& row = rows.at(i);
        auto& d = catalog[i];
        d.id = row.at("id");
        d.sizeM = point(row.at("sizeM"));
        d.pivot = point(row.at("pivot"));
        d.capM = row.at("capM");
        d.reliefM = row.at("reliefM");
        d.pixels = row.at("masterPx").get<std::array<int, 2>>();
        d.maps = row.at("maps").get<decltype(d.maps)>();
        d.repeat = repeats.at(row.at("repeat").get<std::string>());
        d.opaqueGeology = i >= size_t(Material::Sandstone);
        if (d.opaqueGeology &&
            (d.repeat != Repeat::Both || d.sizeM != catalog[size_t(Material::Sandstone)].sizeM ||
             !d.maps.contains("height") || !d.maps.contains("normal") || !d.maps.contains("roughness"))) {
            throw std::runtime_error("Incompatible registered geological maps: " + d.id);
        }
        for (const auto& bolt : row.at("boltsUV")) {
            d.bolts.push_back(point(bolt));
        }
        if (!normalized(d.pivot) || !std::all_of(d.bolts.begin(), d.bolts.end(), normalized) || d.capM < 0 ||
            d.reliefM < 0 || d.id != names[i] || d.sizeM.x <= 2 * d.capM || d.sizeM.y <= 0 ||
            d.pixels[0] <= 0 || d.pixels[1] <= 0 || !d.maps.contains("albedo")) {
            throw std::runtime_error("Invalid material registration: " + d.id);
        }
    }
    return catalog;
}
const char* viewName(View view) {
    constexpr std::array names{"Lit",           "Silhouette", "Coverage",  "Albedo",     "Metric UV",
                               "World normals", "Height",     "Roughness", "Brass mask", "Grayscale"};
    return names.at(static_cast<size_t>(view));
}
} // namespace riot::paint
