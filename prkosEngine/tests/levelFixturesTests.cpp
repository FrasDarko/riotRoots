// Lamps cast into rooms as a level keeps them (lightFixturesV1), as light and as looks: written and read back
// alike, refused when something in them is impossible, dark without power, and lit by numbers of their own.
#include "prkos/level/builtGround.hpp"
#include "prkos/level/levelBuildings.hpp"
#include "prkos/level/levelFixtures.hpp"
#include "prkos/procgen/buildings/extrusion.hpp"
#include "prkos/render/buildingVertices.hpp"
#include "prkos/runtime/levelLamps.hpp"
#include "testing/require.hpp"

#include <algorithm>
#include <cstdio>
#include <functional>
#include <nlohmann/json.hpp>
#include <set>
#include <stdexcept>
#include <string>

namespace {
using namespace prkos;
using nlohmann::json;
using testing::require;

LevelDocument lampLit() {
    LevelDocument document;
    document.buildingRooms = {{.id = u"room-1", .bounds = {0, 9, -6.5, 0}}};
    lightFixtures::Lamp lamp{.id = u"lamp-1", .room = u"room-1", .seed = 4294967295u};
    lamp.mounts = {{u"m1", lightFixtures::Side::Left, .45}, {u"m2", lightFixtures::Side::Ceiling, .5}};
    lamp.balloons = {{u"b1", {{.id = u"c1"}, {.id = u"c2", .mount = Id(u"m1"), .moveM = {.25, -.125}}}},
                     {u"b2", {{.id = u"c3"}}}};
    lamp.shape.gravity = 31;
    lamp.metal = {.colour = {1, 171, 254}, .metallic = .5, .roughness = .25};
    lamp.glass = {.colour = {200, 0, 17}, .roughness = .1, .fresnel = .4};
    lamp.light = {.on = true, .power = .5, .colour = {255, 128, 0}, .strength = 2};
    lamp.supply = u"m2";
    document.fixtures = {lamp};
    return document;
}
bool refused(const json& file) {
    try {
        LevelDocument::parse(file.dump());
        return false;
    } catch (const std::invalid_argument&) {
        return true;
    } catch (const json::exception&) {
        return true;
    }
}

void files() {
    const auto document = lampLit();
    const auto text = document.serialize();
    const auto back = LevelDocument::parse(text);
    require(back.fixtures == document.fixtures, "a lamp is read as it was written");
    require(back.serialize() == text, "and written the same again");
    require(LevelDocument{}.serialize().find("lightFixtures") == std::string::npos,
            "a level without lamps says nothing of them");
    require(LevelDocument::parse(LevelDocument{}.serialize()).fixtures.empty(), "and has none");

    // What a later version writes beside them is kept.
    auto later = json::parse(text);
    later["lightFixturesV1"]["cables"] = {{"from", "lamp-1"}};
    const auto kept = json::parse(LevelDocument::parse(later.dump()).serialize());
    require(kept["lightFixturesV1"]["cables"] == later["lightFixturesV1"]["cables"],
            "what it does not know is kept");

    // A short record takes the usual values.
    auto brief = json::parse(text);
    auto& lamp = brief["lightFixturesV1"]["lamps"][0];
    for (const auto* part : {"glassM", "beforeWallM", "shape", "metal", "glass"}) {
        lamp.erase(part);
    }
    lamp["light"] = {{"on", false}};
    const auto usual = LevelDocument::parse(brief.dump()).fixtures.at(0);
    require(usual.metal == lightFixtures::MetalLook{} && usual.glass == lightFixtures::GlassLook{} &&
                usual.shape == lightFixtures::Shape{} && usual.glassM == lightFixtures::Lamp{}.glassM &&
                !usual.light.on && usual.light.power == lightFixtures::LampLight{}.power,
            "what a record leaves out is as usual");

    const std::vector<std::pair<const char*, std::function<void(json&)>>> wrong{
        {"another kind", [](json& l) { l["type"] = "chandelier"; }},
        {"a generator of the future", [](json& l) { l["generator"] = 2; }},
        {"a seed below zero", [](json& l) { l["seed"] = -1; }},
        {"a seed that is no whole number", [](json& l) { l["seed"] = .5; }},
        {"an unknown side", [](json& l) { l["mounts"][0]["side"] = "roof"; }},
        {"a place past the corner", [](json& l) { l["mounts"][0]["at"] = 1.5; }},
        {"no mounts", [](json& l) { l["mounts"] = json::array(); }},
        {"no balloons", [](json& l) { l["balloons"] = json::array(); }},
        {"a mount that is not there", [](json& l) { l["balloons"][0]["contacts"][0]["mount"] = "m9"; }},
        {"a supply that is not there", [](json& l) { l["supply"] = "m9"; }},
        {"no supply", [](json& l) { l.erase("supply"); }},
        {"a colour in words", [](json& l) { l["metal"]["colour"] = "bronze"; }},
        {"a colour too long", [](json& l) { l["metal"]["colour"] = "#1234567"; }},
        {"too much power", [](json& l) { l["light"]["power"] = 2; }},
        {"a room's name", [](json& l) { l["id"] = "room-1"; }}};
    for (const auto& [what, change] : wrong) {
        auto file = json::parse(text);
        change(file["lightFixturesV1"]["lamps"][0]);
        require(refused(file), std::string("refused: ") + what);
    }
    auto named = document;
    require(named.allocateId("lamp") != u"lamp-1", "a new name is not a lamp's");
}

void light() {
    auto document = lampLit();
    auto built = castBuildings(document, nullptr);
    const BuiltGround before({}, built);
    const auto cast = hangFixtures(document, built);
    require(cast.size() == 1 && cast[0].problems.empty() && built[0].fittings.size() == 1,
            "it hangs in its room");
    require(BuiltGround({}, built).walks == before.walks, "and nobody walks on it or into it");
    const auto lights = fixtureLights(document.fixtures, document.perspective, cast);
    require(!lights.empty(), "it gives light");
    std::set<Id> names;
    for (const auto& light : lights) {
        require(light.strength > 0 && light.reachM > 0 &&
                    light.colour == lightFixtures::linear({255, 128, 0}),
                "in its colour");
        require(light.depthM > 0 && light.fogShare == 0,
                "from behind the characters, and not in the fog before them");
        require(names.insert(light.id).second, "each under a name of its own");
    }
    const auto lamps = paint::fixtureLamps(document.fixtures, document.perspective, cast);
    require(lamps.size() == lights.size() && !lamps[0].seen && lamps[0].bodyM > 0,
            "drawn by its glass, and as large as it");

    // Half as strong, twice as strong, off.
    const auto strength = [&](double power, double times, bool on) {
        document.fixtures[0].light.power = power;
        document.fixtures[0].light.strength = times;
        document.fixtures[0].light.on = on;
        const auto made = fixtureLights(document.fixtures, document.perspective, cast);
        return made.empty() ? 0. : made[0].strength;
    };
    require(std::abs(strength(1, 1, true) - 2 * strength(.5, 1, true)) < 1e-9, "as strong as its power");
    require(std::abs(strength(.5, 2, true) - strength(1, 1, true)) < 1e-9, "and as its strength");
    require(strength(0, 1, true) == 0 && strength(1, 1, false) == 0, "without power or off it gives none");
    document.fixtures[0].light = {.on = false, .power = 1, .colour = {255, 255, 255}, .strength = 1};
    const auto dark = paint::fixtureLooks(document.fixtures);
    require(dark->at(0).burning == 0 && dark->at(0).fresnel > 0, "its glass is dark and keeps its edge");
    auto dimmed = built;
    require(hangFixtures(document, dimmed, cast)[0].surfaces == cast[0].surfaces,
            "and nothing is cast anew for it");
    require(!paint::fixtureLooks({}), "no lamps, no looks");

    // The triangles say which lamp they are of and of what.
    const auto mesh = buildings::extrude(built, document.buildingStyle, document.perspective);
    const auto vertices = paint::buildingVertices(mesh);
    for (std::size_t k = 0; k < vertices.size(); ++k) {
        const bool lamp = mesh.vertices[k].stuff != buildings::Stuff::Cast;
        require((vertices[k].normal[3] == 0) == lamp, "a lamp's corners are marked, and no others");
        require(!lamp || ((vertices[k].settled[1] & 1) == 1) ==
                             (mesh.vertices[k].stuff == buildings::Stuff::Glass),
                "and glass is told from metal");
    }
}
} // namespace

int main(int argc, char** argv) {
    const std::string part = argc > 1 ? argv[1] : "";
    try {
        if (part == "files") {
            files();
        } else if (part == "light") {
            light();
        } else {
            std::fputs("Usage: level_fixtures_tests files|light\n", stderr);
            return 2;
        }
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
