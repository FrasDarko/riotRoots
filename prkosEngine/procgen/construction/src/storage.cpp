#include "prkos/procgen/construction/library.hpp"
#include <algorithm>
#include <fstream>
#include <nlohmann/json.hpp>
#include <stdexcept>

namespace prkos::construction {
namespace {
using Json = nlohmann::json;
constexpr std::array profiles{"flat", "vFold", "concave", "convex"};
constexpr std::array venation{"none", "pinnate", "parallel"};
constexpr std::array channels{"colour", "height", "roughness", "thickness", "occlusion"};
constexpr std::array masks{"all", "edge", "base", "tip", "center", "veins", "noise", "folds", "fibres"};
constexpr std::array blends{"replace", "multiply", "screen", "overlay"};
template <class T, class Names> T choice(const Json& value, const Names& names) {
    const auto name = value.get<std::string>();
    const auto it = std::ranges::find(names, name);
    if (it == names.end()) {
        throw std::invalid_argument("Unknown material setting " + name);
    }
    return static_cast<T>(it - names.begin());
}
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
    if (obj.contains("layers")) {
        const auto& layers = obj.at("layers");
        r.layers.spot = layers.at("spot");
        r.layers.reach = layers.at("reach");
        r.layers.veins = layers.at("veins");
        r.layers.colour = layers.at("colour").get<Colour>();
        r.layers.opacity = layers.value("opacity", 1.f);
    }
    if (obj.contains("ruffle")) {
        const auto& d = obj.at("ruffle");
        r.ruffle = {d.at("folds"), d.at("edge"), d.at("asymmetry"), d.at("phase")};
    }
    if (obj.contains("lobes")) {
        const auto& d = obj.at("lobes");
        const auto& n = d.at("count");
        if (!n.is_number_integer() || n < 1 || n > 8) {
            throw std::invalid_argument("Invalid number of leaf incisions");
        }
        r.lobes = {n.get<int>(), d.at("depth"), d.at("offset")};
    }
    if (obj.contains("anatomy")) {
        const auto& a = obj.at("anatomy");
        if (!a.at("branches").is_number_integer() || a.at("branches") < 1 || a.at("branches") > 24) {
            throw std::invalid_argument("Invalid branch count");
        }
        r.anatomy = {choice<Venation>(a.at("type"), venation), a.at("branches"), a.at("sweep"),
                     a.at("curvature"), a.at("fold")};
    }
    if (obj.contains("stack")) {
        const auto& list = obj.at("stack");
        if (!list.is_array() || list.size() > 32) {
            throw std::invalid_argument("Invalid layer list");
        }
        for (const auto& l : list) {
            if (l.at("value").size() != 3) {
                throw std::invalid_argument("Invalid layer value");
            }
            r.stack.push_back({choice<Channel>(l.at("channel"), channels), choice<Mask>(l.at("mask"), masks),
                               choice<Blend>(l.at("blend"), blends), l.at("strength"), l.at("reach"),
                               l.at("value").get<Colour>()});
        }
    }
    validateParameters(r);
    if (obj.contains("spline")) {
        auto& spline = obj.at("spline");
        auto vec = [](const Json& j) { return Vec3{j.at(0), j.at(1), j.at(2)}; };
        for (auto& p : spline.at("axis")) {
            AxisPoint a{vec(p.at("point"))};
            if (p.contains("tangent")) {
                a.tangent = vec(p.at("tangent"));
            }
            r.spline.axis.push_back(a);
        }
        for (auto& k : spline.at("sections")) {
            r.spline.sections.push_back({k.at("at"), choice<Profile>(k.at("profile"), profiles),
                                         k.value("left", 1.), k.value("right", 1.), k.value("curve", 0.),
                                         k.value("fold", 0.), k.value("twist", 0.), k.value("lift", 0.),
                                         k.value("curl", 0.), k.value("thickness", 0.)});
        }
        validateSpline(r.spline);
    }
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
    if (r.layers != PigmentLayers{}) {
        data["layers"] = {{"spot", r.layers.spot},
                          {"reach", r.layers.reach},
                          {"veins", r.layers.veins},
                          {"opacity", r.layers.opacity},
                          {"colour", r.layers.colour}};
    }
    const auto& d = r.ruffle;
    if (d != Ruffle{} || std::ranges::find(r.order, Modifier::Ruffle) != r.order.end()) {
        data["ruffle"] = {
            {"folds", d.folds}, {"edge", d.edge}, {"asymmetry", d.asymmetry}, {"phase", d.phase}};
    }
    if (r.lobes != Lobes{} || std::ranges::find(r.order, Modifier::Lobes) != r.order.end()) {
        data["lobes"] = {{"count", r.lobes.count}, {"depth", r.lobes.depth}, {"offset", r.lobes.offset}};
    }
    const auto& a = r.anatomy;
    if (a != Anatomy{}) {
        data["anatomy"] = {{"type", venation[int(a.type)]},
                           {"branches", a.branches},
                           {"sweep", a.sweep},
                           {"curvature", a.curvature},
                           {"fold", a.fold}};
    }
    for (const auto& l : r.stack) {
        data["stack"].push_back({{"channel", channels[int(l.channel)]},
                                 {"mask", masks[int(l.mask)]},
                                 {"blend", blends[int(l.blend)]},
                                 {"strength", l.strength},
                                 {"reach", l.reach},
                                 {"value", l.value}});
    }
    if (!r.spline.axis.empty() || !r.spline.sections.empty()) {
        validateSpline(r.spline);
        auto vec = [](Vec3 v) { return Json::array({v.x, v.y, v.z}); };
        Json axis = Json::array(), sections = Json::array();
        for (auto& node : r.spline.axis) {
            Json p{{"point", vec(node.point)}};
            if (node.tangent) {
                p["tangent"] = vec(*node.tangent);
            }
            axis.push_back(p);
        }
        for (auto& k : r.spline.sections) {
            sections.push_back({{"at", k.at},
                                {"profile", profiles.at(size_t(k.profile))},
                                {"left", k.left},
                                {"right", k.right},
                                {"curve", k.curve},
                                {"fold", k.fold},
                                {"twist", k.twist},
                                {"lift", k.lift},
                                {"curl", k.curl},
                                {"thickness", k.thickness}});
        }
        data["spline"] = {{"axis", axis}, {"sections", sections}};
    }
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
