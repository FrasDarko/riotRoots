#include "prkos/procgen/construction/library.hpp"
#include <algorithm>
#include <fstream>
#include <nlohmann/json.hpp>
#include <stdexcept>

namespace prkos::construction {
namespace {
using Json = nlohmann::json;
Json read(const std::filesystem::path& path) {
    std::ifstream input(path);
    if (!input) {
        throw std::runtime_error("Cannot open " + path.string());
    }
    return Json::parse(input);
}
} // namespace
std::vector<Material> loadMaterials(const std::filesystem::path& path) {
    auto list = read(path);
    if (!list.is_array() || list.empty()) {
        throw std::invalid_argument("Expected a material list");
    }
    std::vector<Material> result;
    for (const auto& item : list) {
        Material m{item.at("id"), item.at("base").get<Colour>(), item.at("tip").get<Colour>(),
                   item.at("roughness"), item.at("metallic")};
        auto unit = [](float x) { return x >= 0 && x <= 1; };
        if (m.id.empty() || std::ranges::find(result, m.id, &Material::id) != result.end() ||
            !std::ranges::all_of(m.base, unit) || !std::ranges::all_of(m.tip, unit) || !unit(m.roughness) ||
            !unit(m.metallic)) {
            throw std::invalid_argument("Invalid material " + m.id);
        }
        result.push_back(m);
    }
    return result;
}
Recipe loadRecipe(const std::filesystem::path& path, const Library& library,
                  std::span<const Material> materials) {
    auto result = decodeRecipe(read(path).dump());
    library.validate(result, materials);
    return result;
}
Recipe decodeRecipe(const std::string& data) {
    auto obj = Json::parse(data);
    if (obj.at("format") != "prkos.construction" || obj.at("version") != 1 || obj.at("widths").size() != 3) {
        throw std::invalid_argument("Unsupported construction");
    }
    Recipe r{obj.at("geometry"), obj.at("material"), obj.at("length"),
             obj.at("radius"),   obj.at("depth"),    obj.at("bend"),
             obj.at("twist"),    obj.at("crease"),   obj.at("widths").get<std::array<double, 3>>(),
             obj.at("gradient"), obj.at("grain")};
    if (obj.contains("order")) {
        r.order = obj.at("order").get<std::vector<Modifier>>();
    }
    validateParameters(r);
    return r;
}
std::string encodeRecipe(const Recipe& r) {
    validateParameters(r);
    Json data = {{"format", "prkos.construction"},
                 {"version", 1},
                 {"geometry", r.geometry},
                 {"material", r.material},
                 {"length", r.length},
                 {"radius", r.radius},
                 {"depth", r.depth},
                 {"bend", r.bend},
                 {"twist", r.twist},
                 {"crease", r.crease},
                 {"widths", r.widths},
                 {"gradient", r.gradient},
                 {"order", r.order},
                 {"grain", r.grain}};
    return data.dump(2);
}
void saveRecipe(const Recipe& r, const std::filesystem::path& path, const Library& library,
                std::span<const Material> materials) {
    library.validate(r, materials);
    const auto encoded = encodeRecipe(r);
    auto tmp = path;
    tmp += ".tmp";
    if (std::filesystem::exists(tmp) || std::filesystem::is_symlink(tmp)) {
        throw std::runtime_error("Temporary file is in use");
    }
    std::ofstream out(tmp);
    if (!out) {
        throw std::runtime_error("Cannot create " + tmp.string());
    }
    out << encoded << '\n';
    out.close();
    std::error_code ec;
    if (out) {
        std::filesystem::rename(tmp, path, ec);
        if (!ec) {
            return;
        }
    }
    std::filesystem::remove(tmp, ec);
    throw std::runtime_error("Cannot save " + path.string());
}
} // namespace prkos::construction
