#include "prkos/render/layerPack.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <fstream>
#include <stdexcept>

namespace prkos::paint {
namespace {
using Json = nlohmann::json;
Json read(const std::filesystem::path& file) {
    std::ifstream stream(file);
    if (!stream) {
        throw std::runtime_error("Cannot read " + file.string());
    }
    Json data;
    stream >> data;
    return data;
}
Registration registration(const Json& asset, const std::filesystem::path& pack,
                          const std::filesystem::path& materials) {
    Registration r;
    r.id = asset.at("id").get<std::string>();
    const auto size = asset.at("sizeM").get<std::array<double, 2>>();
    r.sizeM = {size[0], size[1]};
    r.pixels = asset.at("pixels").get<std::array<int, 2>>();
    r.reliefM = asset.value("reliefDepthM", 0.);
    const auto repeat = asset.value("repeat", std::string("both"));
    r.repeat = repeat == "along" ? Repeat::Along : repeat == "none" ? Repeat::None : Repeat::Both;
    for (const auto& [channel, file] : asset.at("maps").items()) {
        const auto path = (pack / file.get<std::string>()).generic_string();
        if (!std::filesystem::is_regular_file(materials / path)) {
            throw std::runtime_error("Missing layered map: " + path);
        }
        r.maps[channel] = path;
    }
    if (r.pixels[0] < 1 || r.pixels[1] < 1 || r.sizeM.x <= 0 || r.sizeM.y <= 0) {
        throw std::runtime_error("Invalid layered asset size: " + r.id);
    }
    return r;
}
} // namespace

LayerPack loadLayerPack(const std::filesystem::path& materials) {
    LayerPack result;
    const auto catalog = read(materials / "catalog.json");
    if (!catalog.contains("layers")) {
        return result;
    }
    const std::filesystem::path manifest = catalog.at("layers").get<std::string>();
    const auto pack = manifest.parent_path();
    const auto data = read(materials / manifest);
    if (data.at("version") != 3) {
        throw std::runtime_error("Unsupported layered material pack");
    }
    std::map<std::string, int> layerIndex;
    std::vector<const Json*> bases;
    constexpr std::array<std::string_view, 5> fields{"breakup-chips-a", "breakup-scratches-a",
                                                     "breakup-rust-a", "breakup-grime-a", "breakup-blotch-a"};
    for (const auto& asset : data.at("assets")) {
        const auto kind = asset.at("kind").get<std::string>();
        if (kind == "substrate" || kind == "corrosion") {
            layerIndex[asset.at("id")] = int(result.layers.size());
            result.layers.push_back(registration(asset, pack, materials));
        } else if (kind == "breakup") {
            const auto it = std::ranges::find(fields, asset.at("id").get<std::string>());
            if (it != fields.end()) {
                result.breakup[size_t(it - fields.begin())] = registration(asset, pack, materials);
            }
        } else if (kind == "coats") {
            result.coats.push_back(registration(asset, pack, materials));
        } else if (kind == "brushwork") {
            result.brushwork = registration(asset, pack, materials);
        } else if (kind == "base") {
            bases.push_back(&asset);
        }
    }
    const auto has = [](const Registration& r, const auto& names) {
        return std::ranges::all_of(names,
                                   [&](std::string_view name) { return r.maps.contains(std::string(name)); });
    };
    for (const auto& field : result.coats) {
        if (!has(field, coatMaps) || field.pixels != result.coats.front().pixels) {
            throw std::runtime_error("Old-coat fields need coat1, coat2, coat3 and tone, all of one size: " +
                                     field.id);
        }
    }
    if (!result.brushwork.id.empty() && !has(result.brushwork, brushworkMaps)) {
        throw std::runtime_error("Brushwork needs horizontal, vertical, dabs and mottle maps");
    }
    for (const auto& field : result.breakup) {
        if (field.id.empty() || !field.maps.contains("growth") ||
            field.pixels != result.breakup.front().pixels) {
            throw std::runtime_error("The layered pack needs five breakup fields of one size");
        }
    }
    for (const auto& layer : result.layers) {
        if (layer.pixels != result.layers.front().pixels || !layer.maps.contains("albedo")) {
            throw std::runtime_error("Layered substrates and corrosion must share one size: " + layer.id);
        }
    }
    const auto index = [&](const std::string& id) {
        const auto it = layerIndex.find(id);
        if (it == layerIndex.end()) {
            throw std::runtime_error("Unknown layer: " + id);
        }
        return it->second;
    };
    for (const auto* asset : bases) {
        LayeredBase base;
        base.registration = registration(*asset, pack, materials);
        base.paintable = asset->value("paintable", false);
        if (asset->contains("brushwork")) {
            const auto name = asset->at("brushwork").get<std::string>();
            const auto it = std::ranges::find(brushworkMaps.begin(), brushworkMaps.end() - 1, name);
            if (!base.paintable || result.brushwork.id.empty() || it == brushworkMaps.end() - 1) {
                throw std::runtime_error("A painted base's brushwork is horizontal, vertical or dabs: " +
                                         base.registration.id);
            }
            base.brushwork = int(it - brushworkMaps.begin());
        }
        const auto substrates = asset->value("substrates", std::vector<std::string>{});
        bool steel = base.registration.maps.contains("metal") && !base.paintable;
        for (size_t i = 0; i < std::min<size_t>(2, substrates.size()); ++i) {
            base.substrates[i] = index(substrates[i]);
            steel |= substrates[i] == "steel-bare-a";
        }
        // Steel rusts: where it is bare, and under paint once the rust spreads.
        if (steel && layerIndex.contains("rust-surface-a") && layerIndex.contains("rust-scale-a")) {
            base.corrosion = {index("rust-surface-a"), index("rust-scale-a")};
        }
        result.bases.emplace(base.registration.id, std::move(base));
    }
    return result;
}
} // namespace prkos::paint
