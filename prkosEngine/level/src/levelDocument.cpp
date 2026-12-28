#include "prkos/level/levelDocument.hpp"
#include "fixturesJson.hpp"
#include "grassJson.hpp"
#include "prkos/procgen/interiors/lightPlan.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <limits>
#include <nlohmann/json.hpp>
#include <stdexcept>

namespace prkos {
namespace {
using Json = nlohmann::json;
void ensure(bool test, std::string message) {
    if (!test) {
        throw std::invalid_argument(std::move(message));
    }
}
Id owner(const Json& object) {
    return idFromText(object.at("id").get<std::string>());
}
std::uint32_t seedValue(const Json& value) {
    ensure(value.is_number_unsigned() && value.get<std::uint64_t>() <= UINT32_MAX,
           "Seed must be an unsigned 32-bit integer");
    return value.get<std::uint32_t>();
}
WorldPoint point(const Json& value) {
    return {value.at("x").get<double>(), value.at("y").get<double>()};
}
Bounds bounds(const Json& value) {
    return {value.at("left"), value.at("right"), value.at("top"), value.at("bottom")};
}
const Json& array(const Json& object, const char* name) {
    static const Json empty = Json::array();
    if (!object.contains(name)) {
        return empty;
    }
    const auto& result = object.at(name);
    ensure(result.is_array(), std::string(name) + " must be an array");
    return result;
}
void collectOwners(const Json& object, std::set<Id>& ids) {
    if (object.is_object() && object.contains("id") && object.at("id").is_string()) {
        ids.insert(owner(object));
    }
    if (object.is_structured()) {
        for (const auto& value : object) {
            collectOwners(value, ids);
        }
    }
}
Json parseObject(std::string_view text) {
    // Reject ambiguous input before the JSON DOM can replace an earlier property with the same name.
    std::vector<std::set<std::string>> keys;
    return Json::parse(text, [&](int, Json::parse_event_t event, Json& value) {
        if (event == Json::parse_event_t::object_start) {
            keys.emplace_back();
        } else if (event == Json::parse_event_t::key) {
            ensure(keys.back().insert(value.get<std::string>()).second, "Duplicate JSON property");
        } else if (event == Json::parse_event_t::object_end) {
            keys.pop_back();
        }
        return true;
    });
}
// ---- look block of a terrain: {"version": 2, "palette": preset name, "colours": {role: "#RRGGBB"},
// <every parameter of terrainLookControls>: number}. A terrain with the Legacy look has none (TerrainLook);
// a parameter the block lacks has its default, a block of the version 1 is the Legacy look.
std::optional<terrain::Rgb8> colourFromJson(const Json& value) {
    ensure(value.is_string(), "A terrain colour must be text like #AD703B");
    const std::string text = value.get<std::string>();
    ensure(text.size() == 7 && text[0] == '#', "A terrain colour must be text like #AD703B");
    const auto digit = [&](char c) {
        ensure(std::isxdigit(static_cast<unsigned char>(c)) != 0,
               "A terrain colour must be text like #AD703B");
        return c <= '9' ? c - '0' : (c | 0x20) - 'a' + 10;
    };
    const auto byte = [&](size_t at) {
        return static_cast<std::uint8_t>(digit(text[at]) * 16 + digit(text[at + 1]));
    };
    return terrain::Rgb8{byte(1), byte(3), byte(5)};
}
TerrainLook lookFromJson(const Json& value) {
    ensure(value.is_object(), "The terrain look must be an object");
    TerrainLook look;
    const Json& version = value.at("version");
    ensure(version.is_number_integer(), "The terrain look version must be an integer");
    if (version == terrain::legacyVisualVersion) {
        return look;
    }
    ensure(version == terrain::ochreVisualVersion, "Unsupported terrain look version");
    look.params = terrain::VisualParamsV2{};
    const std::string palette = value.at("palette").get<std::string>();
    const auto preset = terrain::paletteIndex(palette);
    ensure(preset.has_value(), "Unknown terrain palette " + palette);
    look.params.paletteId = *preset;
    for (const LookControl& control : terrainLookControls) {
        if (const auto number = value.find(std::string(control.name)); number != value.end()) {
            ensure(number->is_number(),
                   "Terrain look parameter " + std::string(control.name) + " must be a number");
            look.params.*control.field = number->get<double>();
        }
    }
    if (value.contains("colours")) {
        ensure(value.at("colours").is_object(), "The terrain colours must be an object");
        for (const auto& [name, colour] : value.at("colours").items()) {
            const auto role = terrain::roleByName(name);
            ensure(role.has_value(), "Unknown terrain colour role " + name);
            look.colours[static_cast<size_t>(*role)] = colourFromJson(colour);
        }
    }
    return look;
}
Json lookToJson(const TerrainLook& look) {
    Json out{
        {"version", look.params.visualVersion},
        {"palette", std::string(terrain::PALETTES[look.params.paletteId % terrain::PALETTES.size()].name)}};
    for (const LookControl& control : terrainLookControls) {
        out[std::string(control.name)] = look.params.*control.field;
    }
    Json colours = Json::object();
    for (size_t role = 0; role < terrain::paletteRoleCount; role++) {
        if (const auto& colour = look.colours[role]) {
            char text[8];
            std::snprintf(text, sizeof text, "#%02X%02X%02X", colour->r, colour->g, colour->b);
            colours[std::string(terrain::roleName(static_cast<terrain::PaletteRole>(role)))] = text;
        }
    }
    if (!colours.empty()) {
        out["colours"] = std::move(colours);
    }
    return out;
}
// ---- terrain block: {"seed", "groundY", "curves": [{"id", "points": [{"x", "y"}, ...], "parameters":
// {name: value}}], "parameters": {name: value}, "look": {...}}, metres; a curve's "parameters"
// (TerrainBrief:: curveParameters) only when it sets any, the look (see above) only when it is not Legacy.
// TerrainBrief::validate checks it.
TerrainBrief terrainFromJson(const Json& value) {
    ensure(value.is_object(), "The terrain must be an object");
    TerrainBrief brief;
    brief.seed = seedValue(value.at("seed"));
    brief.groundY = value.at("groundY").get<double>();
    for (const auto& item : array(value, "curves")) {
        Path curve{owner(item), {}};
        for (const auto& q : array(item, "points")) {
            curve.points.push_back(point(q));
        }
        if (item.contains("parameters")) {
            ensure(item.at("parameters").is_object(), "The parameters of a terrain curve must be an object");
            for (const auto& [name, number] : item.at("parameters").items()) {
                ensure(number.is_number(), "Terrain curve parameter " + name + " must be a number");
                brief.curveParameters[curve.id][name] = number.get<double>();
            }
        }
        brief.curves.push_back(std::move(curve));
    }
    if (value.contains("parameters")) {
        ensure(value.at("parameters").is_object(), "Terrain parameters must be an object");
        for (const auto& [name, number] : value.at("parameters").items()) {
            ensure(number.is_number(), "Terrain parameter " + name + " must be a number");
            brief.parameters[name] = number.get<double>();
        }
    }
    if (value.contains("look")) {
        brief.look = lookFromJson(value.at("look"));
    }
    return brief;
}
Json terrainToJson(const TerrainBrief& brief) {
    Json curves = Json::array();
    for (const auto& curve : brief.curves) {
        Json points = Json::array();
        for (const auto& p : curve.points) {
            points.push_back({{"x", p.x}, {"y", p.y}});
        }
        Json item{{"id", idText(curve.id)}, {"points", std::move(points)}};
        if (const auto own = brief.curveParameters.find(curve.id);
            own != brief.curveParameters.end() && !own->second.empty()) {
            Json parameters = Json::object();
            for (const auto& [name, value] : own->second) {
                parameters[name] = value;
            }
            item["parameters"] = std::move(parameters);
        }
        curves.push_back(std::move(item));
    }
    Json parameters = Json::object();
    for (const auto& [name, value] : brief.parameters) {
        parameters[name] = value;
    }
    Json out{{"seed", brief.seed},
             {"groundY", brief.groundY},
             {"curves", std::move(curves)},
             {"parameters", std::move(parameters)}};
    if (brief.look.isOchre()) {
        out["look"] = lookToJson(brief.look);
    }
    return out;
}
/// The terrain of a file older than its `terrain` block: its walks of the retired rock generator (the paths
/// marked geological, and the unmarked ones where the file's default was geological) as curves, the ground
/// line a little below the lowest of them. Empty when there are none or they do not make a valid brief.
std::optional<TerrainBrief> terrainFromRetiredWalks(const Json& raw) {
    const auto generation = raw.value("generation", Json::object());
    const std::string unmarked = generation.contains("geology") ? "geological" : "";
    TerrainBrief brief;
    double bottom = -INFINITY;
    // The generator's walkable top (its cap plates) lies about a quarter of a metre above a curve;
    // the curves go down by that much so the rock's top stays where the old walks were.
    constexpr double capAboveCurveM = 0.25;
    for (const auto& item : array(raw, "paths")) {
        if (item.value("surfaceGenerator", unmarked) != "geological") {
            continue;
        }
        Path curve{owner(item), {}};
        for (const auto& q : array(item, "points")) {
            const auto p = point(q);
            bottom = std::max(bottom, p.y);
            curve.points.push_back({p.x, p.y + capAboveCurveM});
        }
        brief.curves.push_back(std::move(curve));
    }
    if (brief.curves.empty()) {
        return std::nullopt;
    }
    brief.seed = seedValue(generation.at("seed"));
    brief.groundY = std::ceil(bottom + 3);
    try {
        brief.validate();
    } catch (const std::invalid_argument&) {
        return std::nullopt;
    }
    return brief;
}

// Building styles are saved as the values that differ from the defaults.
constexpr std::pair<const char*, double buildings::Style::*> styleFields[] = {
    {"wallM", &buildings::Style::wallM},
    {"partitionM", &buildings::Style::partitionM},
    {"rounding", &buildings::Style::rounding},
    {"maxRadiusM", &buildings::Style::maxRadiusM},
    {"swell", &buildings::Style::swell},
    {"maxSwellM", &buildings::Style::maxSwellM},
    {"cellDefinition", &buildings::Style::cellDefinition},
    {"jointPinch", &buildings::Style::jointPinch},
    {"asymmetry", &buildings::Style::asymmetry},
    {"cornerThickening", &buildings::Style::cornerThickening},
    {"coveM", &buildings::Style::coveM},
    {"vault", &buildings::Style::vault},
    {"passageHeightM", &buildings::Style::passageHeightM},
    {"passageWidthM", &buildings::Style::passageWidthM},
    {"openingRadiusM", &buildings::Style::openingRadiusM},
    {"depthM", &buildings::Style::depthM},
    {"bevelM", &buildings::Style::bevelM},
    {"rearCoveM", &buildings::Style::rearCoveM},
    {"jambM", &buildings::Style::jambM},
    {"ribM", &buildings::Style::ribM},
    {"contactM", &buildings::Style::contactM}};
constexpr std::pair<const char*, bool buildings::Style::*> styleSwitches[] = {
    {"autoPassages", &buildings::Style::autoPassages},
    {"autoHatches", &buildings::Style::autoHatches},
    {"autoEntrances", &buildings::Style::autoEntrances},
    {"rounded", &buildings::Style::rounded}};
constexpr std::pair<buildings::OpeningKind, const char*> openingKinds[] = {
    {buildings::OpeningKind::Passage, "passage"},
    {buildings::OpeningKind::Hatch, "hatch"},
    {buildings::OpeningKind::Entrance, "entrance"}};
constexpr std::pair<buildings::Wall, const char*> openingWalls[] = {{buildings::Wall::Left, "left"},
                                                                    {buildings::Wall::Right, "right"},
                                                                    {buildings::Wall::Roof, "roof"},
                                                                    {buildings::Wall::Floor, "floor"}};
// Tunnels are saved as their points and the settings that differ from the defaults.
constexpr std::pair<const char*, double buildings::Tunnel::*> tunnelFields[] = {
    {"clearWidthM", &buildings::Tunnel::clearWidthM},
    {"wallM", &buildings::Tunnel::wallM},
    {"depthM", &buildings::Tunnel::depthM},
    {"cornerRadiusM", &buildings::Tunnel::cornerRadiusM},
    {"junctionRadiusM", &buildings::Tunnel::junctionRadiusM}};
constexpr std::pair<const char*, bool buildings::Tunnel::*> tunnelSwitches[] = {
    {"autoConnect", &buildings::Tunnel::autoConnect},
    {"terrainMasking", &buildings::Tunnel::terrainMasking},
    {"inherit", &buildings::Tunnel::inherit}};
// Platforms likewise: their points and the settings that differ from the defaults.
constexpr std::pair<const char*, double buildings::Platform::*> platformFields[] = {
    {"thicknessM", &buildings::Platform::thicknessM},
    {"endRoundingM", &buildings::Platform::endRoundingM},
    {"jointRadiusM", &buildings::Platform::jointRadiusM},
    {"depthM", &buildings::Platform::depthM},
    {"ribM", &buildings::Platform::ribM}};
template <class Value, size_t N>
const char* nameOf(const std::pair<Value, const char*> (&names)[N], Value value) {
    return std::ranges::find(names, value, &std::pair<Value, const char*>::first)->second;
}
template <class Value, size_t N>
Value valueOf(const std::pair<Value, const char*> (&names)[N], const Json& name, const char* what) {
    ensure(name.is_string(), std::string("A building opening's ") + what + " must be a string");
    const auto it = std::ranges::find(names, name.get<std::string>(),
                                      [](const auto& n) { return std::string(n.second); });
    ensure(it != std::end(names), std::string("Unknown building opening ") + what);
    return it->first;
}
// An opening saves its place and what the designer decided there: closed, where it starts, how long
// it is.
Json openingJson(const buildings::Opening& opening) {
    Json record{{"kind", nameOf(openingKinds, opening.kind)}, {"room", idText(opening.room)}};
    if (!opening.other.empty()) {
        record["other"] = idText(opening.other);
    }
    if (opening.kind == buildings::OpeningKind::Entrance) {
        record["wall"] = nameOf(openingWalls, opening.wall);
    }
    if (opening.closed) {
        record["closed"] = true;
    }
    if (opening.at) {
        record["at"] = *opening.at;
    }
    if (opening.size) {
        record["size"] = *opening.size;
    }
    return record;
}
buildings::Opening openingFrom(const Json& record) {
    ensure(record.is_object(), "Expected a building opening object");
    buildings::Opening opening;
    opening.kind = valueOf(openingKinds, record.at("kind"), "kind");
    opening.room = idFromText(record.at("room").get<std::string>());
    if (record.contains("other")) {
        opening.other = idFromText(record.at("other").get<std::string>());
    }
    if (record.contains("wall")) {
        opening.wall = valueOf(openingWalls, record.at("wall"), "wall");
    }
    if (record.contains("closed")) {
        ensure(record.at("closed").is_boolean(), "A building opening's closed must be true or false");
        opening.closed = record.at("closed").get<bool>();
    }
    for (const auto& [name, field] :
         {std::pair{"at", &buildings::Opening::at}, std::pair{"size", &buildings::Opening::size}}) {
        if (record.contains(name)) {
            ensure(record.at(name).is_number(),
                   std::string("A building opening's ") + name + " must be a number");
            opening.*field = record.at(name).get<double>();
        }
    }
    return opening;
}
// Windows are saved as their rectangle, their kind and the numbers that differ from that kind's own.
constexpr std::pair<buildings::WindowKind, const char*> windowKinds[] = {
    {buildings::WindowKind::Plain, "plain"},
    {buildings::WindowKind::Mosaic, "mosaic"},
    {buildings::WindowKind::Honeycomb, "honeycomb"},
    {buildings::WindowKind::BranchNetwork, "branches"},
    {buildings::WindowKind::LongSpan, "longSpan"},
    {buildings::WindowKind::Clerestory, "clerestory"},
    {buildings::WindowKind::Vent, "vent"}};
constexpr std::pair<const char*, double buildings::Window::*> windowFields[] = {
    {"radiusM", &buildings::Window::radiusM}, {"variety", &buildings::Window::variety},
    {"organic", &buildings::Window::organic}, {"gapM", &buildings::Window::gapM},
    {"frameM", &buildings::Window::frameM},   {"ribM", &buildings::Window::ribM}};
Json buildingWindowsJson(const std::vector<buildings::Window>& windows) {
    auto list = Json::array();
    for (const auto& window : windows) {
        const auto& b = window.bounds;
        Json record{{"left", b.left}, {"right", b.right}, {"top", b.top}, {"bottom", b.bottom}};
        for (const auto& [kind, name] : windowKinds) {
            if (kind == window.kind) {
                record["kind"] = name;
            }
        }
        if (window.roof) {
            record["roof"] = true;
        }
        if (window.glazed) {
            record["glazed"] = true;
        }
        const auto usual = buildings::windowOf(window.kind, b, window.roof);
        for (const auto& [name, field] : windowFields) {
            if (window.*field != usual.*field) {
                record[name] = window.*field;
            }
        }
        if (window.cells != usual.cells) {
            record["cells"] = window.cells;
        }
        if (window.seed != usual.seed) {
            record["seed"] = window.seed;
        }
        list.push_back(std::move(record));
    }
    return list;
}
std::vector<buildings::Window> buildingWindowsFrom(const Json& owner) {
    std::vector<buildings::Window> windows;
    if (!owner.contains("windows")) {
        return windows;
    }
    for (const auto& record : array(owner, "windows")) {
        ensure(record.is_object(), "Expected a window object");
        auto kind = buildings::WindowKind::Plain;
        if (record.contains("kind")) {
            ensure(record.at("kind").is_string(), "A window's kind must be a name");
            const auto name = record.at("kind").get<std::string>();
            const auto known =
                std::ranges::find_if(windowKinds, [&](const auto& k) { return name == k.second; });
            ensure(known != std::end(windowKinds), "Unknown kind of window");
            kind = known->first;
        }
        bool roof = false;
        if (record.contains("roof")) {
            ensure(record.at("roof").is_boolean(), "Whether a window is in the roof must be true or false");
            roof = record.at("roof").get<bool>();
        }
        auto window = buildings::windowOf(kind, bounds(record), roof);
        if (record.contains("glazed")) {
            ensure(record.at("glazed").is_boolean(), "Whether a window has glass must be true or false");
            window.glazed = record.at("glazed").get<bool>();
        }
        for (const auto& [name, field] : windowFields) {
            if (record.contains(name)) {
                ensure(record.at(name).is_number(), std::string("A window's ") + name + " must be a number");
                window.*field = record.at(name).get<double>();
            }
        }
        if (record.contains("cells")) {
            ensure(record.at("cells").is_number_integer(), "A window's cells must be a whole number");
            window.cells = record.at("cells").get<int>();
        }
        if (record.contains("seed")) {
            window.seed = seedValue(record.at("seed"));
        }
        windows.push_back(window);
    }
    return windows;
}
Json buildingTunnelJson(const buildings::Tunnel& tunnel) {
    Json record{{"id", idText(tunnel.id)}};
    auto points = Json::array();
    for (const auto& p : tunnel.points) {
        Json point{{"x", p.at.x}, {"y", p.at.y}};
        if (p.widthM) {
            point["widthM"] = *p.widthM;
        }
        points.push_back(std::move(point));
    }
    record["points"] = std::move(points);
    if (tunnel.line == buildings::TunnelLine::Centre) {
        record["line"] = "centre";
    }
    const buildings::Tunnel defaults;
    for (const auto& [name, field] : tunnelFields) {
        if (tunnel.*field != defaults.*field) {
            record[name] = tunnel.*field;
        }
    }
    for (const auto& [name, field] : tunnelSwitches) {
        if (tunnel.*field != defaults.*field) {
            record[name] = tunnel.*field;
        }
    }
    if (!tunnel.windows.empty()) {
        record["windows"] = buildingWindowsJson(tunnel.windows);
    }
    if (tunnel.inhabitants) {
        record["inhabitants"] = *tunnel.inhabitants;
    }
    return record;
}
/// @return How many live in a room or a tunnel, if the level says so.
std::optional<int> inhabitantsFrom(const Json& record) {
    if (!record.contains("inhabitants")) {
        return std::nullopt;
    }
    const auto& number = record.at("inhabitants");
    ensure(number.is_number_unsigned() && number <= buildings::mostInhabitants,
           "The inhabitants must be a whole number from 0 to 1000");
    return number.get<int>();
}
buildings::Tunnel buildingTunnelFrom(const Json& record) {
    ensure(record.is_object(), "Expected a building tunnel object");
    buildings::Tunnel tunnel;
    tunnel.id = owner(record);
    for (const auto& item : array(record, "points")) {
        ensure(item.is_object() && item.contains("x") && item.contains("y") && item.at("x").is_number() &&
                   item.at("y").is_number(),
               "A tunnel point must have a numeric x and y");
        buildings::TunnelPoint point{{item.at("x").get<double>(), item.at("y").get<double>()}};
        if (item.contains("widthM")) {
            ensure(item.at("widthM").is_number(), "A tunnel point's width must be a number");
            point.widthM = item.at("widthM").get<double>();
        }
        tunnel.points.push_back(point);
    }
    if (record.contains("line")) {
        ensure(record.at("line").is_string(), "A tunnel's line must be a string");
        const auto line = record.at("line").get<std::string>();
        ensure(line == "floor" || line == "centre", "A tunnel's line is floor or centre");
        tunnel.line = line == "centre" ? buildings::TunnelLine::Centre : buildings::TunnelLine::Floor;
    }
    for (const auto& [name, field] : tunnelFields) {
        if (record.contains(name)) {
            ensure(record.at(name).is_number(), std::string("Tunnel ") + name + " must be a number");
            tunnel.*field = record.at(name).get<double>();
        }
    }
    for (const auto& [name, field] : tunnelSwitches) {
        if (record.contains(name)) {
            ensure(record.at(name).is_boolean(), std::string("Tunnel ") + name + " must be true or false");
            tunnel.*field = record.at(name).get<bool>();
        }
    }
    tunnel.windows = buildingWindowsFrom(record);
    tunnel.inhabitants = inhabitantsFrom(record);
    return tunnel;
}
Json buildingPlatformJson(const buildings::Platform& platform) {
    Json record{{"id", idText(platform.id)}};
    auto points = Json::array();
    for (const auto& p : platform.points) {
        points.push_back({{"x", p.x}, {"y", p.y}});
    }
    record["points"] = std::move(points);
    const buildings::Platform defaults;
    for (const auto& [name, field] : platformFields) {
        if (platform.*field != defaults.*field) {
            record[name] = platform.*field;
        }
    }
    if (platform.supports == buildings::SupportMode::None) {
        record["supports"] = "none";
    } else if (platform.supports == buildings::SupportMode::Indoors) {
        record["supports"] = "indoors";
    }
    if (platform.inherit != defaults.inherit) {
        record["inherit"] = platform.inherit;
    }
    if (platform.terrainMasking != defaults.terrainMasking) {
        record["terrainMasking"] = platform.terrainMasking;
    }
    return record;
}
buildings::Platform buildingPlatformFrom(const Json& record) {
    ensure(record.is_object(), "Expected a building platform object");
    buildings::Platform platform;
    platform.id = owner(record);
    for (const auto& item : array(record, "points")) {
        ensure(item.is_object() && item.contains("x") && item.contains("y") && item.at("x").is_number() &&
                   item.at("y").is_number(),
               "A platform point must have a numeric x and y");
        platform.points.push_back({item.at("x").get<double>(), item.at("y").get<double>()});
    }
    for (const auto& [name, field] : platformFields) {
        if (record.contains(name)) {
            ensure(record.at(name).is_number(), std::string("Platform ") + name + " must be a number");
            platform.*field = record.at(name).get<double>();
        }
    }
    if (record.contains("supports")) {
        ensure(record.at("supports").is_string(), "A platform's supports must be a string");
        const auto mode = record.at("supports").get<std::string>();
        ensure(mode == "auto" || mode == "none" || mode == "indoors",
               "A platform's supports are auto, indoors or none");
        platform.supports = mode == "none"      ? buildings::SupportMode::None
                            : mode == "indoors" ? buildings::SupportMode::Indoors
                                                : buildings::SupportMode::Auto;
    }
    if (record.contains("inherit")) {
        ensure(record.at("inherit").is_boolean(), "Platform inherit must be true or false");
        platform.inherit = record.at("inherit").get<bool>();
    }
    if (record.contains("terrainMasking")) {
        ensure(record.at("terrainMasking").is_boolean(), "Platform terrainMasking must be true or false");
        platform.terrainMasking = record.at("terrainMasking").get<bool>();
    }
    return platform;
}
// The numbers of a buildings::Material by their names in the file.
constexpr std::array<std::pair<const char*, double buildings::Material::*>, 9> materialFields{{
    {"patchM", &buildings::Material::patchM},
    {"strength", &buildings::Material::strength},
    {"relief", &buildings::Material::relief},
    {"wear", &buildings::Material::wear},
    {"cellM", &buildings::Material::cellM},
    {"cellReliefM", &buildings::Material::cellReliefM},
    {"crackleM", &buildings::Material::crackleM},
    {"crackleStrength", &buildings::Material::crackleStrength},
    {"crackleCoverage", &buildings::Material::crackleCoverage},
}};
Json buildingMaterialJson(const buildings::Material& material) {
    const buildings::Material defaults;
    Json values = Json::object();
    if (material.palette != defaults.palette) {
        values["palette"] = std::string(buildings::palettes[material.palette].id);
    }
    if (material.seed != defaults.seed) {
        values["seed"] = material.seed;
    }
    for (const auto& [name, field] : materialFields) {
        if (material.*field != defaults.*field) {
            values[name] = material.*field;
        }
    }
    return values;
}
buildings::Material buildingMaterialFrom(const Json& values) {
    ensure(values.is_object(), "The building material must be an object");
    buildings::Material material;
    if (values.contains("palette")) {
        ensure(values.at("palette").is_string(), "The building material's palette must be a name");
        const auto index = buildings::paletteIndex(values.at("palette").get<std::string>());
        ensure(index.has_value(), "Unknown palette of the building material");
        material.palette = *index;
    }
    if (values.contains("seed")) {
        material.seed = seedValue(values.at("seed"));
    }
    for (const auto& [name, field] : materialFields) {
        if (values.contains(name)) {
            ensure(values.at(name).is_number(),
                   std::string("Building material ") + name + " must be a number");
            material.*field = values.at(name).get<double>();
        }
    }
    return material;
}
Json buildingsJson(const std::vector<buildings::Room>& rooms, const buildings::Style& style,
                   const std::vector<buildings::Opening>& openings,
                   const std::vector<buildings::Tunnel>& tunnels,
                   const std::vector<buildings::Platform>& platforms) {
    Json record = Json::object();
    auto list = Json::array();
    for (const auto& room : rooms) {
        const auto& b = room.bounds;
        Json saved{{"id", idText(room.id)},
                   {"left", b.left},
                   {"right", b.right},
                   {"top", b.top},
                   {"bottom", b.bottom}};
        if (!room.windows.empty()) {
            saved["windows"] = buildingWindowsJson(room.windows);
        }
        if (!room.terrainMasking) {
            saved["terrainMasking"] = false;
        }
        if (room.inhabitants) {
            saved["inhabitants"] = *room.inhabitants;
        }
        list.push_back(std::move(saved));
    }
    record["rooms"] = std::move(list);
    const buildings::Style defaults;
    Json values = Json::object();
    for (const auto& [name, field] : styleFields) {
        if (style.*field != defaults.*field) {
            values[name] = style.*field;
        }
    }
    for (const auto& [name, field] : styleSwitches) {
        if (style.*field != defaults.*field) {
            values[name] = style.*field;
        }
    }
    if (style.seed != defaults.seed) {
        values["seed"] = style.seed;
    }
    record["style"] = std::move(values);
    if (!openings.empty()) {
        auto saved = Json::array();
        for (const auto& opening : openings) {
            saved.push_back(openingJson(opening));
        }
        record["openings"] = std::move(saved);
    }
    if (!tunnels.empty()) {
        auto saved = Json::array();
        for (const auto& tunnel : tunnels) {
            saved.push_back(buildingTunnelJson(tunnel));
        }
        record["tunnels"] = std::move(saved);
    }
    if (!platforms.empty()) {
        auto saved = Json::array();
        for (const auto& platform : platforms) {
            saved.push_back(buildingPlatformJson(platform));
        }
        record["platforms"] = std::move(saved);
    }
    return record;
}
void buildingsFrom(const Json& record, std::vector<buildings::Room>& rooms, buildings::Style& style,
                   std::vector<buildings::Opening>& openings, std::vector<buildings::Tunnel>& tunnels,
                   std::vector<buildings::Platform>& platforms) {
    ensure(record.is_object(), "The buildings must be an object");
    for (const auto& item : array(record, "rooms")) {
        ensure(item.is_object(), "Expected a building room object");
        buildings::Room room{owner(item), bounds(item)};
        room.windows = buildingWindowsFrom(item);
        if (item.contains("terrainMasking")) {
            ensure(item.at("terrainMasking").is_boolean(), "A room's terrainMasking must be true or false");
            room.terrainMasking = item.at("terrainMasking").get<bool>();
        }
        room.inhabitants = inhabitantsFrom(item);
        rooms.push_back(std::move(room));
    }
    if (record.contains("style")) {
        const auto& values = record.at("style");
        ensure(values.is_object(), "The building style must be an object");
        for (const auto& [name, field] : styleFields) {
            if (values.contains(name)) {
                ensure(values.at(name).is_number(),
                       std::string("Building style ") + name + " must be a number");
                style.*field = values.at(name).get<double>();
            }
        }
        for (const auto& [name, field] : styleSwitches) {
            if (values.contains(name)) {
                ensure(values.at(name).is_boolean(),
                       std::string("Building style ") + name + " must be true or false");
                style.*field = values.at(name).get<bool>();
            }
        }
        if (values.contains("seed")) {
            style.seed = seedValue(values.at("seed"));
        }
    }
    if (record.contains("openings")) {
        for (const auto& item : array(record, "openings")) {
            openings.push_back(openingFrom(item));
        }
    }
    if (record.contains("tunnels")) {
        for (const auto& item : array(record, "tunnels")) {
            tunnels.push_back(buildingTunnelFrom(item));
        }
    }
    if (record.contains("platforms")) {
        for (const auto& item : array(record, "platforms")) {
            platforms.push_back(buildingPlatformFrom(item));
        }
    }
}
Json plantingJson(const LevelVegetation& plants) {
    Json clearings = Json::array();
    for (const auto& b : plants.clearings) {
        clearings.push_back({b.left, b.right, b.top, b.bottom});
    }
    return Json{{"inGame", plants.inGame},
                {"grass", plants.grass},
                {"flowers", plants.flowers},
                {"moss", plants.moss},
                {"seed", plants.seed},
                {"density", plants.density},
                {"moisture", plants.moisture},
                {"wind", plants.wind},
                {"library", plants.library},
                {"clearings", clearings},
                {"patches", grassJson(plants.patches)}};
}

/// @return What this version writes of a level but the allocation cursor. The parts that say nothing are
/// there too, empty, until what the file said in them is put back (keepUnknown) and tidy() takes them out;
/// a terrain that is missing was removed.
Json written(const LevelDocument& doc) {
    Json saved{{"version", LevelDocument::version}, {"units", "m"}, {"view", Json::object()}};
    if (doc.terrain) {
        saved["terrain"] = terrainToJson(*doc.terrain);
    }
    if (doc.perspective != Perspective{}) {
        saved["view"] = {{"rise", doc.perspective.rise}, {"sunDeg", doc.perspective.sunDeg}};
    }
    const auto& air = doc.atmosphere;
    auto& block = saved["atmosphereV1"] = Json::object();
    const LevelAtmosphere defaults{};
    if (air.density != 0)
        block["density"] = air.density;
    if (air.gradient != 0)
        block["gradient"] = air.gradient;
    if (air.referenceY != 0)
        block["referenceY"] = air.referenceY;
    if (air.colour != defaults.colour)
        block["colour"] = air.colour;
    if (air.wind != defaults.wind)
        block["wind"] = {{"x", air.wind.x}, {"y", air.wind.y}};
    block["lamps"] = Json::array();
    for (const auto& lamp : air.lamps) {
        block["lamps"].push_back({{"id", idText(lamp.id)},
                                  {"x", lamp.position.x},
                                  {"y", lamp.position.y},
                                  {"colour", lamp.colour},
                                  {"strength", lamp.strength},
                                  {"reachM", lamp.reachM},
                                  {"radiusM", lamp.radiusM}});
        if (lamp.stripLengthM > 0) {
            block["lamps"].back()["stripLengthM"] = lamp.stripLengthM;
        }
        if (lamp.depthM != 0) {
            block["lamps"].back()["depthM"] = lamp.depthM;
        }
        if (lamp.cone) {
            block["lamps"].back()["cone"] = {{"openingDeg", lamp.cone->openingDeg},
                                             {"headingDeg", lamp.cone->headingDeg},
                                             {"intoDepthDeg", lamp.cone->intoDepthDeg}};
            if (lamp.cone->hoodM != 0) {
                block["lamps"].back()["cone"]["hoodM"] = lamp.cone->hoodM;
            }
        }
        if (lamp.fogShare != 1) {
            block["lamps"].back()["fogShare"] = lamp.fogShare;
        }
    }
    auto& inside = saved["interiorsV1"] = {{"lighting", doc.interiors.lighting}, {"rooms", Json::array()}};
    for (const auto& [room, use] : doc.interiors.uses) {
        inside["rooms"].push_back({{"id", idText(room)}, {"use", interiors::nameOf(use)}});
    }
    saved["vegetationV1"] = plantingJson(doc.vegetation);
    saved["places"] = Json::array();
    for (const auto& place : doc.places) {
        saved["places"].push_back({{"id", idText(place.id)}, {"x", place.at.x}, {"y", place.at.y}});
    }
    saved["buildingsV1"] = buildingsJson(doc.buildingRooms, doc.buildingStyle, doc.buildingOpenings,
                                         doc.buildingTunnels, doc.buildingPlatforms);
    saved["buildingsV1"]["material"] = buildingMaterialJson(doc.buildingMaterial);
    saved["lightFixturesV1"] = fixturesJson(doc.fixtures);
    return saved;
}
// ---- what a file holds that this version does not know
/// @return Whether a value says nothing: null, zero, false, an empty text, list or object, or a list or an
/// object of such values.
bool blank(const Json& value) {
    if (value.is_structured()) {
        return std::ranges::all_of(value, blank);
    }
    return value.is_null() || value == 0 || value == false || value == "";
}
const Json* recordOf(const Json& list, const Json& id) {
    const auto it = std::ranges::find_if(
        list, [&](const Json& item) { return item.is_object() && item.contains("id") && item["id"] == id; });
    return it == list.end() ? nullptr : &*it;
}
/// @brief Put back into an object about to be saved what the file said in it that this version does not
/// know; likewise in the objects in it and in the records of its lists, which go by their identifiers. The
/// records themselves are not put back: one that is missing was deleted.
/// @param original The object as it was in the file.
/// @param understood The same object as this version writes it right after reading the file. What `original`
/// has beyond it is unknown, or spells out a default.
void keepUnknown(Json& saved, const Json& original, const Json& understood) {
    static const Json nothing = Json::object();
    for (const auto& [key, value] : original.items()) {
        const Json& known = understood.contains(key) ? understood.at(key) : nothing;
        if (!saved.contains(key)) {
            if (!understood.contains(key)) {
                saved[key] = value;
            }
        } else if (value.is_object() && saved[key].is_object()) {
            keepUnknown(saved[key], value, known.is_object() ? known : nothing);
        } else if (value.is_array() && saved[key].is_array()) {
            for (auto& record : saved[key]) {
                if (!record.is_object() || !record.contains("id")) {
                    continue;
                }
                const auto *before = recordOf(value, record["id"]), *read = recordOf(known, record["id"]);
                if (before && read) {
                    keepUnknown(record, *before, *read);
                }
            }
        }
    }
}
/// @brief Take the parts that say nothing out of a level about to be saved.
void tidy(Json& saved) {
    // Drop an unmodified block, keeping any future properties that keepUnknown put back.
    auto& air = saved.at("atmosphereV1");
    if (air.at("lamps").empty())
        air.erase("lamps");
    if (air.empty())
        saved.erase("atmosphereV1");
    auto& planting = saved.at("vegetationV1");
    const auto defaults = plantingJson({});
    for (auto& [key, value] : defaults.items()) {
        if (planting.at(key) == value) {
            planting.erase(key);
        }
    }
    if (planting.empty()) {
        saved.erase("vegetationV1");
    }
    auto& buildings = saved["buildingsV1"];
    for (const auto* part : {"style", "material"}) {
        if (buildings.at(part).empty()) {
            buildings.erase(part);
        }
    }
    auto& inside = saved.at("interiorsV1");
    for (const auto* part : {"lighting", "rooms"}) {
        if (inside.at(part).empty() || inside.at(part) == "") {
            inside.erase(part);
        }
    }
    for (const auto* part : {"buildingsV1", "interiorsV1", "lightFixturesV1", "view", "places"}) {
        if (blank(saved.at(part))) {
            saved.erase(part);
        }
    }
}
/// @return The fields of an object that this version does not know and that say something, after `prefix`.
std::vector<std::string> unknownFields(const Json& object, const std::set<std::string>& known,
                                       const std::string& prefix = {}) {
    std::vector<std::string> names;
    for (const auto& [key, value] : object.items()) {
        if (!known.contains(key) && !blank(value)) {
            names.push_back(prefix + key);
        }
    }
    return names;
}
} // namespace
std::optional<Bounds> LevelDocument::contentBounds() const {
    Bounds box{INFINITY, -INFINITY, INFINITY, -INFINITY};
    const auto include = [&](WorldPoint p) {
        box = {std::min(box.left, p.x), std::max(box.right, p.x), std::min(box.top, p.y),
               std::max(box.bottom, p.y)};
    };
    for (const auto& room : buildingRooms) {
        include({room.bounds.left, room.bounds.top});
        include({room.bounds.right, room.bounds.bottom});
    }
    for (const auto& tunnel : buildingTunnels) {
        for (const auto& point : tunnel.points) {
            include(point.at);
        }
    }
    for (const auto& platform : buildingPlatforms) {
        for (const auto& point : platform.points) {
            include(point);
        }
    }
    return box.left <= box.right ? std::optional(box) : std::nullopt;
}
Id LevelDocument::allocateId(std::string_view prefix) {
    auto used = [&](const Id& id) {
        auto has = [&](const auto& group) {
            return std::any_of(group.begin(), group.end(), [&](const auto& item) { return item.id == id; });
        };
        return retainedIds.contains(id) || has(atmosphere.lamps) || has(places) || has(buildingRooms) ||
               has(buildingTunnels) || has(buildingPlatforms) || has(fixtures) ||
               (terrain && has(terrain->curves));
    };
    for (;;) {
        ensure(nextId < UINT64_MAX, "Object ID range exhausted");
        auto id = idFromText(std::string(prefix) + "-" + std::to_string(nextId++));
        if (!used(id)) {
            return id;
        }
    }
}
void LevelDocument::validate() const {
    const auto& v = vegetation;
    validateGrass(v.patches);
    ensure(v.density >= 0 && v.density <= 1 && v.moisture >= 0 && v.moisture <= 1 && v.wind >= -1 &&
               v.wind <= 1,
           "Vegetation density, moisture or wind outside its range");
    ensure(v.library.empty() ||
               (v.library.size() <= 255 &&
                (v.library.ends_with(".library.json") || v.library.ends_with(".assembly.json") ||
                 v.library.ends_with(".garden.json")) &&
                v.library.find_first_of("/\\:") == std::string::npos &&
                v.library.find('\0') == std::string::npos),
           "Use a Nursery .assembly.json, .garden.json or .library.json filename beside the level or in "
           "assets/vegetation");
    for (const auto& b : v.clearings) {
        ensure(std::isfinite(b.left) && std::isfinite(b.right) && std::isfinite(b.top) &&
                   std::isfinite(b.bottom) && b.left < b.right && b.top < b.bottom,
               "Invalid vegetation clearing");
    }
    std::set<Id> ids;
    if (terrain) {
        terrain->validate();
        for (const auto& curve : terrain->curves) {
            ids.insert(curve.id);
        }
    }
    const auto validColour = [](const auto& c) {
        return std::ranges::all_of(c, [](float value) { return value >= 0 && value <= 1; });
    };
    const auto& a = atmosphere;
    ensure(a.density >= 0 && a.density <= 3 && std::abs(a.gradient) <= 1 && std::isfinite(a.referenceY) &&
               validColour(a.colour) && std::abs(a.wind.x) <= 100 && std::abs(a.wind.y) <= 100,
           "Invalid level atmosphere");
    for (const auto& lamp : a.lamps) {
        ensure(!lamp.id.empty() && ids.insert(lamp.id).second && std::isfinite(lamp.position.x) &&
                   std::isfinite(lamp.position.y) && validColour(lamp.colour) && lamp.strength >= 0 &&
                   lamp.strength <= 10 && lamp.radiusM >= .01 && lamp.radiusM <= 1 && lamp.reachM >= .1 &&
                   lamp.reachM <= 20 && lamp.stripLengthM >= 0 && lamp.stripLengthM <= 2 * lamp.reachM &&
                   std::abs(lamp.depthM) <= 20 && lamp.fogShare >= 0 && lamp.fogShare <= 1,
               "Invalid or duplicate level lamp");
        if (const auto& cone = lamp.cone) {
            ensure(lamp.stripLengthM == 0 && cone->openingDeg >= 1 && cone->openingDeg <= 170 &&
                       std::abs(cone->headingDeg) <= 360 && std::abs(cone->intoDepthDeg) <= 90 &&
                       cone->hoodM >= 0 && cone->hoodM <= 3,
                   "Invalid cone of a level lamp");
        }
    }
    ensure(interiors.lighting.size() <= 255 &&
               interiors.lighting.find_first_of("/\\:.") == std::string::npos &&
               interiors.lighting.find('\0') == std::string::npos,
           "The lighting plan must be the name of a file in assets/lighting, without .json");
    std::set<Id> used;
    for (const auto& [room, use] : interiors.uses) {
        ensure(!room.empty() && used.insert(room).second, "Two uses of one room");
    }
    for (const auto& place : places) {
        ensure(!place.id.empty() && ids.insert(place.id).second && std::isfinite(place.at.x) &&
                   std::isfinite(place.at.y),
               "Invalid or duplicate place");
    }
    const auto validateWindows = [](const std::vector<buildings::Window>& windows) {
        for (const auto& window : windows) {
            const auto& w = window.bounds;
            ensure(window.valid() && w.right - w.left >= minimumPointSpacingM &&
                       w.bottom - w.top >= minimumPointSpacingM,
                   "Invalid building window");
        }
    };
    for (const auto& room : buildingRooms) {
        const auto& b = room.bounds;
        ensure(!room.id.empty() && ids.insert(room.id).second && std::isfinite(b.left) &&
                   std::isfinite(b.right) && std::isfinite(b.top) && std::isfinite(b.bottom) &&
                   b.right - b.left >= minimumPointSpacingM && b.bottom - b.top >= minimumPointSpacingM,
               "Invalid or duplicate building room");
        validateWindows(room.windows);
    }
    for (const auto& tunnel : buildingTunnels) {
        ensure(!tunnel.id.empty() && ids.insert(tunnel.id).second && tunnel.valid(),
               "Invalid or duplicate building tunnel");
        validateWindows(tunnel.windows);
    }
    for (const auto& platform : buildingPlatforms) {
        ensure(!platform.id.empty() && ids.insert(platform.id).second && platform.valid(),
               "Invalid or duplicate building platform");
    }
    for (const auto& lamp : fixtures) {
        ensure(lamp.valid() && ids.insert(lamp.id).second, "Invalid or duplicate lamp in a room");
    }
    ensure(buildingStyle.valid(), "A building style value is outside its range");
    ensure(buildingMaterial.valid(), "A building material value is outside its range");
    for (size_t k = 0; k < buildingOpenings.size(); ++k) {
        const auto& opening = buildingOpenings[k];
        const bool between = opening.kind != buildings::OpeningKind::Entrance;
        ensure(
            !opening.room.empty() && (!between || !opening.other.empty()) &&
                (opening.kind == buildings::OpeningKind::Entrance || opening.wall == buildings::Wall::Left) &&
                (opening.wall != buildings::Wall::Floor || !opening.other.empty()) &&
                (!opening.at || (std::isfinite(*opening.at) && *opening.at >= 0)) &&
                (!opening.size || (std::isfinite(*opening.size) && *opening.size > 0)),
            "Invalid building opening");
        ensure(std::ranges::none_of(buildingOpenings.begin(), buildingOpenings.begin() + long(k),
                                    [&](const buildings::Opening& o) { return o.samePlace(opening); }),
               "Two building openings at one place");
    }
}
LevelDocument LevelDocument::parse(std::string_view json) {
    const auto raw = parseObject(json);
    ensure(raw.is_object(), "Expected a Foundry level object");
    ensure(raw.at("version").is_number_integer() && raw.at("version") == version,
           "Unsupported level version (expected 3)");
    ensure(raw.at("units") == "m", "Unsupported coordinate units (expected m)");
    LevelDocument doc;
    doc.source = std::make_shared<const std::string>(json);
    collectOwners(raw, doc.retainedIds);
    if (raw.contains("nextObjectId")) {
        ensure(raw.at("nextObjectId").is_number_unsigned(), "Invalid next object ID");
        doc.nextId = raw.at("nextObjectId");
    }
    if (raw.contains("view")) {
        const auto& view = raw.at("view");
        ensure(view.is_object(), "The view must be an object");
        doc.perspective.rise = view.value("rise", doc.perspective.rise);
        doc.perspective.sunDeg = view.value("sunDeg", doc.perspective.sunDeg);
        ensure(doc.perspective.valid(), "The view's rise or sun angle is outside its range");
    }
    if (raw.contains("atmosphereV1")) {
        const auto& record = raw.at("atmosphereV1");
        ensure(record.is_object(), "atmosphereV1 must be an object");
        auto& a = doc.atmosphere;
        const auto colour = [](const Json& object, std::array<float, 3> fallback) {
            if (!object.contains("colour"))
                return fallback;
            const auto& c = object.at("colour");
            ensure(c.is_array() && c.size() == 3, "Expected three colour components");
            return c.get<std::array<float, 3>>();
        };
        a.density = record.value("density", a.density);
        a.gradient = record.value("gradient", a.gradient);
        a.referenceY = record.value("referenceY", a.referenceY);
        a.colour = colour(record, a.colour);
        if (record.contains("wind"))
            a.wind = point(record.at("wind"));
        for (const auto& lamp : array(record, "lamps")) {
            LevelLamp l;
            l.id = owner(lamp);
            l.position = point(lamp);
            l.colour = colour(lamp, l.colour);
            l.reachM = lamp.value("reachM", l.reachM);
            l.strength = lamp.value("strength", l.strength);
            l.radiusM = lamp.value("radiusM", l.radiusM);
            l.stripLengthM = lamp.value("stripLengthM", l.stripLengthM);
            l.depthM = lamp.value("depthM", l.depthM);
            if (lamp.contains("cone")) {
                const auto& cone = lamp.at("cone");
                const LampCone usual;
                l.cone = {.openingDeg = cone.value("openingDeg", usual.openingDeg),
                          .headingDeg = cone.value("headingDeg", usual.headingDeg),
                          .intoDepthDeg = cone.value("intoDepthDeg", usual.intoDepthDeg),
                          .hoodM = cone.value("hoodM", usual.hoodM)};
            }
            l.fogShare = lamp.value("fogShare", l.fogShare);
            a.lamps.push_back(l);
        }
        std::ranges::move(unknownFields(record,
                                        {"density", "gradient", "referenceY", "wind", "colour", "lamps"},
                                        "atmosphereV1."),
                          std::back_inserter(doc.preservedFields));
    }
    if (raw.contains("interiorsV1")) {
        const auto& record = raw.at("interiorsV1");
        ensure(record.is_object(), "interiorsV1 must be an object");
        doc.interiors.lighting = record.value("lighting", std::string());
        if (record.contains("rooms")) {
            for (const auto& room : array(record, "rooms")) {
                const auto use = interiors::useOfName(room.at("use").get<std::string>());
                ensure(use.has_value(), "Unknown use of a room");
                doc.interiors.uses.push_back({owner(room), *use});
            }
        }
        std::ranges::move(unknownFields(record, {"lighting", "rooms"}, "interiorsV1."),
                          std::back_inserter(doc.preservedFields));
    }
    if (raw.contains("places")) {
        for (const auto& place : array(raw, "places")) {
            doc.places.push_back({owner(place), point(place)});
        }
    }
    if (raw.contains("vegetationV1")) {
        const auto& record = raw.at("vegetationV1");
        ensure(record.is_object(), "vegetationV1 must be an object");
        auto& v = doc.vegetation;
        if (record.contains("patches")) {
            v.patches = grassBeds(record.at("patches"));
        }
        v.inGame = record.value("inGame", v.inGame);
        v.grass = record.value("grass", v.grass);
        v.flowers = record.value("flowers", v.flowers);
        v.moss = record.value("moss", v.moss);
        if (record.contains("seed")) {
            v.seed = seedValue(record.at("seed"));
        }
        v.density = record.value("density", v.density);
        v.moisture = record.value("moisture", v.moisture);
        v.wind = record.value("wind", v.wind);
        v.library = record.value("library", v.library);
        if (record.contains("clearings")) {
            for (const auto& b : array(record, "clearings")) {
                ensure(b.is_array() && b.size() == 4, "Expected vegetation clearing bounds");
                v.clearings.push_back({b[0], b[1], b[2], b[3]});
            }
        }
        std::ranges::move(unknownFields(record,
                                        {"inGame", "grass", "flowers", "moss", "seed", "density", "moisture",
                                         "wind", "library", "clearings", "patches"},
                                        "vegetationV1."),
                          std::back_inserter(doc.preservedFields));
    }
    if (raw.contains("buildingsV1")) {
        const auto& record = raw.at("buildingsV1");
        buildingsFrom(record, doc.buildingRooms, doc.buildingStyle, doc.buildingOpenings, doc.buildingTunnels,
                      doc.buildingPlatforms);
        if (record.contains("material")) {
            doc.buildingMaterial = buildingMaterialFrom(record.at("material"));
        }
        std::ranges::move(unknownFields(record,
                                        {"rooms", "style", "openings", "tunnels", "platforms", "material"},
                                        "buildingsV1."),
                          std::back_inserter(doc.preservedFields));
    }
    if (raw.contains("lightFixturesV1")) {
        const auto& record = raw.at("lightFixturesV1");
        ensure(record.is_object(), "lightFixturesV1 must be an object");
        doc.fixtures = fixturesFrom(record);
        std::ranges::move(unknownFields(record, {"lamps"}, "lightFixturesV1."),
                          std::back_inserter(doc.preservedFields));
    }
    if (raw.contains("terrain")) {
        const auto& record = raw.at("terrain");
        doc.terrain = terrainFromJson(record);
        std::ranges::move(
            unknownFields(record, {"seed", "groundY", "curves", "parameters", "look"}, "terrain."),
            std::back_inserter(doc.preservedFields));
    } else {
        doc.terrain = terrainFromRetiredWalks(raw);
    }
    // `generation` was the header of earlier files: names of generators, no objects.
    std::ranges::move(unknownFields(raw, {"version", "units", "generation", "nextObjectId", "view", "terrain",
                                          "buildingsV1", "vegetationV1", "atmosphereV1", "interiorsV1",
                                          "lightFixturesV1", "places"}),
                      std::back_inserter(doc.preservedFields));
    std::ranges::sort(doc.preservedFields);
    doc.validate();
    return doc;
}
std::string LevelDocument::serialize() const {
    validate();
    Json saved = written(*this);
    saved["nextObjectId"] = nextId;
    if (source) {
        keepUnknown(saved, Json::parse(*source), written(parse(*source)));
    }
    tidy(saved);
    return saved.dump(2) + "\n";
}
LevelDocument LevelDocument::load(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    ensure(bool(stream), "Cannot open level for reading");
    std::string bytes(std::istreambuf_iterator<char>(stream), {});
    ensure(!stream.bad(), "Failed to read level");
    return parse(bytes);
}
void LevelDocument::save(const std::filesystem::path& path) const {
    auto bytes = serialize();
    // Reserve a unique sibling directory so concurrent saves cannot share a temporary file.
    std::filesystem::path directory;
    for (size_t index = 0;; ++index) {
        directory = path;
        directory += ".saving-" + std::to_string(index);
        if (std::filesystem::create_directory(directory)) {
            break;
        }
    }
    struct Cleanup {
        std::filesystem::path directory;
        ~Cleanup() {
            std::error_code ignored;
            std::filesystem::remove(directory / "level", ignored);
            std::filesystem::remove(directory, ignored);
        }
    } cleanup{directory};
    const auto temporary = directory / "level";
    std::ofstream stream(temporary, std::ios::binary);
    stream.exceptions(std::ios::badbit | std::ios::failbit);
    stream << bytes;
    stream.close();
    std::filesystem::rename(temporary, path);
}
} // namespace prkos
