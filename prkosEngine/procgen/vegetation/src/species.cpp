#include "prkos/core/id.hpp"
#include "prkos/core/localSeed.hpp"
#include "prkos/procgen/vegetation/assembly.hpp"
#include "prkos/procgen/vegetation/field.hpp"
#include <algorithm>
#include <fstream>
#include <nlohmann/json.hpp>
#include <set>
#include <stdexcept>

namespace prkos::vegetation {
namespace {
using Json = nlohmann::json;
void require(bool ok, const std::string& field) {
    if (!ok) {
        throw std::runtime_error("Invalid plant field " + field);
    }
}
int integer(const Json& value, const char* field, int maximum = 2147483647) {
    require(value.is_number_integer() && value >= 0 && value <= maximum, field);
    return value.get<int>();
}
void write(const std::filesystem::path& path, const Json& data) {
    // Refuse to truncate an unrelated file next to the destination.
    auto temp = path;
    temp += ".tmp";
    if (std::filesystem::exists(temp) || std::filesystem::is_symlink(temp)) {
        throw std::runtime_error("Temporary file in use " + temp.string());
    }
    const auto text = data.dump(2);
    std::ofstream out(temp);
    out << text << '\n';
    out.close();
    std::error_code error;
    if (out) {
        std::filesystem::rename(temp, path, error);
        if (!error) {
            return;
        }
    }
    std::error_code ignored;
    std::filesystem::remove(temp, ignored);
    throw std::runtime_error("Cannot write " + path.string() + (error ? " - " + error.message() : ""));
}
} // namespace
const char* name(Shape shape) {
    constexpr const char* names[] = {"upright", "left", "right", "low"};
    return names[int(shape)];
}
std::uint32_t genotype(const Species& s) {
    return localSeed(s.seed, {idFromText(s.id), s.traitsVersion});
}
void validate(const Species& s) {
    require(!s.id.empty() && s.id.size() <= 256, "speciesId");
    require(s.traitsVersion > 0, "traitsVersion");
    require(s.height >= .1 && s.height <= 10, "stem.heightM");
    require(s.maxArc >= s.height && s.maxArc <= 20, "stem.maxArcM");
    require(s.radius > 0 && s.radius <= s.height * .1, "stem.radiusM");
    require(s.minScale > 0 && s.minScale <= 1, "stem.minScale");
    require(s.nodes >= 1 && s.nodes <= 32, "leaves.nodes");
    require(s.nodes == 32 || !(s.optional >> s.nodes), "adaptation.optionalNodes");
    require(s.petals >= 3 && s.petals <= 32, "flower.petals");
    require(s.leafLength > 0 && s.leafLength <= 2, "leaves.lengthM");
    require(s.flowerRadius > 0 && s.flowerRadius <= 1, "flower.radiusM");
    require(s.curvature >= 0 && s.curvature <= 2, "stem.curvature");
    require(s.maxWindDeg >= 0 && s.maxWindDeg <= 60, "adaptation.maxWindDeg");
    require(s.margin >= 0 && s.margin <= .2, "adaptation.clearanceM");
    require(s.lightOpt > .1 && s.lightOpt < 1, "adaptation.lightOpt");
    require(s.moistureOpt > .1 && s.moistureOpt < 1, "adaptation.moistureOpt");
    for (auto rgb : {s.leaf, s.petal}) {
        for (float c : rgb) {
            require(c >= 0 && c <= 1, "colour");
        }
    }
    require(!s.variants.empty() && s.variants.size() <= 4 &&
                std::set<Shape>(s.variants.begin(), s.variants.end()).size() == s.variants.size(),
            "adaptation.variants");
    for (auto v : s.variants) {
        require(int(v) >= 0 && int(v) < 4, "adaptation.variants");
    }
    auto scales = [](const auto& values, double lo, const char* field) {
        require(!values.empty() && values.size() <= 16 && values.front() == 1, field);
        double previous = 2;
        for (double value : values) {
            require(value >= lo && value < previous, field);
            previous = value;
        }
    };
    scales(s.scales, s.minScale, "adaptation.scales");
    scales(s.branchScales, 0, "adaptation.branchScales");
}
static Species parseSpecies(const Json& data) {
    require(integer(data.at("schemaVersion"), "schemaVersion") == 4, "schemaVersion");
    Species s;
    s.id = data.at("speciesId").get<std::string>();
    s.traitsVersion = integer(data.at("traitsVersion"), "traitsVersion");
    const auto& seed = data.at("genomeSeed");
    require(seed.is_number_integer() && seed >= 0 && seed <= UINT32_MAX, "genomeSeed");
    s.seed = seed.get<std::uint32_t>();
    const auto& stem = data.at("stem");
    s.height = stem.at("heightM");
    s.maxArc = stem.at("maxArcM");
    s.radius = stem.at("radiusM");
    s.minScale = stem.at("minScale");
    s.curvature = stem.value("curvature", 1.);
    const auto& leaves = data.at("leaves");
    require(leaves.at("arrangement") == "alternate", "leaves.arrangement");
    s.nodes = integer(leaves.at("nodes"), "leaves.nodes", 32);
    s.leafLength = leaves.value("lengthM", s.leafLength);
    s.leaf = leaves.value("colour", s.leaf);
    const auto& flower = data.at("flower");
    require(flower.at("required") == true, "flower.required");
    s.petals = integer(flower.at("petals"), "flower.petals", 32);
    s.flowerRadius = flower.value("radiusM", s.flowerRadius);
    s.petal = flower.value("colour", s.petal);
    const auto& a = data.at("adaptation");
    s.variants.clear();
    require(a.at("variants").is_array(), "adaptation.variants");
    for (const auto& v : a.at("variants")) {
        bool found = false;
        for (auto shape : {Shape::Upright, Shape::Left, Shape::Right, Shape::Low}) {
            if (v == name(shape)) {
                s.variants.push_back(shape);
                found = true;
            }
        }
        require(found, "adaptation.variants " + v.dump());
    }
    s.scales = a.at("scales").get<std::vector<double>>();
    s.branchScales = a.at("branchScales").get<std::vector<double>>();
    s.optional = 0;
    require(a.at("optionalNodes").is_array(), "adaptation.optionalNodes");
    for (const auto& n : a.at("optionalNodes")) {
        const int node = integer(n, "adaptation.optionalNodes", s.nodes);
        require(node > 0, "adaptation.optionalNodes");
        auto bit = 1u << (node - 1);
        require(!(s.optional & bit), "adaptation.optionalNodes (duplicate)");
        s.optional |= bit;
    }
    s.maxWindDeg = a.at("maxWindDeg");
    s.margin = a.at("clearanceM");
    s.lightOpt = a.at("lightOpt");
    s.moistureOpt = a.at("moistureOpt");
    validate(s);
    return s;
}
Species load(const std::filesystem::path& path) {
    try {
        std::ifstream input(path);
        if (!input) {
            throw std::runtime_error("Cannot read species");
        }
        auto data = Json::parse(input);
        return parseSpecies(data);
    } catch (const std::exception& e) {
        throw std::runtime_error(path.string() + " - " + e.what());
    }
}
static Json traits(const Species& s) {
    validate(s);
    Json variants = Json::array(), nodes = Json::array();
    for (auto shape : s.variants) {
        variants.push_back(name(shape));
    }
    for (int i = 0; i < s.nodes; ++i) {
        if (s.optional & (1u << i)) {
            nodes.push_back(i + 1);
        }
    }
    return Json{
        {"schemaVersion", 4},
        {"speciesId", s.id},
        {"traitsVersion", s.traitsVersion},
        {"genomeSeed", s.seed},
        {"stem",
         {{"heightM", s.height},
          {"maxArcM", s.maxArc},
          {"radiusM", s.radius},
          {"minScale", s.minScale},
          {"curvature", s.curvature}}},
        {"leaves",
         {{"arrangement", "alternate"}, {"nodes", s.nodes}, {"lengthM", s.leafLength}, {"colour", s.leaf}}},
        {"flower",
         {{"required", true}, {"petals", s.petals}, {"radiusM", s.flowerRadius}, {"colour", s.petal}}},
        {"adaptation",
         {{"variants", variants},
          {"optionalNodes", nodes},
          {"scales", s.scales},
          {"branchScales", s.branchScales},
          {"maxWindDeg", s.maxWindDeg},
          {"clearanceM", s.margin},
          {"lightOpt", s.lightOpt},
          {"moistureOpt", s.moistureOpt}}}};
}
void save(const Species& s, const std::filesystem::path& path) {
    write(path, traits(s));
}
static std::vector<Blueprint> readGarden(const std::filesystem::path& path, std::vector<MeadowZone>& zones) {
    std::ifstream input(path);
    if (!input) {
        throw std::runtime_error("Cannot read garden " + path.string());
    }
    auto data = Json::parse(input);
    const auto& names = data.at("assemblies");
    require(data.at("format") == "prkos.garden" && data.at("version") == 1 && names.is_array() &&
                !names.empty() && names.size() <= 16,
            "garden");
    if (data.contains("meadow")) {
        const auto& rows = data.at("meadow");
        require(rows.is_array() && !rows.empty() && rows.size() <= 256, "meadow zones");
        for (const auto& row : rows) {
            MeadowZone z{row.at("startM"), row.at("height"), row.at("density"),
                         row.at("bloom"),  row.at("warmth"), row.at("weights").get<std::vector<double>>()};
            require(zones.empty() ? z.start == 0 : z.start >= zones.back().start + .25, "meadow startM");
            require(z.height >= 0 && z.height <= 1 && z.density >= 0 && z.density <= 1 && z.bloom >= 0 &&
                        z.bloom <= 1 && std::abs(z.warmth) <= 1,
                    "meadow controls");
            require(z.weights.size() == names.size(), "meadow weights");
            double total = 0;
            for (double w : z.weights) {
                require(w >= 0 && w <= 100, "meadow weight");
                total += w;
            }
            require(total > 0, "meadow weight total");
            for (auto& w : z.weights) {
                w /= total;
            }
            zones.push_back(std::move(z));
        }
    }
    std::vector<Blueprint> result;
    std::set<std::string> seen;
    for (const auto& item : names) {
        auto name = item.get<std::string>();
        require(name.size() <= 255 && name.ends_with(".assembly.json") &&
                    name.find_first_of("/\\:") == std::string::npos && name.find('\0') == std::string::npos &&
                    seen.insert(name).second,
                "garden assembly filename");
        try {
            result.push_back(loadAssembly(path.parent_path() / name));
        } catch (const std::exception& e) {
            throw std::runtime_error(name + " - " + e.what());
        }
    }
    return result;
}
Garden loadGarden(const std::filesystem::path& path, std::span<const construction::Material> materials) {
    Garden result;
    std::vector<Blueprint> recipes;
    if (path.filename().string().ends_with(".garden.json")) {
        recipes = readGarden(path, result.meadow);
    } else {
        recipes.push_back(loadAssembly(path));
    }
    construction::Library shapes;
    for (auto& recipe : recipes) {
        shapes.validate(recipe.petals, materials);
        shapes.validate(recipe.leaves, materials);
        for (const auto& [id, edit] : recipe.edits) {
            if (edit.surface) {
                shapes.validate(*edit.surface, materials);
            }
        }
        auto full = assemble(recipe, false, materials);
        auto reduced = assemble(recipe, true, materials);
        auto& species = recipe.species;
        double extent = std::max({species.flowerRadius, species.leafLength * 1.5, species.radius});
        for (const auto& v : full.mesh) {
            extent = std::max(extent, std::hypot(double(v.x), double(v.y)));
        }
        result.library.flowers.push_back({species, full.form, std::move(full.mesh), std::move(reduced.mesh),
                                          full.form.arc.back() + extent});
        result.assemblies.push_back({std::move(recipe), std::move(full)});
    }
    return result;
}
Blueprint loadAssembly(const std::filesystem::path& path) {
    std::ifstream file(path);
    if (!file) {
        throw std::runtime_error("Cannot read assembly");
    }
    const auto data = Json::parse(file);
    Blueprint r;
    if (data.contains("schemaVersion")) {
        r.species = parseSpecies(data);
    } else {
        require(data.at("format") == "prkos.assembly" && data.at("version") == 1, "assembly format");
        r.species = parseSpecies(data.at("species"));
        if (data.contains("bloom")) {
            auto& b = data.at("bloom");
            auto& shape = r.bloom.emplace();
            shape.spiral = b.at("spiral");
            shape.openness = b.at("openness");
            shape.variation = b.at("variation");
            require(b.at("layers").is_array() && b.at("layers").size() <= 8 && b.at("envelope").size() == 3,
                    "bloom");
            for (auto& k : b.at("layers")) {
                shape.layers.push_back({integer(k.at("count"), "count", 32), k.at("angle"), k.at("length"),
                                        k.at("overlap"), k.at("tilt"), k.at("height")});
            }
            for (size_t i = 0; i < 3; ++i) {
                auto& v = b.at("envelope").at(i);
                shape.envelope[i] = {v.at(0), v.at(1), v.at(2)};
            }
        }
        if (data.contains("centre")) {
            const auto& c = data.at("centre");
            r.centre = FlowerCentre{integer(c.at("stamens"), "stamens", 64), c.at("pistil"),
                                    c.at("colour").get<Rgb>()};
        }
        if (data.contains("surfaces")) {
            r.petals = construction::decodeRecipe(data.at("surfaces").at("petals").dump());
            r.leaves = construction::decodeRecipe(data.at("surfaces").at("leaves").dump());
        }
        const auto& edits = data.at("edits");
        require(edits.is_object() && edits.size() <= 67, "organ edits");
        for (const auto& [id, v] : edits.items()) {
            Adjustment e;
            e.length = v.at("length");
            e.width = v.at("width");
            e.angle = v.at("angle");
            e.visible = v.at("visible");
            if (v.contains("surface")) {
                e.surface = construction::decodeRecipe(v.at("surface").dump());
            }
            if (v.contains("pigment")) {
                e.pigment = v.at("pigment").get<Rgb>();
            }
            r.edits.emplace(id, e);
        }
    }
    assemble(r);
    return r;
}
void saveAssembly(const Blueprint& input, const std::filesystem::path& path) {
    assemble(input);
    Json edits = Json::object();
    for (const auto& [id, e] : input.edits) {
        Json v = {{"length", e.length}, {"width", e.width}, {"angle", e.angle}, {"visible", e.visible}};
        if (e.pigment) {
            v["pigment"] = *e.pigment;
        }
        if (e.surface) {
            v["surface"] = Json::parse(construction::encodeRecipe(*e.surface));
        }
        edits[id] = v;
    }
    Json document = {{"format", "prkos.assembly"},
                     {"version", 1},
                     {"species", traits(input.species)},
                     {"edits", edits},
                     {"surfaces",
                      {{"petals", Json::parse(construction::encodeRecipe(input.petals))},
                       {"leaves", Json::parse(construction::encodeRecipe(input.leaves))}}}};
    if (input.bloom) {
        auto& b = *input.bloom;
        Json layers = Json::array(), envelope = Json::array();
        for (auto& k : b.layers) {
            layers.push_back({{"count", k.count},
                              {"angle", k.angle},
                              {"length", k.length},
                              {"overlap", k.overlap},
                              {"tilt", k.tilt},
                              {"height", k.height}});
        }
        for (auto& v : b.envelope) {
            envelope.push_back({v.x, v.y, v.z});
        }
        document["bloom"] = {{"spiral", b.spiral},
                             {"openness", b.openness},
                             {"variation", b.variation},
                             {"layers", layers},
                             {"envelope", envelope}};
    }
    if (input.centre) {
        const auto& c = *input.centre;
        document["centre"] = {{"stamens", c.stamens}, {"pistil", c.pistil}, {"colour", c.colour}};
    }
    write(path, document);
}
static Json triangles(const Mesh& mesh) {
    Json vertices = Json::array();
    for (const auto& v : mesh) {
        vertices.push_back(
            {v.arc, v.segment, v.x, v.y, v.start, v.end, v.phase, v.group, v.colour, v.normal, v.uv});
    }
    return vertices;
}
static Json modelData(const Species& s, const Form& f, const Mesh& mesh) {
    validate(s);
    Json axis = Json::array(), branches = Json::array();
    for (size_t i = 0; i < f.axis.size(); ++i) {
        axis.push_back({f.axis[i].x, f.axis[i].y, f.arc[i]});
    }
    for (const auto& b : f.branches) {
        branches.push_back({{"node", b.node},
                            {"scale", b.scale},
                            {"turnRad", b.turn},
                            {"arcM", b.arc},
                            {"reachM", {b.reach.x, b.reach.y}},
                            {"phase", b.phase}});
    }
    return Json{{"format", "prkos.flower"},
                {"version", 1},
                {"generator", generatorVersion},
                {"speciesId", s.id},
                {"genomeSeed", s.seed},
                {"genotypeKey", genotype(s)},
                {"traitsVersion", s.traitsVersion},
                {"meshId", f.meshId},
                {"variant", name(f.shape)},
                {"scale", f.scale},
                {"axisXYArcM", axis},
                {"up", "+Y"},
                {"bendRad", {f.left, f.right}},
                {"stemRadiusM", f.radius},
                {"flowerRadiusM", f.flowerRadius},
                {"branches", branches},
                {"layout", "arcM segment dx dy start end phase group rgb normal uv"},
                {"triangles", triangles(mesh)}};
}
void exportForm(const Species& s, const Form& f, const Mesh& mesh, const std::filesystem::path& path) {
    write(path, modelData(s, f, mesh));
}
void exportLibrary(const Library& library, const std::filesystem::path& path) {
    Json models = Json::array();
    for (const auto& model : library.flowers) {
        auto data = modelData(model.species, model.form, model.near);
        data["traits"] = traits(model.species);
        data["reducedTriangles"] = triangles(model.far);
        data["reachM"] = model.radius;
        models.push_back(std::move(data));
    }
    write(path, {{"format", "prkos.vegetation"},
                 {"version", 1},
                 {"generator", generatorVersion},
                 {"grass",
                  {{"heightM", library.grassHeight},
                   {"flexibility", library.flexibility},
                   {"bladesPerTuft", 10},
                   {"rows", {0, .5, 1}},
                   {"bendWeights", {0, .3, 1}}}},
                 {"models", models}});
}
static Mesh readMesh(const Json& data, const Form& f) {
    require(data.is_array() && !data.empty() && data.size() % 3 == 0 && data.size() <= 100000, "triangles");
    Mesh mesh;
    mesh.reserve(data.size());
    for (const auto& a : data) {
        require(a.is_array() && a.size() == 11, "vertex");
        Vertex v{a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7], a[8], a[9], a[10]};
        require(v.arc >= 0 && v.arc <= float(f.arc.back()) && v.segment >= 0 && v.segment <= 3 &&
                    v.segment == std::floor(v.segment) && std::abs(v.x) <= 10 && std::abs(v.y) <= 10 &&
                    v.start >= 0 && v.start < v.end && v.end <= 1 && std::abs(v.phase) < 100 &&
                    v.group >= 0 && v.group <= 33,
                "binding");
        for (float c : v.colour) {
            require(c >= 0 && c <= 1, "colour");
        }
        for (float n : v.normal) {
            require(std::abs(n) <= 1, "normal");
        }
        for (float u : v.uv) {
            require(std::abs(u) <= 1, "uv");
        }
        mesh.push_back(v);
    }
    return mesh;
}
Library loadLibrary(const std::filesystem::path& path) {
    std::ifstream input(path);
    if (!input) {
        throw std::runtime_error("Cannot read library " + path.string());
    }
    auto data = Json::parse(input);
    require(data.at("format") == "prkos.vegetation" && data.at("version") == 1 &&
                data.at("generator") == generatorVersion && data.at("models").is_array(),
            "library version");
    Library library;
    const auto& grass = data.at("grass");
    library.grassHeight = grass.at("heightM");
    library.flexibility = grass.at("flexibility");
    require(library.grassHeight >= .05 && library.grassHeight <= 1 && library.flexibility >= 0 &&
                library.flexibility <= 1 && grass.at("bladesPerTuft") == 10 &&
                grass.at("rows") == Json::array({0, .5, 1}) &&
                grass.at("bendWeights") == Json::array({0, .3, 1}),
            "grass profile");
    for (const auto& item : data.at("models")) {
        Model m;
        m.species = parseSpecies(item.at("traits"));
        auto& f = m.form;
        require(item.at("speciesId") == m.species.id && item.at("genomeSeed") == m.species.seed &&
                    item.at("genotypeKey") == genotype(m.species) && item.at("up") == "+Y" &&
                    item.at("version") == 1 && item.at("generator") == generatorVersion &&
                    item.at("format") == "prkos.flower",
                "identity");
        f.meshId = item.at("meshId");
        auto variant = std::find_if(m.species.variants.begin(), m.species.variants.end(),
                                    [&](Shape shape) { return name(shape) == item.at("variant"); });
        require(variant != m.species.variants.end(), "variant");
        f.shape = *variant;
        f.scale = item.at("scale");
        f.left = item.at("bendRad").at(0);
        f.right = item.at("bendRad").at(1);
        f.radius = item.at("stemRadiusM");
        f.flowerRadius = item.at("flowerRadiusM");
        const auto& axis = item.at("axisXYArcM");
        require(axis.size() == 5 && f.scale > 0 && f.scale <= 1 && f.left >= 0 && f.left <= 1.1 &&
                    f.right >= 0 && f.right <= 1.1,
                "axis");
        for (int i = 0; i < 5; ++i) {
            const auto& joint = axis.at(i);
            f.axis[i] = {joint.at(0), joint.at(1)};
            f.arc[i] = joint.at(2);
            require(i == 0 ? f.arc[i] == 0 && f.axis[i] == Vec2{}
                           : f.arc[i] > f.arc[i - 1] && f.arc[i] <= 20 &&
                                 std::abs(math::length(f.axis[i] - f.axis[i - 1]) -
                                          (f.arc[i] - f.arc[i - 1])) < 1e-6,
                    "arc");
        }
        for (const auto& b : item.at("branches")) {
            const auto& reach = b.at("reachM");
            f.branches.push_back({integer(b.at("node"), "node", 32),
                                  b.at("arcM"),
                                  b.at("scale"),
                                  b.at("turnRad"),
                                  b.at("phase"),
                                  {reach.at(0), reach.at(1)}});
        }
        m.radius = item.at("reachM");
        require(m.radius >= f.arc.back() && m.radius <= 32, "reachM");
        m.near = readMesh(item.at("triangles"), f);
        m.far = readMesh(item.at("reducedTriangles"), f);
        library.flowers.push_back(std::move(m));
    }
    return library;
}
} // namespace prkos::vegetation
