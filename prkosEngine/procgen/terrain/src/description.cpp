// Port of the data side of src/terrain.js (Rock.terrain): the JSON form of the terrain description and
// the collider. Keep the order of floating-point operations: see DETERMINISM.md.
#include "prkos/procgen/terrain/description.hpp"

#include "prkos/procgen/terrain/jsFormat.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>

namespace prkos::terrain {
std::optional<double> Source::param(std::string_view wanted) const {
    for (const Param& p : params) {
        if (p.name == wanted) {
            return p.value;
        }
    }
    return std::nullopt;
}

// ---------------------------------------------------------------- names of the kinds
namespace {
constexpr std::array<HoleKind, 2> HOLE_KINDS{HoleKind::Hole, HoleKind::Groove};
constexpr std::array<CavityKind, 4> CAVITY_KINDS{CavityKind::Through, CavityKind::Recess, CavityKind::Shallow,
                                                 CavityKind::Deep};
constexpr std::array<BedKind, 2> BED_KINDS{BedKind::Shelf, BedKind::Foreset};
constexpr std::array<PlateKind, 6> PLATE_KINDS{PlateKind::Cap,   PlateKind::CapLow,    PlateKind::CapRaised,
                                               PlateKind::Talus, PlateKind::BodyPlate, PlateKind::Ground};
} // namespace
std::string_view name(HoleKind kind) {
    return kind == HoleKind::Groove ? "groove" : "hole";
}
std::string_view name(CavityKind kind) {
    switch (kind) {
    case CavityKind::Through:
        return "through";
    case CavityKind::Recess:
        return "recess";
    case CavityKind::Shallow:
        return "shallow";
    case CavityKind::Deep:
        return "deep";
    }
    return "through";
}
std::string_view name(BedKind kind) {
    return kind == BedKind::Foreset ? "foreset" : "shelf";
}
std::string_view name(PlateKind kind) {
    switch (kind) {
    case PlateKind::Cap:
        return "cap";
    case PlateKind::CapLow:
        return "capLow";
    case PlateKind::CapRaised:
        return "capRaised";
    case PlateKind::Talus:
        return "talus";
    case PlateKind::BodyPlate:
        return "bodyPlate";
    case PlateKind::Ground:
        return "ground";
    }
    return "cap";
}

// ---------------------------------------------------------------- writing
// The members are written in the order in which Rock.terrain.build and the generator stages before
// it create them: JSON.stringify keeps that order, and the golden hashes are taken over its text.
namespace {
void writeRings(JsonWriter& json, const Rings& rings) {
    json.beginArray();
    for (const Ring& r : rings) {
        json.numbers(r);
    }
    json.endArray();
}
void writeHoles(JsonWriter& json, const std::vector<Hole>& holes) {
    json.beginArray();
    for (const Hole& h : holes) {
        json.beginObject();
        json.key("kind").string(name(h.kind));
        json.key("through").boolean(h.through);
        json.key("depth");
        if (h.depth) {
            json.number(*h.depth);
        } else {
            json.null();
        }
        json.key("ring").numbers(h.ring);
        if (h.rim) {
            json.key("rim").beginArray();
            for (const RimStep& s : *h.rim) {
                json.beginObject();
                json.key("ring").numbers(s.ring);
                json.key("depth").number(s.depth);
                json.endObject();
            }
            json.endArray();
        }
        if (h.cavity) {
            json.key("cavity").beginObject();
            json.key("kind").string(name(h.cavity->kind));
            json.key("cell").beginArray();
            json.number(h.cavity->cellI).number(h.cavity->cellJ).number(h.cavity->ring);
            json.endArray();
            json.endObject();
        }
        json.endObject();
    }
    json.endArray();
}
// `visual`: what the OchreV1 look keeps in the description; nothing is written for the Legacy look, so its
// text is the text it always had. The identity of a curve is written as 16 hex digits (JSON numbers are
// doubles).
void writeVisual(JsonWriter& json, const VisualInfo& visual) {
    if (visual.version == legacyVisualVersion) {
        return;
    }
    json.key("visual").beginObject();
    json.key("version").number(visual.version);
    const VisualParamsV2& p = visual.params;
    json.key("params").beginObject();
    json.key("compactness").number(p.compactness);
    json.key("variation").number(p.variation);
    json.key("zoneM").number(p.zoneM);
    json.key("holeDensity").number(p.holeDensity);
    json.key("throughRatio").number(p.throughRatio);
    json.key("angleDeg").number(p.angleDeg);
    json.key("warpM").number(p.warpM);
    json.endObject();
    json.key("origin").beginArray();
    json.number(visual.originM[0]).number(visual.originM[1]);
    json.endArray();
    json.key("surfaceIds").beginArray();
    for (const std::uint64_t id : visual.surfaceIds) {
        char text[17];
        std::snprintf(text, sizeof text, "%016llx", static_cast<unsigned long long>(id));
        json.string(text);
    }
    json.endArray();
    json.endObject();
}
// z, depth, relief (, ribAngle), rings, holes
void writeHoledPart(JsonWriter& json, const HoledPart& part, const double* ribAngle) {
    json.beginObject();
    json.key("z").number(part.z);
    json.key("depth").number(part.depth);
    json.key("relief").number(part.relief);
    if (ribAngle) {
        json.key("ribAngle").number(*ribAngle);
    }
    json.key("rings");
    writeRings(json, part.rings);
    json.key("holes");
    writeHoles(json, part.holes);
    json.endObject();
}
} // namespace

std::string toJson(const Description& terrain) {
    JsonWriter json;
    json.beginObject();
    json.key("format").string(Description::format);
    json.key("version").number(Description::version);

    json.key("world").beginObject();
    json.key("width").number(terrain.world.width);
    json.key("height").number(terrain.world.height);
    json.key("ground").number(terrain.world.ground);
    json.endObject();

    json.key("source").beginObject();
    json.key("seed").number(terrain.source.seed);
    json.key("curves").beginArray();
    for (const std::vector<Point>& curve : terrain.source.curves) {
        json.beginArray();
        for (const Point& p : curve) {
            json.beginArray().number(p.x).number(p.y).endArray();
        }
        json.endArray();
    }
    json.endArray();
    json.key("params").beginObject();
    for (const Param& p : terrain.source.params) {
        json.key(p.name).number(p.value);
    }
    json.endObject();
    if (!terrain.source.curveParams.empty()) {
        json.key("curveParams").beginArray();
        for (const std::vector<Param>& own : terrain.source.curveParams) {
            json.beginObject();
            for (const Param& p : own) {
                json.key(p.name).number(p.value);
            }
            json.endObject();
        }
        json.endArray();
    }
    json.endObject();

    json.key("projection").beginObject();
    json.key("px").number(terrain.projection.px);
    json.key("py").number(terrain.projection.py);
    json.endObject();

    const Parts& parts = terrain.parts;
    json.key("parts").beginObject();
    json.key("body");
    writeHoledPart(json, parts.body, &parts.body.ribAngle);
    json.key("recess");
    writeHoledPart(json, parts.recess, nullptr);
    json.key("beds").beginArray();
    for (const Bed& b : parts.beds) {
        json.beginObject();
        json.key("kind").string(name(b.kind));
        json.key("z").number(b.z);
        json.key("depth").number(b.depth);
        json.key("relief").number(b.relief);
        json.key("rings");
        writeRings(json, b.rings);
        json.endObject();
    }
    json.endArray();
    json.key("plates").beginArray();
    for (const Plate& p : parts.plates) {
        json.beginObject();
        json.key("kind").string(name(p.kind));
        json.key("z").number(p.z);
        json.key("depth").number(p.depth);
        json.key("relief").number(p.relief);
        json.key("ring").numbers(p.ring);
        json.key("normal")
            .beginArray()
            .number(p.normal[0])
            .number(p.normal[1])
            .number(p.normal[2])
            .endArray();
        json.key("topY").number(p.topY);
        json.key("surf").number(p.surf);
        if (p.sortZ) {
            json.key("sortZ").number(*p.sortZ);
        }
        if (p.shear) {
            const auto& sh = *p.shear;
            json.key("shear").beginArray().number(sh[0]).number(sh[1]).number(sh[2]).number(sh[3]).endArray();
        }
        if (!p.holes.empty()) {
            json.key("holes");
            writeRings(json, p.holes);
        }
        json.endObject();
    }
    json.endArray();
    if (!parts.caves.empty()) {
        json.key("caves").beginArray();
        for (const Cave& c : parts.caves) {
            json.beginObject();
            json.key("amount").number(c.amount);
            json.key("rings");
            writeRings(json, c.rings);
            json.endObject();
        }
        json.endArray();
    }
    if (!parts.peels.empty()) {
        json.key("peels").beginArray();
        for (const Peel& p : parts.peels) {
            json.beginObject();
            json.key("ring").numbers(p.ring);
            json.key("lip").number(p.lip);
            json.key("cell").beginArray().number(p.cellI).number(p.cellJ).endArray();
            json.endObject();
        }
        json.endArray();
    }
    json.endObject();

    // (the legacy `layers` and `sprites` of the reference would stand here)

    json.key("collision").beginObject();
    json.key("rings");
    writeRings(json, terrain.collision.rings);
    json.endObject();

    json.key("walkable").beginObject();
    json.key("headroom").number(terrain.walkable.headroom);
    json.key("maxStep").number(terrain.walkable.maxStep);
    json.key("lines");
    writeRings(json, terrain.walkable.lines);
    json.endObject();

    writeVisual(json, terrain.visual);

    json.endObject();
    return json.text();
}

// ---------------------------------------------------------------- reading
namespace {
// Objects keep the order of their members: `source.params` is written back in the order it was read.
using Json = nlohmann::ordered_json;

// Where a value sits in the document. Turned into text only when something is wrong with the value.
struct Where {
    const Where* parent{};
    std::string_view key{}; // name of the member; empty for the root and for an array element
    size_t index{};         // position of the array element
};
std::string path(const Where& at) {
    if (!at.parent) {
        return {};
    }
    std::string text = path(*at.parent);
    if (at.key.empty()) {
        text += '[' + std::to_string(at.index) + ']';
    } else {
        if (!text.empty()) {
            text += '.';
        }
        text += at.key;
    }
    return text;
}
[[noreturn]] void fail(const Where& at, const std::string& what) {
    const std::string where = path(at);
    throw std::runtime_error("terrain description: " + (where.empty() ? what : where + ": " + what));
}

// A member of an object, or nullptr when the object does not have it.
const Json* find(const Json& object, const Where& at, const char* key) {
    if (!object.is_object()) {
        fail(at, "expected an object");
    }
    const auto it = object.find(key);
    return it == object.end() ? nullptr : &*it;
}
// A member that must be there.
const Json& need(const Json& object, const Where& at, const char* key) {
    const Json* value = find(object, at, key);
    if (!value) {
        fail(Where{&at, key}, "this member is missing");
    }
    return *value;
}
double number(const Json& value, const Where& at) {
    if (!value.is_number()) {
        fail(at, "expected a number, found " + value.dump());
    }
    return value.get<double>();
}
double number(const Json& object, const Where& at, const char* key) {
    return number(need(object, at, key), Where{&at, key});
}
const Json& needArray(const Json& value, const Where& at) {
    if (!value.is_array()) {
        fail(at, "expected an array");
    }
    return value;
}
std::vector<double> numbers(const Json& value, const Where& at) {
    needArray(value, at);
    std::vector<double> out;
    out.reserve(value.size());
    for (const Json& v : value) {
        if (!v.is_number()) {
            fail(Where{&at, {}, out.size()}, "expected a number, found " + v.dump());
        }
        out.push_back(v.get<double>());
    }
    return out;
}
// A ring or a polyline: flat x, y pairs.
std::vector<double> coordinates(const Json& value, const Where& at) {
    std::vector<double> out = numbers(value, at);
    if (out.size() % 2 != 0) {
        fail(at, "expected x, y pairs, found " + std::to_string(out.size()) + " numbers");
    }
    return out;
}
std::vector<std::vector<double>> coordinateLists(const Json& value, const Where& at) {
    needArray(value, at);
    std::vector<std::vector<double>> out;
    out.reserve(value.size());
    for (const Json& v : value) {
        out.push_back(coordinates(v, Where{&at, {}, out.size()}));
    }
    return out;
}
template <size_t N> std::array<double, N> fixedNumbers(const Json& value, const Where& at) {
    needArray(value, at);
    if (value.size() != N) {
        fail(at, "expected " + std::to_string(N) + " numbers, found " + std::to_string(value.size()));
    }
    std::array<double, N> out{};
    for (size_t i = 0; i < N; i++) {
        out[i] = number(value[i], Where{&at, {}, i});
    }
    return out;
}
template <typename Kind, size_t N>
Kind readKind(const Json& value, const Where& at, const std::array<Kind, N>& all) {
    if (value.is_string()) {
        const std::string& text = value.get_ref<const std::string&>();
        for (const Kind k : all) {
            if (name(k) == text) {
                return k;
            }
        }
    }
    fail(at, "unknown kind " + value.dump());
}

std::vector<Hole> readHoles(const Json& value, const Where& at) {
    needArray(value, at);
    std::vector<Hole> holes;
    holes.reserve(value.size());
    for (const Json& j : value) {
        const Where here{&at, {}, holes.size()};
        Hole& h = holes.emplace_back();
        h.kind = readKind(need(j, here, "kind"), Where{&here, "kind"}, HOLE_KINDS);
        const Json& through = need(j, here, "through");
        if (!through.is_boolean()) {
            fail(Where{&here, "through"}, "expected true or false");
        }
        h.through = through.get<bool>();
        // `depth` is null for a hole cut through the whole part
        if (const Json* depth = find(j, here, "depth"); depth && !depth->is_null()) {
            h.depth = number(*depth, Where{&here, "depth"});
        }
        h.ring = coordinates(need(j, here, "ring"), Where{&here, "ring"});
        if (const Json* rim = find(j, here, "rim")) {
            const Where rimAt{&here, "rim"};
            needArray(*rim, rimAt);
            std::vector<RimStep>& steps = h.rim.emplace();
            steps.reserve(rim->size());
            for (const Json& s : *rim) {
                const Where stepAt{&rimAt, {}, steps.size()};
                RimStep& step = steps.emplace_back();
                step.ring = coordinates(need(s, stepAt, "ring"), Where{&stepAt, "ring"});
                step.depth = number(s, stepAt, "depth");
            }
        }
        if (const Json* cavity = find(j, here, "cavity")) {
            const Where cavityAt{&here, "cavity"};
            Cavity& c = h.cavity.emplace();
            c.kind = readKind(need(*cavity, cavityAt, "kind"), Where{&cavityAt, "kind"}, CAVITY_KINDS);
            const std::array<double, 3> cell =
                fixedNumbers<3>(need(*cavity, cavityAt, "cell"), Where{&cavityAt, "cell"});
            c.cellI = static_cast<std::int32_t>(cell[0]);
            c.cellJ = static_cast<std::int32_t>(cell[1]);
            c.ring = static_cast<std::uint32_t>(cell[2]);
        }
    }
    return holes;
}
VisualInfo readVisual(const Json& value, const Where& at) {
    VisualInfo visual;
    visual.version = static_cast<std::uint32_t>(number(value, at, "version"));
    const Where paramsAt{&at, "params"};
    const Json& params = need(value, at, "params");
    VisualParamsV2& p = visual.params;
    p.visualVersion = visual.version;
    p.compactness = number(params, paramsAt, "compactness");
    p.variation = number(params, paramsAt, "variation");
    p.zoneM = number(params, paramsAt, "zoneM");
    p.holeDensity = number(params, paramsAt, "holeDensity");
    p.throughRatio = number(params, paramsAt, "throughRatio");
    p.angleDeg = number(params, paramsAt, "angleDeg");
    p.warpM = number(params, paramsAt, "warpM");
    visual.originM = fixedNumbers<2>(need(value, at, "origin"), Where{&at, "origin"});
    const Where idsAt{&at, "surfaceIds"};
    const Json& ids = needArray(need(value, at, "surfaceIds"), idsAt);
    for (const Json& id : ids) {
        const Where here{&idsAt, {}, visual.surfaceIds.size()};
        if (!id.is_string() || id.get_ref<const std::string&>().size() != 16) {
            fail(here, "expected 16 hexadecimal digits, found " + id.dump());
        }
        const std::string& text = id.get_ref<const std::string&>();
        char* end = nullptr;
        const unsigned long long parsed = std::strtoull(text.c_str(), &end, 16);
        if (end != text.c_str() + text.size()) {
            fail(here, "expected 16 hexadecimal digits, found " + id.dump());
        }
        visual.surfaceIds.push_back(parsed);
    }
    return visual;
}
void readHoledPart(const Json& j, const Where& at, HoledPart& part) {
    part.z = number(j, at, "z");
    part.depth = number(j, at, "depth");
    part.relief = number(j, at, "relief");
    part.rings = coordinateLists(need(j, at, "rings"), Where{&at, "rings"});
    part.holes = readHoles(need(j, at, "holes"), Where{&at, "holes"});
}
std::vector<Bed> readBeds(const Json& value, const Where& at) {
    needArray(value, at);
    std::vector<Bed> beds;
    beds.reserve(value.size());
    for (const Json& j : value) {
        const Where here{&at, {}, beds.size()};
        Bed& b = beds.emplace_back();
        b.kind = readKind(need(j, here, "kind"), Where{&here, "kind"}, BED_KINDS);
        b.z = number(j, here, "z");
        b.depth = number(j, here, "depth");
        b.relief = number(j, here, "relief");
        b.rings = coordinateLists(need(j, here, "rings"), Where{&here, "rings"});
    }
    return beds;
}
std::vector<Plate> readPlates(const Json& value, const Where& at) {
    needArray(value, at);
    std::vector<Plate> plates;
    plates.reserve(value.size());
    for (const Json& j : value) {
        const Where here{&at, {}, plates.size()};
        Plate& p = plates.emplace_back();
        p.kind = readKind(need(j, here, "kind"), Where{&here, "kind"}, PLATE_KINDS);
        p.z = number(j, here, "z");
        p.depth = number(j, here, "depth");
        p.relief = number(j, here, "relief");
        p.ring = coordinates(need(j, here, "ring"), Where{&here, "ring"});
        p.normal = fixedNumbers<3>(need(j, here, "normal"), Where{&here, "normal"});
        p.topY = number(j, here, "topY");
        const double surf = number(j, here, "surf");
        if (surf != std::floor(surf) || surf < -1 || surf > 1e9) {
            fail(Where{&here, "surf"}, "expected the index of a curve or -1, found " + jsNumber(surf));
        }
        p.surf = static_cast<int>(surf);
        if (const Json* sortZ = find(j, here, "sortZ")) {
            p.sortZ = number(*sortZ, Where{&here, "sortZ"});
        }
        if (const Json* shear = find(j, here, "shear")) {
            p.shear = fixedNumbers<4>(*shear, Where{&here, "shear"});
        }
        if (const Json* holes = find(j, here, "holes")) {
            p.holes = coordinateLists(*holes, Where{&here, "holes"});
        }
    }
    return plates;
}
Source readSource(const Json& j, const Where& at) {
    Source source;
    const double seed = number(j, at, "seed");
    if (seed != std::floor(seed) || seed < 0 || seed > 4294967295.0) {
        fail(Where{&at, "seed"}, "expected an unsigned 32-bit integer, found " + jsNumber(seed));
    }
    source.seed = static_cast<std::uint32_t>(seed);

    const Where curvesAt{&at, "curves"};
    const Json& curves = needArray(need(j, at, "curves"), curvesAt);
    source.curves.reserve(curves.size());
    for (const Json& c : curves) {
        const Where curveAt{&curvesAt, {}, source.curves.size()};
        needArray(c, curveAt);
        std::vector<Point>& curve = source.curves.emplace_back();
        curve.reserve(c.size());
        for (const Json& p : c) {
            const auto xy = fixedNumbers<2>(p, Where{&curveAt, {}, curve.size()});
            curve.push_back({xy[0], xy[1]});
        }
    }

    const Where paramsAt{&at, "params"};
    const Json& params = need(j, at, "params");
    if (!params.is_object()) {
        fail(paramsAt, "expected an object");
    }
    source.params.reserve(params.size());
    for (const auto& [key, value] : params.items()) {
        source.params.push_back({key, number(value, Where{&paramsAt, key})});
    }

    if (j.contains("curveParams")) {
        const Where ownAt{&at, "curveParams"};
        const Json& own = needArray(j.at("curveParams"), ownAt);
        for (const Json& o : own) {
            const Where curveAt{&ownAt, {}, source.curveParams.size()};
            if (!o.is_object()) {
                fail(curveAt, "expected an object");
            }
            std::vector<Param>& list = source.curveParams.emplace_back();
            for (const auto& [key, value] : o.items()) {
                list.push_back({key, number(value, Where{&curveAt, key})});
            }
        }
    }
    return source;
}
} // namespace

Description fromJson(std::string_view json) {
    Json root;
    try {
        // (no callback, exceptions on, comments ignored: JSONC)
        root = Json::parse(json.begin(), json.end(), nullptr, true, true);
    } catch (const Json::exception& error) {
        throw std::runtime_error(std::string("terrain description: not valid JSON: ") + error.what());
    }
    const Where top{};
    const Json& format = need(root, top, "format");
    if (!format.is_string() || format.get_ref<const std::string&>() != Description::format) {
        throw std::runtime_error("terrain description: format is " + format.dump() + ", expected \"" +
                                 std::string(Description::format) + "\"");
    }
    const Json& version = need(root, top, "version");
    if (!version.is_number() || version.get<double>() != Description::version) {
        throw std::runtime_error("terrain description: version " + version.dump() +
                                 " is not supported (this reader understands version " +
                                 std::to_string(Description::version) + ")");
    }

    Description terrain;
    const Where worldAt{&top, "world"};
    const Json& world = need(root, top, "world");
    terrain.world.width = number(world, worldAt, "width");
    terrain.world.height = number(world, worldAt, "height");
    terrain.world.ground = number(world, worldAt, "ground");

    terrain.source = readSource(need(root, top, "source"), Where{&top, "source"});

    const Where projectionAt{&top, "projection"};
    const Json& projection = need(root, top, "projection");
    terrain.projection.px = number(projection, projectionAt, "px");
    terrain.projection.py = number(projection, projectionAt, "py");

    const Where partsAt{&top, "parts"};
    const Json& parts = need(root, top, "parts");
    const Where bodyAt{&partsAt, "body"};
    const Json& body = need(parts, partsAt, "body");
    readHoledPart(body, bodyAt, terrain.parts.body);
    if (const Json* ribAngle = find(body, bodyAt, "ribAngle")) {
        terrain.parts.body.ribAngle = number(*ribAngle, Where{&bodyAt, "ribAngle"});
    }
    readHoledPart(need(parts, partsAt, "recess"), Where{&partsAt, "recess"}, terrain.parts.recess);
    if (const Json* beds = find(parts, partsAt, "beds")) {
        terrain.parts.beds = readBeds(*beds, Where{&partsAt, "beds"});
    }
    terrain.parts.plates = readPlates(need(parts, partsAt, "plates"), Where{&partsAt, "plates"});
    if (const Json* caves = find(parts, partsAt, "caves")) {
        const Where cavesAt{&partsAt, "caves"};
        needArray(*caves, cavesAt);
        for (const Json& c : *caves) {
            const Where here{&cavesAt, {}, terrain.parts.caves.size()};
            Cave& cave = terrain.parts.caves.emplace_back();
            cave.amount = number(c, here, "amount");
            cave.rings = coordinateLists(need(c, here, "rings"), Where{&here, "rings"});
        }
    }
    if (const Json* peels = find(parts, partsAt, "peels")) {
        const Where peelsAt{&partsAt, "peels"};
        needArray(*peels, peelsAt);
        for (const Json& p : *peels) {
            const Where here{&peelsAt, {}, terrain.parts.peels.size()};
            Peel& peel = terrain.parts.peels.emplace_back();
            peel.ring = coordinates(need(p, here, "ring"), Where{&here, "ring"});
            peel.lip = number(p, here, "lip");
            const std::array<double, 2> cell = fixedNumbers<2>(need(p, here, "cell"), Where{&here, "cell"});
            peel.cellI = static_cast<std::int32_t>(cell[0]);
            peel.cellJ = static_cast<std::int32_t>(cell[1]);
        }
    }

    // (`layers` and `sprites`, the legacy flat data of the reference, are not read)

    const Where collisionAt{&top, "collision"};
    terrain.collision.rings = coordinateLists(need(need(root, top, "collision"), collisionAt, "rings"),
                                              Where{&collisionAt, "rings"});

    const Where walkableAt{&top, "walkable"};
    const Json& walkable = need(root, top, "walkable");
    terrain.walkable.headroom = number(walkable, walkableAt, "headroom");
    terrain.walkable.maxStep = number(walkable, walkableAt, "maxStep");
    terrain.walkable.lines =
        coordinateLists(need(walkable, walkableAt, "lines"), Where{&walkableAt, "lines"});
    if (const Json* visual = find(root, top, "visual")) {
        terrain.visual = readVisual(*visual, Where{&top, "visual"});
    }
    return terrain;
}

// ---------------------------------------------------------------- collider (pure)
// Even-odd point-in-polygon on the collision rings, accelerated by a grid: for every grid corner the
// inside state is precomputed (scanline crossings), and a query only counts crossings of the short
// segment from its cell corner to the point with the edges touching that cell.
// solid(x, y) is also true outside the world horizontally and below its bottom.
namespace {
constexpr double OX = 0.0137, OY = 0.0071; // corners are nudged off the lattice (no vertex hits)

// clampI of the reference; the value comes from Math.floor and the result is an index.
int clampI(double v, int a, int b) {
    return v < a ? a : v > b ? b : static_cast<int>(v);
}
} // namespace

Collider::Collider(const Description& terrain, double cell)
    : C(cell > 0 ? cell : 16), W(terrain.world.width), H(terrain.world.height) {
    // A world without a size has no inside: solid() answers from its bounds alone.
    if (!(W > 0 && H > 0) || !std::isfinite(W) || !std::isfinite(H)) {
        return;
    }
    nx = static_cast<int>(std::ceil(W / C)) + 1;
    ny = static_cast<int>(std::ceil(H / C)) + 1;

    size_t points = 0;
    for (const Ring& r : terrain.collision.rings) {
        points += r.size() / 2;
    }
    E.reserve(points * 4);
    for (const Ring& r : terrain.collision.rings) {
        for (size_t i = 0, n = r.size() - r.size() % 2; i < n; i += 2) {
            const size_t j = (i + 2) % n;
            E.insert(E.end(), {r[i], r[i + 1], r[j], r[j + 1]});
        }
    }
    const std::uint32_t nE = static_cast<std::uint32_t>(E.size() / 4);

    // The reference keeps a list of edges per touched cell in a Map. Here the lists lie one after the
    // other in cellEdges (counted first, then filled); within a cell the edges keep their order.
    struct Cells {
        int i0, i1, j0, j1;
    };
    const auto cellsOf = [&](std::uint32_t e) {
        const double x0 = E[4 * e], y0 = E[4 * e + 1], x1 = E[4 * e + 2], y1 = E[4 * e + 3];
        return Cells{clampI(std::floor(std::min(x0, x1) / C), 0, nx - 1),
                     clampI(std::floor(std::max(x0, x1) / C), 0, nx - 1),
                     clampI(std::floor(std::min(y0, y1) / C), 0, ny - 1),
                     clampI(std::floor(std::max(y0, y1) / C), 0, ny - 1)};
    };
    const size_t nCells = static_cast<size_t>(nx) * static_cast<size_t>(ny);
    cellStart.assign(nCells + 1, 0);
    for (std::uint32_t e = 0; e < nE; e++) {
        const Cells c = cellsOf(e);
        for (int j = c.j0; j <= c.j1; j++) {
            for (int i = c.i0; i <= c.i1; i++) {
                cellStart[static_cast<size_t>(j) * nx + i + 1]++;
            }
        }
    }
    for (size_t k = 0; k < nCells; k++) {
        cellStart[k + 1] += cellStart[k];
    }
    cellEdges.resize(cellStart[nCells]);
    std::vector<std::uint32_t> next(cellStart.begin(), cellStart.end() - 1);
    std::vector<std::vector<std::uint32_t>> rows(
        static_cast<size_t>(ny)); // per row of corners: the edges crossing it
    for (std::uint32_t e = 0; e < nE; e++) {
        const Cells c = cellsOf(e);
        for (int j = c.j0; j <= c.j1; j++) {
            for (int i = c.i0; i <= c.i1; i++) {
                cellEdges[next[static_cast<size_t>(j) * nx + i]++] = e;
            }
        }
        const double y0 = E[4 * e + 1], y1 = E[4 * e + 3];
        const double first = std::max(0.0, std::ceil((std::min(y0, y1) - OY) / C));
        const double last = std::min(static_cast<double>(ny - 1), std::floor((std::max(y0, y1) - OY) / C));
        if (first <= last) {
            for (int j = static_cast<int>(first); j <= static_cast<int>(last); j++) {
                rows[static_cast<size_t>(j)].push_back(e);
            }
        }
    }

    corner.assign(nCells, 0);
    std::vector<double> xs;
    for (int j = 0; j < ny; j++) {
        const double y = j * C + OY;
        xs.clear();
        for (const std::uint32_t e : rows[static_cast<size_t>(j)]) {
            const double y0 = E[4 * e + 1], y1 = E[4 * e + 3];
            if ((y0 > y) != (y1 > y)) {
                xs.push_back(E[4 * e] + (E[4 * e + 2] - E[4 * e]) * (y - y0) / (y1 - y0));
            }
        }
        std::sort(xs.begin(), xs.end()); // (only how many crossings lie left of a corner matters)
        size_t p = 0;
        for (int i = 0; i < nx; i++) {
            const double x = i * C + OX;
            while (p < xs.size() && xs[p] < x) {
                p++;
            }
            corner[static_cast<size_t>(j) * nx + i] = static_cast<std::uint8_t>(p & 1);
        }
    }
}

// Does the segment a-b cross the edge e?
bool Collider::cross(double ax, double ay, double bx, double by, std::uint32_t e) const {
    const double px = E[4 * e], py = E[4 * e + 1], qx = E[4 * e + 2], qy = E[4 * e + 3];
    const double d1 = (bx - ax) * (py - ay) - (by - ay) * (px - ax);
    const double d2 = (bx - ax) * (qy - ay) - (by - ay) * (qx - ax);
    if ((d1 > 0) == (d2 > 0)) {
        return false;
    }
    const double d3 = (qx - px) * (ay - py) - (qy - py) * (ax - px);
    const double d4 = (qx - px) * (by - py) - (qy - py) * (bx - px);
    return (d3 > 0) != (d4 > 0);
}

bool Collider::solid(double x, double y) const {
    if (x < 0 || x >= W || y >= H) {
        return true;
    }
    if (y < 0) {
        return false;
    }
    // (no grid, or not a number: the reference reads outside its arrays here and answers false)
    if (nx == 0 || std::isnan(x) || std::isnan(y)) {
        return false;
    }
    const int i = std::min(nx - 1, static_cast<int>(std::floor(x / C)));
    const int j = std::min(ny - 1, static_cast<int>(std::floor(y / C)));
    const size_t k = static_cast<size_t>(j) * nx + i;
    unsigned s = corner[k];
    const double ax = i * C + OX, ay = j * C + OY;
    for (std::uint32_t at = cellStart[k], end = cellStart[k + 1]; at < end; at++) {
        if (cross(ax, ay, x, y, cellEdges[at])) {
            s ^= 1;
        }
    }
    return s == 1;
}
} // namespace prkos::terrain
