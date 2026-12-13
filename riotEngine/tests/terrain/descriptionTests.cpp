// Checks the terrain description, its JSON form, the collider and the scene against the golden files
// recorded from the JavaScript reference.
//
//     terrain_description_tests riotEngine/tests/fixtures/terrain/golden
//
// For every case of index.json:
//   a. tooling   the golden `terrain`, written by a generic writer through JsonWriter, has the golden hash
//                (member order kept, numbers formatted as JSON.stringify does);
//   b. roundtrip toJson(fromJson(that text)) is that text without the legacy `layers` and `sprites`;
//   c. collision Collider::solid on the grid of tools/golden.html has the golden rows and hash;
//   d. scene     the draw order of scene::build has the golden entries and hash.
// A mismatch names the first value that differs. Once, on the first case: the reader's handling of
// comments, unknown members and malformed input.
//
// To compare a complete scene with the reference (the golden files hold four values per prism):
//
//     terrain_description_tests <golden dir> --scene <case> [lightAngle=60 tone=0.5 sky=null ...] > cpp.json
//
// prints what `JSON.stringify(Rock.scene.build(T, options))` prints in the reference for the golden
// terrain T of that case (see PORTING.md, section 4, for running a snippet of the reference).
#include "riot/procgen/terrain/description.hpp"
#include "riot/procgen/terrain/jsFormat.hpp"
#include "riot/procgen/terrain/scene.hpp"

#include <nlohmann/json.hpp>

#include <cstdlib>
#include <fstream>
#include <functional>
#include <iostream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>

using Json = nlohmann::ordered_json; // keeps the order of the members, as JSON.stringify does
using namespace riot::terrain;

namespace {
int failures = 0;
void fail(const std::string& what) {
    if (++failures <= 40) {
        std::cerr << "FAIL " << what << '\n';
    }
}

std::string readFile(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        throw std::runtime_error("cannot read " + path);
    }
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}

// ---------------------------------------------------------------- generic writer
// Any parsed JSON value through JsonWriter: the text JSON.stringify gives for it.
void write(JsonWriter& json, const Json& value) {
    if (value.is_object()) {
        json.beginObject();
        for (const auto& [key, member] : value.items()) {
            json.key(key);
            write(json, member);
        }
        json.endObject();
    } else if (value.is_array()) {
        json.beginArray();
        for (const Json& element : value) {
            write(json, element);
        }
        json.endArray();
    } else if (value.is_number()) {
        json.number(value.get<double>());
    } else if (value.is_string()) {
        json.string(value.get_ref<const std::string&>());
    } else if (value.is_boolean()) {
        json.boolean(value.get<bool>());
    } else {
        json.null();
    }
}
std::string stringify(const Json& value) {
    JsonWriter json;
    write(json, value);
    return json.text();
}

// ---------------------------------------------------------------- where two documents differ
std::string brief(const Json& value) {
    std::string text = value.dump();
    if (text.size() > 80) {
        text = text.substr(0, 77) + "...";
    }
    return text;
}
// The first place where `got` differs from `want`, as "path: got ..., reference ...".
std::optional<std::string> firstDifference(const Json& got, const Json& want, const std::string& path) {
    if (got.is_object() && want.is_object()) {
        auto g = got.begin();
        auto w = want.begin();
        for (size_t i = 0; g != got.end() && w != want.end(); ++g, ++w, ++i) {
            if (g.key() != w.key()) {
                return path + ": member " + std::to_string(i) + " is \"" + g.key() + "\", reference \"" +
                       w.key() + "\"";
            }
            if (auto inner = firstDifference(g.value(), w.value(), path + "." + g.key())) {
                return inner;
            }
        }
        if (got.size() != want.size()) {
            return path + ": " + std::to_string(got.size()) + " members, reference " +
                   std::to_string(want.size());
        }
        return std::nullopt;
    }
    if (got.is_array() && want.is_array()) {
        for (size_t i = 0; i < got.size() && i < want.size(); i++) {
            if (auto inner = firstDifference(got[i], want[i], path + "[" + std::to_string(i) + "]")) {
                return inner;
            }
        }
        if (got.size() != want.size()) {
            return path + ": " + std::to_string(got.size()) + " elements, reference " +
                   std::to_string(want.size());
        }
        return std::nullopt;
    }
    if (got.is_number() && want.is_number()) {
        const double a = got.get<double>(), b = want.get<double>();
        return a == b ? std::nullopt
                      : std::optional(path + ": got " + jsNumber(a) + ", reference " + jsNumber(b));
    }
    return got == want ? std::nullopt
                       : std::optional(path + ": got " + brief(got) + ", reference " + brief(want));
}
// Two texts that should be equal: the first differing value, or the first differing character when the
// values are equal and only their spelling differs.
std::string textDifference(const std::string& got, const std::string& want) {
    try {
        if (auto difference = firstDifference(Json::parse(got), Json::parse(want), "terrain")) {
            return *difference;
        }
    } catch (const std::exception& error) {
        return std::string("the text is not JSON: ") + error.what();
    }
    size_t at = 0;
    while (at < got.size() && at < want.size() && got[at] == want[at]) {
        at++;
    }
    const size_t from = at < 30 ? 0 : at - 30;
    return "same values, text differs at character " + std::to_string(at) + ": got ..." +
           got.substr(from, 60) + "..., reference ..." + want.substr(from, 60) + "...";
}
// The golden file holds every number as JSON.stringify printed it: the first one that jsNumber prints
// differently (numbers inside the "terrain" section and elsewhere alike).
std::string firstNumberFormattedDifferently(const std::string& fileText) {
    bool inString = false;
    for (size_t i = 0; i < fileText.size(); i++) {
        const char c = fileText[i];
        if (inString) {
            if (c == '\\') {
                i++;
            } else if (c == '"') {
                inString = false;
            }
        } else if (c == '"') {
            inString = true;
        } else if (c == '-' || (c >= '0' && c <= '9')) {
            size_t end = i;
            while (end < fileText.size() &&
                   std::string_view("+-.eE0123456789").find(fileText[end]) != std::string_view::npos) {
                end++;
            }
            const std::string token = fileText.substr(i, end - i);
            const std::string ours = jsNumber(std::strtod(token.c_str(), nullptr));
            if (ours != token) {
                return "the number " + token + " of the golden file is written as " + ours;
            }
            i = end - 1;
        }
    }
    return "every number of the golden file is formatted alike: the member order, a string or the data "
           "differs";
}

// ---------------------------------------------------------------- the scene as JSON
// The summary of the golden files: the draw order.
std::string sceneSummary(const scene::Scene& S) {
    JsonWriter json;
    json.beginObject();
    json.key("prisms").beginArray();
    for (const scene::Prism& p : S.prisms) {
        json.beginArray()
            .number(p.kind)
            .number(p.z)
            .number(p.sortZ)
            .number(static_cast<double>(p.front.size()))
            .endArray();
    }
    json.endArray();
    json.key("zMin").number(S.zMin);
    json.key("zMax").number(S.zMax);
    json.key("reliefMax").number(S.reliefMax);
    json.endObject();
    return json.text();
}

template <size_t N> void writeNumbers(JsonWriter& json, const std::array<double, N>& values) {
    json.beginArray();
    for (const double v : values) {
        json.number(v);
    }
    json.endArray();
}
void writeRings(JsonWriter& json, const Rings& rings) {
    json.beginArray();
    for (const Ring& r : rings) {
        json.numbers(r);
    }
    json.endArray();
}
// The complete scene with the members in the order of the reference object: JSON.stringify(scene).
std::string sceneJson(const scene::Scene& S) {
    JsonWriter json;
    json.beginObject();
    json.key("proj").beginObject();
    json.key("px").number(S.proj.px);
    json.key("py").number(S.proj.py);
    json.endObject();
    json.key("light");
    writeNumbers(json, S.light);
    json.key("ambient").number(S.ambient);
    json.key("diffuse").number(S.diffuse);
    json.key("shadow").number(S.shadow);
    json.key("bounce");
    if (S.bounce) {
        json.beginObject();
        json.key("amount").number(S.bounce->amount);
        json.key("colour");
        writeNumbers(json, S.bounce->colour);
        json.endObject();
    } else {
        json.null();
    }
    json.key("toon");
    if (S.toon) {
        json.beginObject();
        json.key("steps").number(S.toon->steps);
        json.key("soft").number(S.toon->soft);
        json.endObject();
    } else {
        json.null();
    }
    json.key("sky");
    if (S.sky) {
        json.beginObject();
        json.key("colour");
        writeNumbers(json, S.sky->colour);
        json.key("amount").number(S.sky->amount);
        json.key("rim").number(S.sky->rim);
        json.key("rimPower").number(S.sky->rimPower);
        json.endObject();
    } else {
        json.null();
    }
    json.key("style").beginObject();
    json.key("reliefScale").number(S.style.reliefScale);
    json.key("aoLarge").number(S.style.aoLarge);
    json.key("ink").number(S.style.ink);
    json.key("volume");
    if (S.style.volume.empty()) {
        json.null();
    } else {
        json.beginArray();
        for (const scene::VolumeScale& v : S.style.volume) {
            json.beginArray().number(v.sigma).number(v.amplitude).endArray();
        }
        json.endArray();
    }
    json.key("shingles");
    if (const auto& sh = S.style.shingles) {
        json.beginObject();
        json.key("size");
        writeNumbers(json, sh->size);
        json.key("turn").number(sh->turn);
        json.key("jitter").number(sh->jitter);
        json.key("tilt").number(sh->tilt);
        json.key("tiltJitter").number(sh->tiltJitter);
        json.key("twist").number(sh->twist);
        json.key("offset").number(sh->offset);
        json.key("step").number(sh->step);
        json.key("bevel").number(sh->bevel);
        json.key("seam").number(sh->seam);
        json.key("seamDark").number(sh->seamDark);
        json.key("shade").number(sh->shade);
        json.key("value").number(sh->value);
        if (sh->matTurn) {
            json.key("matTurn").number(*sh->matTurn);
        }
        json.endObject();
    } else {
        json.null();
    }
    json.key("holeDepth");
    if (const auto& hd = S.style.holeDepth) {
        json.beginObject();
        json.key("width").number(hd->width);
        json.key("min").number(hd->min);
        json.key("max").number(hd->max);
        json.key("slope").number(hd->slope);
        json.key("dark").number(hd->dark);
        json.key("lip").number(hd->lip);
        json.key("shade").number(hd->shade);
        json.key("sky").number(hd->sky);
        json.key("up").number(hd->up);
        json.key("colour");
        if (hd->colour) {
            writeNumbers(json, *hd->colour);
        } else {
            json.null();
        }
        json.key("ambient").number(hd->ambient);
        json.key("cool").number(hd->cool);
        json.key("grey").number(hd->grey);
        json.key("haze").number(hd->haze);
        json.endObject();
    } else {
        json.null();
    }
    json.endObject();
    json.key("zMin").number(S.zMin);
    json.key("zMax").number(S.zMax);
    json.key("reliefMax").number(S.reliefMax);
    json.key("prisms").beginArray();
    for (const scene::Prism& p : S.prisms) {
        json.beginObject();
        json.key("id").number(p.id);
        json.key("kind").number(p.kind);
        json.key("z").number(p.z);
        json.key("depth").number(p.depth);
        json.key("front");
        writeRings(json, p.front);
        json.key("walls").beginArray();
        for (const scene::Wall& w : p.walls) {
            json.beginObject();
            json.key("ring").numbers(w.ring);
            json.key("from").number(w.from);
            json.key("to").number(w.to);
            json.endObject();
        }
        json.endArray();
        json.key("back");
        writeRings(json, p.back);
        json.key("floors").beginArray();
        for (const scene::Floor& f : p.floors) {
            json.beginObject();
            json.key("rings");
            writeRings(json, f.rings);
            json.key("depth").number(f.depth);
            json.endObject();
        }
        json.endArray();
        json.key("normal");
        writeNumbers(json, p.normal);
        json.key("relief").number(p.relief);
        json.key("bbox");
        writeNumbers(json, p.bbox);
        json.key("sortY").number(p.sortY);
        json.key("sortZ").number(p.sortZ);
        if (p.shear) {
            json.key("shear");
            writeNumbers(json, *p.shear);
        }
        if (p.tone) {
            json.key("tone").number(*p.tone);
        }
        json.endObject();
    }
    json.endArray();
    json.key("volumes").beginArray();
    for (const scene::Volume& v : S.volumes) {
        json.beginObject();
        json.key("kind").number(v.kind);
        json.key("rings");
        writeRings(json, v.rings);
        json.endObject();
    }
    json.endArray();
    json.key("holes").beginArray();
    for (const scene::Hole& h : S.holes) {
        json.beginObject();
        json.key("kind").number(h.kind);
        json.key("ring").numbers(h.ring);
        json.key("width").number(h.width);
        json.key("z").number(h.z);
        json.key("depth").number(h.depth);
        json.endObject();
    }
    json.endArray();
    json.key("world").beginObject();
    json.key("width").number(S.world.width);
    json.key("height").number(S.world.height);
    json.key("ground").number(S.world.ground);
    json.endObject();
    json.key("toned").boolean(S.toned);
    json.key("ribAngle").number(S.ribAngle);
    json.endObject();
    return json.text();
}

// `name=value` arguments of --scene as build options. Numbers: lightAngle lightFront ambient diffuse
// shadow reliefScale aoLarge ink tone skyAmount skyRim toonSteps toonSoft; light=x,y,z;
// bounce|toon|sky|volume|shingles|holeDepth=null; shingles=plain|ribs.
scene::Options sceneOptions(int count, char** arguments) {
    scene::Options options;
    for (int k = 0; k < count; k++) {
        const std::string argument = arguments[k];
        const size_t equals = argument.find('=');
        if (equals == std::string::npos) {
            throw std::runtime_error("expected name=value, found " + argument);
        }
        const std::string name = argument.substr(0, equals), value = argument.substr(equals + 1);
        const double number = std::strtod(value.c_str(), nullptr);
        const bool none = value == "null";
        if (name == "lightAngle") {
            options.lightAngle = number;
        } else if (name == "lightFront") {
            options.lightFront = number;
        } else if (name == "light") {
            std::array<double, 3> light{};
            std::istringstream parts(value);
            std::string part;
            for (size_t i = 0; i < 3 && std::getline(parts, part, ','); i++) {
                light[i] = std::strtod(part.c_str(), nullptr);
            }
            options.light = light;
        } else if (name == "ambient") {
            options.ambient = number;
        } else if (name == "diffuse") {
            options.diffuse = number;
        } else if (name == "shadow") {
            options.shadow = number;
        } else if (name == "reliefScale") {
            options.reliefScale = number;
        } else if (name == "aoLarge") {
            options.aoLarge = number;
        } else if (name == "ink") {
            options.ink = number;
        } else if (name == "tone") {
            options.tone = number;
        } else if (name == "skyAmount") {
            options.sky->amount = number;
        } else if (name == "skyRim") {
            options.sky->rim = number;
        } else if (name == "toonSteps") {
            if (number == 0) {
                options.toon.reset();
            } else {
                options.toon->steps = number;
            }
        } else if (name == "toonSoft") {
            options.toon->soft = number;
        } else if (name == "bounce" && none) {
            options.bounce.reset();
        } else if (name == "toon" && none) {
            options.toon.reset();
        } else if (name == "sky" && none) {
            options.sky.reset();
        } else if (name == "volume" && none) {
            options.volume.clear();
        } else if (name == "holeDepth" && none) {
            options.holeDepth.reset();
        } else if (name == "shingles" && none) {
            options.shingles.emplace();
        } else if (name == "shingles" && value == "plain") {
            options.shingles = scene::SHINGLES;
        } else if (name == "shingles" && value == "ribs") {
            options.shingles = scene::SHINGLES_RIBS;
        } else {
            throw std::runtime_error("unknown option " + argument);
        }
    }
    return options;
}

// ---------------------------------------------------------------- the checks of one case
void checkCase(const std::string& directory, const std::string& name) {
    const std::string fileText = readFile(directory + "/" + name + ".json");
    const Json golden = Json::parse(fileText);
    const Json& hashes = golden.at("hashes");
    const Json& goldenTerrain = golden.at("terrain");
    const int before = failures;

    // a. the generic writer reproduces the reference text of the terrain
    const std::string referenceText = stringify(goldenTerrain);
    if (fnv1aHex(referenceText) != hashes.at("terrain").get<std::string>()) {
        fail(name + ", terrain (tooling): hash " + fnv1aHex(referenceText) + ", reference " +
             hashes.at("terrain").get<std::string>() + "; " + firstNumberFormattedDifferently(fileText));
    }

    // b. reading and writing gives the same text without the legacy sections
    Json modern = goldenTerrain;
    modern.erase("layers");
    modern.erase("sprites");
    const std::string expected = stringify(modern);
    const Description terrain = fromJson(referenceText);
    const std::string written = toJson(terrain);
    if (written != expected) {
        fail(name + ", terrain (round trip): " + textDifference(written, expected));
    }

    // c. the collider on the grid of tools/golden.html (the golden world is 1800 x 600)
    const Collider collider(terrain);
    const Json& goldenRows = golden.at("collision").at("rows");
    std::string cells;
    size_t row = 0;
    bool reported = false;
    for (int y = 4; y < 600; y += 8, row++) {
        std::string line;
        for (int x = 4; x < 1800; x += 8) {
            line += collider.solid(x, y) ? '1' : '0';
        }
        const std::string want = row < goldenRows.size() ? goldenRows[row].get<std::string>() : std::string();
        if (line != want && !reported) {
            reported = true;
            size_t column = 0;
            while (column < line.size() && column < want.size() && line[column] == want[column]) {
                column++;
            }
            fail(name + ", collision: row " + std::to_string(row) + ", column " + std::to_string(column) +
                 " (x " + std::to_string(4 + 8 * column) + ", y " + std::to_string(y) + "): got " +
                 (column < line.size() ? line.substr(column, 1) : "nothing") + ", reference " +
                 (column < want.size() ? want.substr(column, 1) : "nothing"));
        }
        cells += line;
    }
    if (row != goldenRows.size() && !reported) {
        fail(name + ", collision: " + std::to_string(row) + " rows, reference " +
             std::to_string(goldenRows.size()));
    }
    if (fnv1aHex(cells) != hashes.at("collision").get<std::string>()) {
        fail(name + ", collision: hash " + fnv1aHex(cells) + ", reference " +
             hashes.at("collision").get<std::string>());
    }

    // d. the draw order of the scene
    const scene::Scene S = scene::build(terrain);
    const std::string summary = sceneSummary(S);
    if (fnv1aHex(summary) != hashes.at("scene").get<std::string>()) {
        const auto difference = firstDifference(Json::parse(summary), golden.at("scene"), "scene");
        fail(name + ", scene: hash " + fnv1aHex(summary) + ", reference " +
             hashes.at("scene").get<std::string>() + "; " +
             difference.value_or("same values: the number formatting differs"));
    }

    std::cout << (failures == before ? "ok    " : "FAIL  ") << name << ": terrain " << fnv1aHex(referenceText)
              << ", round trip " << fnv1aHex(written) << " (" << written.size() << " characters), collision "
              << fnv1aHex(cells) << ", scene " << fnv1aHex(summary) << " (" << S.prisms.size()
              << " prisms)\n";
}

// ---------------------------------------------------------------- the reader on unusual input
// The message of the std::runtime_error fromJson throws for `text`; empty when it does not throw.
std::string errorOf(const std::string& text) {
    try {
        fromJson(text);
    } catch (const std::runtime_error& error) {
        return error.what();
    }
    return {};
}
void expectError(const std::string& what, const std::string& text, const std::string& mention) {
    const std::string message = errorOf(text);
    if (message.empty()) {
        fail("reader, " + what + ": accepted");
    } else if (message.find(mention) == std::string::npos) {
        fail("reader, " + what + ": the message does not mention " + mention + ": " + message);
    }
}
void checkReader(const std::string& directory, const std::string& name) {
    Json terrain = Json::parse(readFile(directory + "/" + name + ".json")).at("terrain");
    terrain.erase("layers");
    terrain.erase("sprites");
    const std::string text = stringify(terrain);
    const int before = failures;

    // JSONC: comments anywhere between the tokens
    std::string commented = "// Rock terrain (JSONC)\n" + text;
    commented.insert(commented.find('{') + 1, " /* the format tag */ ");
    commented.insert(commented.find("\"world\""), "\n  // world bounds\n  ");
    try {
        if (toJson(fromJson(commented)) != text) {
            fail("reader, comments: the description differs");
        }
    } catch (const std::exception& error) {
        fail(std::string("reader, comments: ") + error.what());
    }

    // unknown members are ignored
    Json extended = terrain;
    extended["future"] = {{"anything", {1, 2, 3}}};
    extended["parts"]["plates"][0]["colour"] = "red";
    extended["parts"]["body"]["holes"][0]["note"] = nullptr;
    try {
        if (toJson(fromJson(stringify(extended))) != text) {
            fail("reader, unknown members: the description differs");
        }
    } catch (const std::exception& error) {
        fail(std::string("reader, unknown members: ") + error.what());
    }

    // names are quoted as JSON.stringify quotes them (a parameter may have any name)
    Json renamed = terrain;
    renamed["source"]["params"]["odd \"name\"\n\x01\\"] = 0.5;
    const std::string quoted = R"("odd \"name\"\n\u0001\\":0.5)";
    try {
        const std::string again = toJson(fromJson(stringify(renamed)));
        if (again.find(quoted) == std::string::npos || again != stringify(renamed)) {
            fail("reader, quoted names: " + quoted + " is not written back");
        }
    } catch (const std::exception& error) {
        fail(std::string("reader, quoted names: ") + error.what());
    }

    // malformed input: a std::runtime_error that says what is wrong and where
    const auto changed = [&](const std::function<void(Json&)>& change) {
        Json copy = terrain;
        change(copy);
        return stringify(copy);
    };
    expectError("truncated text", text.substr(0, text.size() / 2), "not valid JSON");
    expectError("not an object", "[1, 2, 3]", "expected an object");
    expectError("another format", changed([](Json& t) { t["format"] = "rockgen-layout"; }), "rockgen-layout");
    expectError("another version", changed([](Json& t) { t["version"] = 2; }), "version 2");
    expectError("no format", changed([](Json& t) { t.erase("format"); }), "format");
    expectError("no collision", changed([](Json& t) { t.erase("collision"); }), "collision");
    expectError("no body rings", changed([](Json& t) { t["parts"]["body"].erase("rings"); }),
                "parts.body.rings");
    expectError("text in a ring", changed([](Json& t) { t["parts"]["plates"][3]["ring"][1] = "x"; }),
                "parts.plates[3].ring[1]");
    expectError("odd ring", changed([](Json& t) { t["collision"]["rings"][0].erase(0); }),
                "collision.rings[0]");
    expectError("unknown plate kind", changed([](Json& t) { t["parts"]["plates"][2]["kind"] = "roof"; }),
                "parts.plates[2].kind");
    expectError("short normal", changed([](Json& t) { t["parts"]["plates"][1]["normal"].erase(2); }),
                "parts.plates[1].normal");
    expectError("parameter that is no number", changed([](Json& t) { t["source"]["params"]["hang"] = true; }),
                "source.params.hang");

    std::cout << (failures == before ? "ok    " : "FAIL  ")
              << "reader: comments, unknown members, malformed input\n";
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "usage: terrain_description_tests <golden dir> [--scene <case> [option=value ...]]\n";
        return 2;
    }
    const std::string directory = argv[1];
    try {
        if (argc >= 4 && std::string(argv[2]) == "--scene") {
            const Json golden = Json::parse(readFile(directory + "/" + argv[3] + ".json"));
            const Description terrain = fromJson(stringify(golden.at("terrain")));
            std::cout << sceneJson(scene::build(terrain, sceneOptions(argc - 4, argv + 4))) << '\n';
            return 0;
        }
        const Json index = Json::parse(readFile(directory + "/index.json"));
        std::string first;
        for (const Json& entry : index.at("cases")) {
            const std::string name = entry.at("case").get<std::string>();
            if (first.empty()) {
                first = name;
            }
            checkCase(directory, name);
        }
        if (first.empty()) {
            fail("index.json lists no case");
        } else {
            checkReader(directory, first);
        }
    } catch (const std::exception& error) {
        std::cerr << "FAIL " << error.what() << '\n';
        return 1;
    }
    if (failures) {
        std::cerr << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "terrain description: all checks passed\n";
    return 0;
}
