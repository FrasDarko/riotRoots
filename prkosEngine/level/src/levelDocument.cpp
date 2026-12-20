#include "prkos/level/levelDocument.hpp"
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
using organic::Id;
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
// The retired rock generator owned every path marked geological, and every unmarked path of a
// document whose default generator was geological.
bool retiredWalk(const Json& item, bool geologicalDefault) {
    if (!item.contains("surfaceGenerator")) {
        return geologicalDefault;
    }
    const auto& value = item.at("surfaceGenerator");
    ensure(value == "industrial" || value == "geological", "Unsupported surface generator");
    return value == "geological";
}
WorldPoint point(const Json& value) {
    return {value.at("x").get<double>(), value.at("y").get<double>()};
}
organic::Bounds bounds(const Json& value) {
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
bool activeReservation(const Json& value) {
    const auto kind = value.at("kind").get<std::string>();
    return kind == "GameplayClearance" || kind == "MechanismReservedSpace";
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
        organic::Path curve{owner(item), {}};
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
/// A terrain that carries the walks of the retired rock generator, the ground line a little below the
/// lowest walk. Empty when the walks do not make a valid brief.
std::optional<TerrainBrief> terrainFromRetiredWalks(const std::vector<organic::Path>& walks,
                                                    std::uint32_t seed) {
    TerrainBrief brief;
    brief.seed = seed;
    double bottom = -INFINITY;
    for (const auto& walk : walks) {
        for (const auto& p : walk.points) {
            bottom = std::max(bottom, p.y);
        }
    }
    // The generator's walkable top (its cap plates) lies about a quarter of a metre above a curve;
    // the curves go down by that much so the rock's top stays where the old walks were.
    constexpr double capAboveCurveM = 0.25;
    brief.curves = walks;
    for (auto& curve : brief.curves) {
        for (auto& p : curve.points) {
            p.y += capAboveCurveM;
        }
    }
    brief.groundY = std::ceil(bottom + 3);
    try {
        brief.validate();
    } catch (const std::invalid_argument&) {
        return std::nullopt;
    }
    return brief;
}
// Inactive records keep both their contents and relative order. An active owner disappears only on deletion.
template <class Records, class Active, class Update>
void patchRecords(Json& object, const char* key, const Records& records, Active active, Update update) {
    if (!object.contains(key) && records.empty()) {
        return;
    }
    const auto& original = array(object, key);
    std::map<Id, const Json*> originals;
    for (const auto& item : original) {
        if (active(item)) {
            originals.emplace(owner(item), &item);
        }
    }
    // Keep opaque records in their slots and emit active records in the current typed order.
    // Original fields always follow their stable owner even when an API caller reorders the array.
    Json output = Json::array();
    auto next = records.begin();
    auto append = [&] {
        const auto found = originals.find(next->id);
        Json value = found == originals.end() ? Json{{"id", idText(next->id)}} : *found->second;
        update(value, *next);
        output.push_back(std::move(value));
        ++next;
    };
    for (const auto& item : original) {
        if (!active(item)) {
            output.push_back(item);
        } else if (next != records.end()) {
            append();
        }
    }
    while (next != records.end()) {
        append();
    }
    object[key] = std::move(output);
}

// The frame, infill and tunnel geometry records: each member is written only when it differs from its
// default, and a missing member reads as the default.
template <class T> void read(const Json& record, const char* key, T& value) {
    value = record.value(key, value);
}
template <class T> void write(Json& record, const char* key, const T& value, const T& fallback) {
    if (value != fallback) {
        record[key] = value;
    }
}
architecture::FrameDesign frameFrom(const Json& record) {
    ensure(record.is_object(), "Expected a frame object");
    architecture::FrameDesign frame;
    read(record, "support", frame.support);
    read(record, "thicknessM", frame.thicknessM);
    read(record, "spacingM", frame.spacingM);
    read(record, "curvature", frame.curvature);
    read(record, "embeddingM", frame.embeddingM);
    return frame;
}
Json frameJson(const architecture::FrameDesign& frame) {
    const architecture::FrameDesign d;
    Json record = Json::object();
    write(record, "support", frame.support, d.support);
    write(record, "thicknessM", frame.thicknessM, d.thicknessM);
    write(record, "spacingM", frame.spacingM, d.spacingM);
    write(record, "curvature", frame.curvature, d.curvature);
    write(record, "embeddingM", frame.embeddingM, d.embeddingM);
    return record;
}
architecture::InfillDesign infillFrom(const Json& record) {
    ensure(record.is_object(), "Expected an infill object");
    architecture::InfillDesign infill;
    read(record, "coverage", infill.coverage);
    read(record, "panelSpacingM", infill.panelSpacingM);
    read(record, "windowDensity", infill.windowDensity);
    read(record, "openingSpread", infill.openingSpread);
    return infill;
}
Json infillJson(const architecture::InfillDesign& infill) {
    const architecture::InfillDesign d;
    Json record = Json::object();
    write(record, "coverage", infill.coverage, d.coverage);
    write(record, "panelSpacingM", infill.panelSpacingM, d.panelSpacingM);
    write(record, "windowDensity", infill.windowDensity, d.windowDensity);
    write(record, "openingSpread", infill.openingSpread, d.openingSpread);
    return record;
}
architecture::TunnelDesign tunnelFrom(const Json& record) {
    ensure(record.is_object(), "Expected a tunnel geometry object");
    architecture::TunnelDesign tunnel;
    read(record, "floorProfile", tunnel.floorProfile);
    read(record, "ceilingProfile", tunnel.ceilingProfile);
    read(record, "clearanceM", tunnel.clearanceM);
    read(record, "ceilingRiseM", tunnel.ceilingRiseM);
    read(record, "entranceFlareM", tunnel.entranceFlareM);
    read(record, "exitFlareM", tunnel.exitFlareM);
    read(record, "transitionM", tunnel.transitionM);
    read(record, "autoJunction", tunnel.autoJunction);
    return tunnel;
}
Json tunnelJson(const architecture::TunnelDesign& tunnel) {
    const architecture::TunnelDesign d;
    Json record = Json::object();
    write(record, "floorProfile", tunnel.floorProfile, d.floorProfile);
    write(record, "ceilingProfile", tunnel.ceilingProfile, d.ceilingProfile);
    write(record, "clearanceM", tunnel.clearanceM, d.clearanceM);
    write(record, "ceilingRiseM", tunnel.ceilingRiseM, d.ceilingRiseM);
    write(record, "entranceFlareM", tunnel.entranceFlareM, d.entranceFlareM);
    write(record, "exitFlareM", tunnel.exitFlareM, d.exitFlareM);
    write(record, "transitionM", tunnel.transitionM, d.transitionM);
    write(record, "autoJunction", tunnel.autoJunction, d.autoJunction);
    return record;
}
bool listed(std::span<const std::string_view> names, const std::string& name) {
    return std::ranges::find(names, name) != names.end();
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
        const auto usual = buildings::windowOf(window.kind, b);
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
        auto window = buildings::windowOf(kind, bounds(record));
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
    return record;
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
    if (!values.empty()) {
        record["style"] = std::move(values);
    }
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
void validateFrame(const architecture::FrameDesign& f) {
    ensure(listed(architecture::frameSupports(), f.support), "Unknown frame support style");
    ensure((f.thicknessM == -1. || (f.thicknessM >= .08 && f.thicknessM <= 1.2)) &&
               (f.spacingM == -1. || (f.spacingM >= 1. && f.spacingM <= 24.)) && f.curvature >= 0. &&
               f.curvature <= 1. && f.embeddingM >= 0. && f.embeddingM <= 1.5,
           "Frame dimension outside its range");
}
void validateInfill(const architecture::InfillDesign& i) {
    ensure(i.coverage >= 0. && i.coverage <= 1. && i.panelSpacingM >= 1. && i.panelSpacingM <= 12. &&
               (i.windowDensity == -1. || (i.windowDensity >= 0. && i.windowDensity <= .8)) &&
               i.openingSpread >= 0. && i.openingSpread <= 1.,
           "Wall infill value outside its range");
}
void validateTunnel(const architecture::TunnelDesign& t) {
    ensure(listed(architecture::tunnelFloorProfiles(), t.floorProfile) &&
               listed(architecture::tunnelCeilingProfiles(), t.ceilingProfile),
           "Unknown tunnel profile");
    ensure(t.clearanceM >= 2.13 && t.clearanceM <= 8. && t.ceilingRiseM >= 0. && t.ceilingRiseM <= 4. &&
               t.entranceFlareM >= 0. && t.entranceFlareM <= 3. && t.exitFlareM >= 0. && t.exitFlareM <= 3. &&
               t.transitionM >= .5 && t.transitionM <= 12.,
           "Tunnel dimension outside its range");
}
} // namespace
std::optional<organic::Bounds> LevelDocument::contentBounds() const {
    organic::Bounds box{INFINITY, -INFINITY, INFINITY, -INFINITY};
    const auto include = [&](WorldPoint p) {
        box = {std::min(box.left, p.x), std::max(box.right, p.x), std::min(box.top, p.y),
               std::max(box.bottom, p.y)};
    };
    for (const auto& path : authored.paths) {
        std::ranges::for_each(path.points, include);
    }
    for (const auto& anchor : authored.anchors) {
        include(anchor.position);
    }
    for (const auto& reservation : authored.reservations) {
        include({reservation.bounds.left, reservation.bounds.top});
        include({reservation.bounds.right, reservation.bounds.bottom});
    }
    for (const auto* group : {&regions, &regionsAside}) {
        for (const auto& region : *group) {
            include({region.bounds.left, region.bounds.top});
            include({region.bounds.right, region.bounds.bottom});
        }
    }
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
    for (const auto& bed : beds) {
        include({bed.left, bed.top});
        include({bed.right, bed.top + bed.depth});
    }
    return box.left <= box.right ? std::optional(box) : std::nullopt;
}
void LevelDocument::setRegionsAside() {
    std::ranges::move(regions, std::back_inserter(regionsAside));
    regions.clear();
}
organic::Id LevelDocument::allocateId(std::string_view prefix) {
    auto used = [&](const Id& id) {
        auto has = [&](const auto& group) {
            return std::any_of(group.begin(), group.end(), [&](const auto& item) { return item.id == id; });
        };
        return retainedIds.contains(id) || has(authored.paths) || has(authored.anchors) ||
               has(authored.reservations) || has(regions) || has(buildingRooms) || has(buildingTunnels) ||
               has(buildingPlatforms) || has(beds) || has(placedMounts) || (terrain && has(terrain->curves));
    };
    for (;;) {
        ensure(nextId < UINT64_MAX, "Object ID range exhausted");
        auto id = idFromText(std::string(prefix) + "-" + std::to_string(nextId++));
        if (!used(id)) {
            return id;
        }
    }
}
void LevelDocument::editVertex(const Id& owner, size_t index, std::optional<WorldPoint> position) {
    auto path = std::find_if(authored.paths.begin(), authored.paths.end(),
                             [&](const auto& p) { return p.id == owner; });
    ensure(path != authored.paths.end() && index <= path->points.size(), "Unknown surface vertex");
    ensure(position || (index < path->points.size() && path->points.size() > 2),
           "A surface needs two vertices");
    auto& links = vertexSources[owner];
    if (links.empty()) {
        for (size_t i = 0; i < path->points.size(); ++i) {
            links.emplace_back(i);
        }
    }
    if (position) {
        path->points.insert(path->points.begin() + index, *position);
        links.insert(links.begin() + index, std::nullopt);
    } else {
        path->points.erase(path->points.begin() + index);
        links.erase(links.begin() + index);
    }
}
bool LevelDocument::canVarySurface(const Id& id) const {
    if (preservedFields.empty()) {
        return true;
    }
    const auto protectedOwner = "elementOverrides." + idText(id);
    return std::none_of(preservedFields.begin(), preservedFields.end(), [&](const auto& field) {
        return field == "Unsupported structural override table" || field == protectedOwner;
    });
}
std::string LevelDocument::ownerName(const organic::Id& id) const {
    const auto it = names.find(id);
    return it == names.end() ? idText(id) : it->second;
}
void LevelDocument::validate() const {
    ensure(std::isfinite(foundationY) && std::abs(foundationY) <= 1000000, "Invalid survey datum");
    // The core owns the metric and identity checks. Its budget applies to each connected island.
    organic::validateGeometry(authored, false);
    for (const auto& entry : fieldCorrections) {
        ensure(canCorrectField(entry.first), "The original field correction uses an unsupported format");
    }
    for (const auto& [id, choice] : fieldChoices) {
        ensure(hasArchitecture() && !opaqueChoices && !opaqueChoiceIds.contains(id) &&
                   !(choice.suppressOpening && !choice.lockedRole.empty()),
               "Unsupported or conflicting field choice");
    }
    std::set<Id> ids;
    for (const auto& p : authored.paths) {
        ids.insert(p.id);
    }
    for (const auto& [id, options] : settings) {
        ensure(!options.variant || canVarySurface(id),
               "The source structural override uses an unsupported format");
        ensure(ids.contains(id) && options.roundingM >= 0 && options.roundingM <= 6 &&
                   (!options.seed || *options.seed <= 999999),
               "Invalid surface settings");
    }
    for (const auto& walk : retiredGeologicalWalks) {
        ensure(ids.insert(walk.id).second, "A retired geological walk shares an authored identity");
    }
    if (terrain) {
        terrain->validate();
        for (const auto& curve : terrain->curves) {
            ensure(ids.insert(curve.id).second ||
                       std::ranges::any_of(retiredGeologicalWalks,
                                           [&](const auto& w) { return w.id == curve.id; }),
                   "A terrain curve shares an authored identity");
        }
    }
    for (const auto& a : authored.anchors) {
        ids.insert(a.id);
    }
    std::set<Id> reservations;
    for (const auto& r : authored.reservations) {
        ids.insert(r.id);
        reservations.insert(r.id);
        ensure(r.bounds.right - r.bounds.left >= minimumPointSpacingM &&
                   r.bounds.bottom - r.bounds.top >= minimumPointSpacingM,
               "Reserved space must be at least 0.025 m on each axis");
    }
    for (const auto& [id, layer] : reservationLayers) {
        ensure(reservations.contains(id) && (layer == "gameplay" || layer == "background" ||
                                             layer == "background-architecture" || layer == "foreground"),
               "Invalid reservation owner or depth layer");
    }
    for (const auto& [id, edit] : tunnels) {
        ensure(!id.empty(), "A tunnel's settings have no identifier");
        validateTunnel(edit.geometry);
        validateFrame(edit.frame);
        validateInfill(edit.infill);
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
    for (const auto& region : regions) {
        const auto& b = region.bounds;
        ensure(!region.id.empty() && ids.insert(region.id).second && std::isfinite(b.left) &&
                   std::isfinite(b.right) && std::isfinite(b.top) && std::isfinite(b.bottom) &&
                   b.right - b.left >= minimumPointSpacingM && b.bottom - b.top >= minimumPointSpacingM,
               "Invalid or duplicate functional region");
        if (region.envelope) {
            const auto& design = *region.envelope;
            ensure(design.organicStrength >= 0 && design.organicStrength <= 1,
                   "Organic strength must be between zero and one");
            std::set<std::pair<Id, std::string>> joints;
            for (const auto& joint : design.passages) {
                ensure(!joint.peer.empty() && joint.peer != region.id &&
                           (joint.side == "right" || joint.side == "floor") && joint.clearanceM > 0. &&
                           joint.clearanceM <= 100. && joints.emplace(joint.peer, joint.side).second,
                       "Invalid or duplicate room passage intent");
            }
            const auto& shape = design.shape;
            ensure(std::ranges::find(architecture::shapePresets(), shape.preset) !=
                       architecture::shapePresets().end(),
                   "Unknown room shape preset");
            for (const double value : {shape.leftLeanM, shape.rightLeanM, shape.leftBowM, shape.rightBowM,
                                       shape.roofCurveM, shape.floorRiseM, shape.floorBowM}) {
                ensure(std::isfinite(value) && std::abs(value) <= 16,
                       "Room shape dimension outside metric range");
            }
            ensure(shape.roofRiseM >= 0 && shape.roofRiseM <= 16 && shape.cornerRadiusM >= 0 &&
                       shape.cornerRadiusM <= 8 && std::abs(shape.roofAsymmetry) <= 1,
                   "Room shape dimension outside metric range");
            ensure(shape.points.empty() || (shape.points.size() >= 3 && shape.points.size() <= 64),
                   "Invalid room shape points");
            validateFrame(design.frame);
            validateInfill(design.infill);
            if (design.tunnel) {
                validateTunnel(*design.tunnel);
            }
            for (const auto& point : shape.points) {
                ensure(std::isfinite(point.u) && std::isfinite(point.v) && std::abs(point.u) <= 4 &&
                           point.v >= -4 && point.v <= 1,
                       "Room shape point outside its room");
            }
            for (const auto& [side, edit] : design.boundaries) {
                ensure(side == "left" || side == "right" || side == "floor" || side == "roof" ||
                           side == "rear",
                       "Unknown architectural boundary");
                ensure((edit.expansionM == -1. ||
                        (edit.expansionM >= 0. && edit.expansionM <= architecture::organicReachM)) &&
                           (edit.junctionM == -1. || (edit.junctionM >= 0 && edit.junctionM <= 64.)),
                       "Invalid local cast expansion or junction length");
                ensure(edit.thicknessM >= 0 && edit.thicknessM <= 3 && std::abs(edit.openingOffsetM) <= 100 &&
                           edit.openingSizeM >= 0 && edit.openingSizeM <= 100,
                       "Room boundary dimensions outside metric range");
                ensure(edit.opening == "auto" || edit.opening == "closed" || edit.opening == "passage" ||
                           edit.opening == "open-window" || edit.opening == "glazed" ||
                           edit.opening == "shaft" ||
                           ((side == "left" || side == "right") && edit.opening == "absent"),
                       "Unknown room opening treatment");
                ensure(edit.lockedProfile.empty() ||
                           (edit.lockedProfile.size() >= 2 && edit.lockedProfile.size() <= 1024),
                       "Invalid boundary lock");
                ensure(!edit.lockOrigin ||
                           (!edit.lockedProfile.empty() && std::isfinite(edit.lockOrigin->x) &&
                            std::isfinite(edit.lockOrigin->y)),
                       "Invalid profile lock origin");
                double last = -INFINITY;
                for (auto p : edit.lockedProfile) {
                    const double along = side == "left" || side == "right" ? p.y : p.x;
                    ensure(std::abs(p.x) < 1e6 && std::abs(p.y) < 1e6 && along > last,
                           "Invalid locked profile");
                    last = along;
                }
            }
        }
    }
    for (const auto& bed : beds) {
        ensure(!bed.id.empty() && ids.insert(bed.id).second && std::abs(bed.left) < 1e6 &&
                   std::abs(bed.right) < 1e6 && std::abs(bed.top) < 1e6 && bed.left < bed.right &&
                   std::isfinite(bed.depth) && bed.depth > 0,
               "Invalid or duplicate foundation bed");
    }
    for (const auto& m : placedMounts) {
        ensure(!m.id.empty() && ids.insert(m.id).second && std::abs(m.position.x) < 1e6 &&
                   std::abs(m.position.y) < 1e6,
               "Invalid or duplicate module socket");
    }
}
LevelDocument LevelDocument::parse(std::string_view json) {
    const auto raw = parseObject(json);
    ensure(raw.is_object(), "Expected a Foundry level object");
    ensure(raw.at("version").is_number_integer() && raw.at("version") == GeneratorVersions::document,
           "Unsupported level version (expected 3)");
    ensure(raw.at("units") == "m", "Unsupported coordinate units (expected m)");
    const auto& generation = raw.at("generation");
    ensure(generation.at("structure") == std::string(GeneratorVersions::structure),
           "Unsupported structural generator (expected 4.2)");
    LevelDocument doc;
    if (raw.contains("architecturalSkinsV1")) {
        const auto& skins = raw.at("architecturalSkinsV1");
        doc.skins.assign(SkinScope::Document, {}, skins.value("default", std::string{}));
        for (auto [key, scope] : {std::pair{"buildings", SkinScope::Building},
                                  {"rooms", SkinScope::Room},
                                  {"elements", SkinScope::Element}}) {
            if (skins.contains(key)) {
                ensure(skins.at(key).is_object(), "Expected an architectural skin override map");
                for (const auto& [id, name] : skins.at(key).items()) {
                    doc.skins.assign(scope, idFromText(id), name.get<std::string>());
                }
            }
        }
    }
    doc.versions.space = generation.at("space").get<std::string>();
    doc.versions.assets = generation.at("assets").get<std::string>();
    doc.versions.architecture = generation.value("architecture", std::string("none"));
    doc.source = std::make_shared<const std::string>(json);
    collectOwners(raw, doc.retainedIds);
    // Older files may omit the allocation cursor. A saved, currently absent room or column still
    // owns its historical field key; a newly drawn owner must never acquire that correction by accident.
    for (const auto* name : {"organicFields", "nativeFieldChoicesV1"}) {
        if (!raw.contains(name) || !raw.at(name).is_object()) {
            continue;
        }
        for (const auto& record : raw.at(name).items()) {
            const auto field = Json::parse(record.key(), nullptr, false);
            if (!field.is_array() || field.size() != 3 || !field[0].is_string()) {
                continue;
            }
            const auto host = Json::parse(field[0].get<std::string>(), nullptr, false);
            if (host.is_array() && !host.empty() && host[0].is_string()) {
                doc.retainedIds.insert(idFromText(host[0]));
            }
            for (size_t axis = 1; axis < 3; ++axis) {
                if (!field[axis].is_string()) {
                    continue;
                }
                const auto key = field[axis].get<std::string>();
                doc.retainedIds.insert(idFromText(key));
                // Synthetic deck/foundation seats additionally name their physical receiver.
                const auto seat = Json::parse(key, nullptr, false);
                if (seat.is_array() && seat.size() > 1 && seat[1].is_string()) {
                    doc.retainedIds.insert(idFromText(seat[1]));
                }
            }
        }
    }
    doc.authored.seed = seedValue(generation.at("seed"));
    if (raw.contains("nextObjectId")) {
        ensure(raw.at("nextObjectId").is_number_unsigned(), "Invalid next object ID");
        doc.nextId = raw.at("nextObjectId");
    }
    ensure(raw.contains("paths"), "Missing paths array");
    const auto overrides = raw.value("elementOverrides", Json::object());
    if (!overrides.is_object()) {
        doc.preservedFields.push_back("Unsupported structural override table");
    } else {
        for (const auto& [key, record] : overrides.items()) {
            doc.retainedIds.insert(idFromText(key));
            if (!record.is_object() ||
                (record.contains("variant") &&
                 (!record["variant"].is_number_unsigned() || record["variant"] > UINT32_MAX))) {
                doc.preservedFields.push_back("elementOverrides." + key);
            }
        }
    }
    // The reference uses one owner namespace across authored records. Nested module sockets are
    // local to their module and have composite IDs after placement.
    std::set<Id> owners;
    auto claim = [&](const Json& object, const char* key) {
        for (const auto& item : array(object, key)) {
            const auto id = owner(item);
            ensure(!id.empty() && owners.insert(id).second, "Duplicate or empty authored owner");
        }
    };
    for (const char* key : {"paths", "supportAnchors", "foundationBeds", "externalModules"}) {
        claim(raw, key);
    }
    if (raw.contains("environment")) {
        for (const char* key : {"solids", "areas", "reservations", "infill"}) {
            claim(raw.at("environment"), key);
        }
    }
    for (const auto& item : array(raw, "paths")) {
        organic::Path path{owner(item), {}};
        for (const auto& q : array(item, "points")) {
            path.points.push_back(point(q));
        }
        if (retiredWalk(item, generation.contains("geology"))) {
            doc.retiredGeologicalWalks.push_back(std::move(path));
            continue;
        }
        auto& settings = doc.settings[path.id];
        const auto depth = item.value("depth", std::string("front"));
        ensure(depth == "front" || depth == "back", "Unsupported surface depth");
        settings.rear = depth == "back";
        settings.roundingM = item.value("rounding", 0.);
        ensure(settings.roundingM >= 0 && settings.roundingM <= 6, "Invalid rounding radius");
        if (item.contains("seed")) {
            settings.seed = seedValue(item.at("seed"));
        }
        settings.columnsOnly = item.value("columnSupportOnly", false);
        if (item.contains("anchorId")) {
            settings.requiredAnchor = idFromText(item.at("anchorId"));
            doc.retainedIds.insert(settings.requiredAnchor);
        }
        if (doc.canVarySurface(path.id) && overrides.contains(idText(path.id)) &&
            overrides.at(idText(path.id)).contains("variant")) {
            settings.variant = seedValue(overrides.at(idText(path.id)).at("variant"));
        }
        doc.authored.paths.push_back(std::move(path));
    }
    for (const auto& item : array(raw, "supportAnchors")) {
        const auto kind = item.at("kind").get<std::string>();
        if (kind == "exception") {
            const auto justification = item.at("justification").get<std::string>();
            ensure(justification.find_first_not_of(" \t\n\r") != std::string::npos,
                   "Exceptional supports require a justification");
            static_cast<void>(point(item));
            doc.preservedFields.push_back("Exceptional supports");
            continue;
        }
        ensure(kind == "mount" || kind == "foundation", "Unsupported anchor kind");
        doc.authored.anchors.push_back({owner(item), point(item)});
    }
    for (const auto& item : array(raw, "foundationBeds")) {
        doc.beds.push_back(
            {owner(item), item.at("left"), item.at("right"), item.at("top"), item.at("depth")});
    }
    if (!array(raw, "externalModules").empty()) {
        doc.preservedFields.push_back("externalModules (sockets active; artwork retained)");
    }
    for (const auto& item : array(raw, "externalModules")) {
        ensure(!item.at("resource").get<std::string>().empty() && item.contains("anchors"),
               "Expected module resource and socket array");
        ModulePlacement module{owner(item), point(item.at("positionM")), item.at("rotationRad"), {}};
        for (const auto& socket : array(item, "anchors")) {
            module.sockets.push_back({owner(socket), point(socket)});
        }
        auto mounts = placedAnchors({}, std::span{&module, 1});
        doc.placedMounts.insert(doc.placedMounts.end(), mounts.begin(), mounts.end());
    }
    for (const auto& path : array(raw, "paths")) {
        if (path.contains("name") && path.at("name").is_string()) {
            doc.names.emplace(owner(path), path.at("name").get<std::string>());
        }
    }
    const auto environment = raw.value("environment", Json::object());
    ensure(environment.is_object(), "Invalid environment");
    doc.foundationY = raw.value("foundationY", 0.);
    if (doc.hasArchitecture() && environment.contains("overrides")) {
        const auto& entries = environment.at("overrides");
        doc.opaqueClassifications = !entries.is_object();
        if (!doc.opaqueClassifications) {
            for (const auto& [key, value] : entries.items()) {
                if (value.is_string()) {
                    doc.spatialOverrides.emplace(key, value.get<std::string>());
                } else {
                    doc.opaqueSpaceIds.insert(key);
                }
            }
        }
    }
    for (const auto& item : array(environment, "reservations")) {
        if (!activeReservation(item)) {
            doc.preservedFields.push_back("Other reservation kinds");
            continue;
        }
        const auto id = owner(item);
        if (item.at("kind") == "MechanismReservedSpace") {
            doc.mechanismReservations.insert(id);
        }
        doc.reservationLayers[id] = item.value("layer", std::string("gameplay"));
        doc.authored.reservations.push_back({id, bounds(item.at("bounds"))});
    }
    if (doc.hasArchitecture()) {
        for (const char* collection : {"infill", "reservations"}) {
            for (const auto& item : array(environment, collection)) {
                // Opaque extensions remain round-trippable. Only known metric evidence participates.
                if (!item.contains("bounds") || !item.at("bounds").is_object()) {
                    continue;
                }
                const auto kind = item.value("kind", std::string{});
                if (kind != "GrowthSpace" && kind != "MountingSpace" &&
                    std::string_view(collection) == "reservations") {
                    continue;
                }
                if (std::string_view(collection) == "infill" && kind != "background-wall" && kind != "roof" &&
                    kind != "ceiling" && kind != "side-wall" && kind != "partition" && kind != "window" &&
                    kind != "door" && kind != "bearing") {
                    continue;
                }
                doc.marks.push_back({owner(item), bounds(item.at("bounds")), kind,
                                     item.value("layer", std::string("gameplay")),
                                     item.value("blocksView", false), item.value("shelters", false)});
            }
        }
        for (const auto& item : array(environment, "solids")) {
            const auto kind = item.value("kind", std::string{});
            if (kind != "rock" && kind != "soil" && kind != "barrier" && kind != "slab") {
                continue;
            }
            const auto b = bounds(item.at("bounds"));
            ensure(std::abs(b.left) < 1e6 && std::abs(b.right) < 1e6 && std::abs(b.top) < 1e6 &&
                       std::abs(b.bottom) < 1e6 && b.right - b.left >= minimumPointSpacingM &&
                       b.bottom - b.top >= minimumPointSpacingM,
                   "Invalid surveyed solid bounds");
            doc.solids.push_back({owner(item), b, kind, kind == "rock" || kind == "soil"});
        }
        for (const auto& item : array(environment, "areas")) {
            architecture::Region region{owner(item),
                                        bounds(item.at("bounds")),
                                        item.value("purpose", std::string("auto")),
                                        item.value("openness", std::string("auto")),
                                        item.value("depthLayer", std::string{}),
                                        item.value("snap", true),
                                        item.value("reservationOnly", false),
                                        item.value("constraints", std::vector<std::string>{})};
            if (item.contains("roomEnvelopeV1")) {
                const auto& data = item.at("roomEnvelopeV1");
                ensure(data.is_object(), "Expected room envelope object");
                auto& design = region.envelope.emplace();
                design.organicStrength = data.value("organicStrength", 1.);
                design.organicContours = data.value("organicContours", true);
                auto& shape = design.shape;
                if (data.contains("shape")) {
                    const auto& record = data.at("shape");
                    ensure(record.is_object(), "Expected room shape object");
                    shape.preset = record.value("preset", std::string("auto"));
                    shape.leftLeanM = record.value("leftLeanM", 0.);
                    shape.rightLeanM = record.value("rightLeanM", 0.);
                    shape.leftBowM = record.value("leftBowM", 0.);
                    shape.rightBowM = record.value("rightBowM", 0.);
                    shape.roofRiseM = record.value("roofRiseM", 0.);
                    shape.roofCurveM = record.value("roofCurveM", 0.);
                    shape.roofAsymmetry = record.value("roofAsymmetry", 0.);
                    shape.cornerRadiusM = record.value("cornerRadiusM", 0.);
                    shape.floorRiseM = record.value("floorRiseM", 0.);
                    shape.floorBowM = record.value("floorBowM", 0.);
                    for (const auto& vertex : array(record, "points")) {
                        shape.points.push_back({vertex.at("u").get<double>(), vertex.at("v").get<double>(),
                                                vertex.value("smooth", false)});
                    }
                }
                if (data.contains("frame")) {
                    design.frame = frameFrom(data.at("frame"));
                }
                if (data.contains("infill")) {
                    design.infill = infillFrom(data.at("infill"));
                }
                if (data.contains("passages")) {
                    ensure(data.at("passages").is_array(), "Expected room passage list");
                    for (const auto& joint : data.at("passages")) {
                        design.passages.push_back({idFromText(joint.at("peer").get<std::string>()),
                                                   joint.at("side").get<std::string>(),
                                                   joint.at("clearanceM").get<double>()});
                    }
                }
                if (data.contains("boundaries")) {
                    ensure(data.at("boundaries").is_object(), "Expected named room boundaries");
                    for (const auto& [side, record] : data.at("boundaries").items()) {
                        auto& edit = design.boundaries[side];
                        if (record.contains("lockOrigin")) {
                            const auto& point = record.at("lockOrigin");
                            edit.lockOrigin =
                                WorldPoint{point.at("x").get<double>(), point.at("y").get<double>()};
                        }
                        // Older files shaped each boundary by a rise and a bow, measured inwards on the
                        // walls and upwards on the slabs. They become the shape's parameters.
                        const double rise = record.value("riseM", 0.), bow = record.value("bowM", 0.);
                        if (rise != 0. || bow != 0.) {
                            const auto b = region.bounds;
                            if (side == "floor") {
                                shape.floorRiseM = rise;
                                shape.floorBowM = bow;
                            } else if (side == "roof") {
                                shape.roofCurveM = bow;
                                shape.roofAsymmetry = std::clamp(rise / (.3 * (b.right - b.left)), -1., 1.);
                            } else if (side == "left" || side == "right") {
                                (side == "left" ? shape.leftLeanM : shape.rightLeanM) = -rise;
                                (side == "left" ? shape.leftBowM : shape.rightBowM) = bow;
                            }
                            if (side != "floor" && side != "rear" && !data.contains("shape")) {
                                shape.preset = "custom";
                            }
                        }
                        edit.expansionM = record.value("expansionM", -1.);
                        edit.junctionM = record.value("junctionM", -1.);
                        edit.thicknessM = record.value("thicknessM", 0.);
                        edit.opening = record.value("opening", std::string("auto"));
                        edit.openingOffsetM = record.value("openingOffsetM", 0.);
                        edit.openingSizeM = record.value("openingSizeM", 0.);
                        for (const auto& vertex : array(record, "lockedProfile")) {
                            edit.lockedProfile.push_back(point(vertex));
                        }
                    }
                }
            }
            doc.regions.push_back(std::move(region));
        }
        if (raw.contains("nativeFieldChoicesV1")) {
            const auto& table = raw.at("nativeFieldChoicesV1");
            doc.opaqueChoices = !table.is_object();
            if (table.is_object()) {
                for (const auto& [key, record] : table.items()) {
                    // Treat a future record atomically. Editing recognised members could contradict
                    // constraints encoded by an unknown sibling, so preserve the original bytes' values.
                    architecture::FieldChoice choice;
                    bool understood = record.is_object();
                    for (const auto& [name, value] : record.items()) {
                        if (name == "lock" && value.is_string()) {
                            choice.lockedRole = value.get<std::string>();
                        } else if (name == "suppressOpening" && value.is_boolean()) {
                            choice.suppressOpening = value.get<bool>();
                        } else if (name == "variation" && value.is_number_unsigned() && value <= UINT32_MAX) {
                            choice.variation = value.get<std::uint32_t>();
                        } else {
                            understood = false;
                        }
                    }
                    if (understood && !(choice.suppressOpening && !choice.lockedRole.empty())) {
                        doc.fieldChoices.emplace(idFromText(key), std::move(choice));
                    } else {
                        doc.opaqueChoiceIds.insert(idFromText(key));
                    }
                }
            }
        }
        if (raw.contains("organicFields") && raw.at("organicFields").is_object()) {
            for (const auto& [field, role] : raw.at("organicFields").items()) {
                if (role.is_string()) {
                    doc.fieldCorrections.emplace(idFromText(field), role.get<std::string>());
                } else {
                    doc.opaqueFieldIds.insert(idFromText(field));
                    doc.preservedFields.push_back("organicFields." + field);
                }
            }
        } else if (raw.contains("organicFields")) {
            doc.opaqueCorrectionTable = true;
            doc.preservedFields.push_back("Unsupported organic field correction table");
        }
    }
    // Inventory the remaining fields for the Why inspector. The immutable source retains their values.
    for (auto it = environment.begin(); it != environment.end(); ++it) {
        if (it.key() != "reservations" && !(doc.hasArchitecture() && it.key() == "areas") &&
            !it.value().empty()) {
            doc.preservedFields.push_back("environment." + it.key());
        }
    }
    for (auto it = raw.begin(); it != raw.end(); ++it) {
        static const std::set<std::string> interpreted{
            "version",        "units",       "generation",   "paths",   "supportAnchors", "externalModules",
            "foundationBeds", "environment", "nextObjectId", "terrain", "view",           "tunnelsV1",
            "buildingsV1"};
        if (!interpreted.contains(it.key()) &&
            !(doc.hasArchitecture() &&
              (it.key() == "organicFields" ||
               (it.key() == "nativeFieldChoicesV1" && !doc.opaqueChoices && doc.opaqueChoiceIds.empty())))) {
            doc.preservedFields.push_back(it.key());
        }
    }
    for (auto it = generation.begin(); it != generation.end(); ++it) {
        if (it.key() != "seed" && it.key() != "structure") {
            doc.preservedFields.push_back("generation." + it.key());
        }
    }
    for (const auto& item : array(raw, "paths")) {
        static const std::set<std::string> supported{"id",       "points", "name",     "depth",
                                                     "rounding", "seed",   "anchorId", "surfaceGenerator"};
        for (auto it = item.begin(); it != item.end(); ++it) {
            if (!supported.contains(it.key())) {
                doc.preservedFields.push_back("paths." + it.key());
            }
        }
    }
    if (raw.contains("view")) {
        const auto& view = raw.at("view");
        ensure(view.is_object(), "The view must be an object");
        doc.perspective.rise = view.value("rise", doc.perspective.rise);
        doc.perspective.sunDeg = view.value("sunDeg", doc.perspective.sunDeg);
        ensure(doc.perspective.valid(), "The view's rise or sun angle is outside its range");
    }
    if (raw.contains("tunnelsV1")) {
        const auto& table = raw.at("tunnelsV1");
        ensure(table.is_object(), "Expected a table of tunnel settings");
        for (const auto& [key, record] : table.items()) {
            ensure(record.is_object(), "Expected a tunnel settings object");
            TunnelEdit edit;
            if (record.contains("geometry")) {
                edit.geometry = tunnelFrom(record.at("geometry"));
            }
            if (record.contains("frame")) {
                edit.frame = frameFrom(record.at("frame"));
            }
            if (record.contains("infill")) {
                edit.infill = infillFrom(record.at("infill"));
            }
            doc.tunnels.emplace(idFromText(key), std::move(edit));
        }
    }
    if (raw.contains("buildingsV1")) {
        buildingsFrom(raw.at("buildingsV1"), doc.buildingRooms, doc.buildingStyle, doc.buildingOpenings,
                      doc.buildingTunnels, doc.buildingPlatforms);
        if (raw.at("buildingsV1").contains("material")) {
            doc.buildingMaterial = buildingMaterialFrom(raw.at("buildingsV1").at("material"));
        }
    }
    if (raw.contains("terrain")) {
        doc.terrain = terrainFromJson(raw.at("terrain"));
    } else if (!doc.retiredGeologicalWalks.empty()) {
        doc.terrain = terrainFromRetiredWalks(doc.retiredGeologicalWalks, doc.authored.seed);
    }
    if (!doc.retiredGeologicalWalks.empty()) {
        doc.preservedFields.push_back("Retired geological walks");
    }
    std::sort(doc.preservedFields.begin(), doc.preservedFields.end());
    doc.preservedFields.erase(std::unique(doc.preservedFields.begin(), doc.preservedFields.end()),
                              doc.preservedFields.end());
    doc.validate();
    return doc;
}
std::string LevelDocument::serialize() const {
    validate();
    auto raw = source ? Json::parse(*source)
                      : Json{{"version", GeneratorVersions::document},
                             {"units", "m"},
                             {"paths", Json::array()},
                             {"foundationY", 0}};
    if (skins != ArchitectureSkins{} || raw.contains("architecturalSkinsV1")) {
        auto& layer = raw["architecturalSkinsV1"];
        layer["default"] = skins.document;
        auto write = [&](const char* key, const auto& entries) {
            auto& map = layer[key];
            map = Json::object();
            for (const auto& [id, name] : entries) {
                map[idText(id)] = name;
            }
        };
        write("buildings", skins.buildings);
        write("rooms", skins.rooms);
        write("elements", skins.elements);
    }
    if (foundationY != 0 || raw.contains("foundationY")) {
        raw["foundationY"] = foundationY;
    }
    if (hasArchitecture() && (!spatialOverrides.empty() ||
                              (raw.contains("environment") && raw["environment"].contains("overrides") &&
                               raw["environment"]["overrides"].is_object()))) {
        auto& entries = raw["environment"]["overrides"];
        if (entries.is_null()) {
            entries = Json::object();
        }
        for (auto it = entries.begin(); it != entries.end();) {
            if (it.value().is_string() && !spatialOverrides.contains(it.key())) {
                it = entries.erase(it);
            } else {
                ++it;
            }
        }
        for (const auto& [key, value] : spatialOverrides) {
            entries[key] = value;
        }
    }
    auto& generation = raw["generation"];
    generation["structure"] = std::string(GeneratorVersions::structure);
    generation["assets"] = versions.assets;
    generation["space"] = versions.space;
    if (versions.architecture != "none" || generation.contains("architecture")) {
        generation["architecture"] = versions.architecture;
    }
    generation["seed"] = authored.seed;
    raw["nextObjectId"] = nextId;
    if (terrain) {
        raw["terrain"] = terrainToJson(*terrain);
    } else {
        raw.erase("terrain");
    }
    if (perspective != Perspective{}) {
        raw["view"] = {{"rise", perspective.rise}, {"sunDeg", perspective.sunDeg}};
    } else {
        raw.erase("view");
    }
    if (!buildingRooms.empty() || buildingStyle != buildings::Style{} ||
        buildingMaterial != buildings::Material{} || !buildingOpenings.empty() || !buildingTunnels.empty() ||
        !buildingPlatforms.empty()) {
        raw["buildingsV1"] =
            buildingsJson(buildingRooms, buildingStyle, buildingOpenings, buildingTunnels, buildingPlatforms);
        if (auto material = buildingMaterialJson(buildingMaterial); !material.empty()) {
            raw["buildingsV1"]["material"] = std::move(material);
        }
    } else {
        raw.erase("buildingsV1");
    }
    raw.erase("tunnelsV1");
    for (const auto& [id, edit] : tunnels) {
        Json record = Json::object();
        for (auto&& [key, value] :
             {std::pair{"geometry", tunnelJson(edit.geometry)}, std::pair{"frame", frameJson(edit.frame)},
              std::pair{"infill", infillJson(edit.infill)}}) {
            if (!value.empty()) {
                record[key] = value;
            }
        }
        if (!record.empty()) {
            raw["tunnelsV1"][idText(id)] = std::move(record);
        }
    }
    // A retired walk keeps its record and slot untouched while it remains listed.
    std::set<Id> retired;
    for (const auto& walk : retiredGeologicalWalks) {
        retired.insert(walk.id);
    }
    const bool geologicalDefault = generation.contains("geology");
    patchRecords(
        raw, "paths", authored.paths, [&](const Json& item) { return !retired.contains(owner(item)); },
        [&](Json& item, const organic::Path& path) {
            // An authored surface must not read back as a walk of the retired generator.
            if (retiredWalk(item, geologicalDefault)) {
                item["surfaceGenerator"] = "industrial";
            }
            if (!item.contains("name")) {
                item["name"] = idText(path.id);
            }
            const auto original = item.value("points", Json::array());
            auto vertices = Json::array();
            const auto links = vertexSources.find(path.id);
            for (size_t i = 0; i < path.points.size(); ++i) {
                auto previous = links == vertexSources.end() ? std::optional<size_t>(i) : links->second.at(i);
                vertices.push_back(previous && *previous < original.size() ? original[*previous]
                                                                           : Json::object());
                vertices[i]["x"] = path.points[i].x;
                vertices[i]["y"] = path.points[i].y;
            }
            item["points"] = std::move(vertices);
            const auto it = settings.find(path.id);
            const SurfaceSettings defaults{};
            const auto& options = it == settings.end() ? defaults : it->second;
            if (options.rear || item.contains("depth")) {
                item["depth"] = options.rear ? "back" : "front";
            }
            if (options.roundingM || item.contains("rounding")) {
                item["rounding"] = options.roundingM;
            }
            if (options.seed) {
                item["seed"] = *options.seed;
            } else {
                item.erase("seed");
            }
            if (options.columnsOnly) {
                item["columnSupportOnly"] = true;
            } else {
                item.erase("columnSupportOnly");
            }
            if (!options.requiredAnchor.empty()) {
                item["anchorId"] = idText(options.requiredAnchor);
            } else {
                item.erase("anchorId");
            }
            const auto key = idText(path.id);
            if (options.variant) {
                raw["elementOverrides"][key]["variant"] = *options.variant;
            } else if (canVarySurface(path.id) && raw.contains("elementOverrides") &&
                       raw.at("elementOverrides").contains(key) &&
                       raw.at("elementOverrides").at(key).contains("variant")) {
                auto& overrides = raw["elementOverrides"];
                overrides[key].erase("variant");
                if (overrides[key].empty()) {
                    overrides.erase(key);
                }
            }
        });
    patchRecords(
        raw, "supportAnchors", authored.anchors,
        [](const Json& value) { return value.at("kind") != "exception"; },
        [](Json& item, const Mount& a) {
            if (!item.contains("kind")) {
                item["kind"] = "mount";
            }
            item["x"] = a.position.x;
            item["y"] = a.position.y;
        });
    patchRecords(
        raw, "foundationBeds", beds, [](const Json&) { return true; },
        [](Json& item, const FoundationBed& bed) {
            item["left"] = bed.left;
            item["right"] = bed.right;
            item["top"] = bed.top;
            item["depth"] = bed.depth;
        });
    if (!authored.reservations.empty() || raw.contains("environment")) {
        patchRecords(raw["environment"], "reservations", authored.reservations, activeReservation,
                     [&](Json& item, const organic::Reservation& r) {
                         if (!item.contains("kind")) {
                             item["kind"] = "GameplayClearance";
                             item["layer"] = "gameplay";
                         }
                         const auto layer = reservationLayers.find(r.id);
                         if (layer != reservationLayers.end() &&
                             (layer->second != "gameplay" || item.contains("layer"))) {
                             item["layer"] = layer->second;
                         } else if (layer == reservationLayers.end() && item.contains("layer")) {
                             item["layer"] = "gameplay";
                         }
                         auto& b = item["bounds"];
                         b["left"] = r.bounds.left;
                         b["right"] = r.bounds.right;
                         b["top"] = r.bounds.top;
                         b["bottom"] = r.bounds.bottom;
                     });
    }
    if (hasArchitecture() && (!regions.empty() || raw.contains("environment"))) {
        std::set<Id> aside;
        for (const auto& region : regionsAside) {
            aside.insert(region.id);
        }
        patchRecords(
            raw["environment"], "areas", regions,
            [&](const Json& item) { return !aside.contains(owner(item)); },
            [](Json& item, const architecture::Region& r) {
                const bool fresh = !item.contains("bounds");
                auto& b = item["bounds"];
                b["left"] = r.bounds.left;
                b["right"] = r.bounds.right;
                b["top"] = r.bounds.top;
                b["bottom"] = r.bounds.bottom;
                if (r.envelope) {
                    auto& envelope = item["roomEnvelopeV1"];
                    if (envelope.is_null()) {
                        envelope = Json::object();
                    }
                    if (!r.envelope->organicContours || envelope.contains("organicContours")) {
                        envelope["organicContours"] = r.envelope->organicContours;
                    }
                    if (r.envelope->organicStrength != 1. || envelope.contains("organicStrength")) {
                        envelope["organicStrength"] = r.envelope->organicStrength;
                    }
                    envelope.erase("depthM"); // every room is as deep (roomDepthM)
                    const auto& shape = r.envelope->shape;
                    if (shape != architecture::RoomShape{}) {
                        auto& record = envelope["shape"];
                        record = Json::object();
                        record["preset"] = shape.preset;
                        auto put = [&](const char* key, double value) {
                            if (value != 0.) {
                                record[key] = value;
                            }
                        };
                        put("leftLeanM", shape.leftLeanM);
                        put("rightLeanM", shape.rightLeanM);
                        put("leftBowM", shape.leftBowM);
                        put("rightBowM", shape.rightBowM);
                        put("roofRiseM", shape.roofRiseM);
                        put("roofCurveM", shape.roofCurveM);
                        put("roofAsymmetry", shape.roofAsymmetry);
                        put("cornerRadiusM", shape.cornerRadiusM);
                        put("floorRiseM", shape.floorRiseM);
                        put("floorBowM", shape.floorBowM);
                        if (!shape.points.empty()) {
                            auto& points = record["points"] = Json::array();
                            for (const auto& point : shape.points) {
                                Json vertex{{"u", point.u}, {"v", point.v}};
                                if (point.smooth) {
                                    vertex["smooth"] = true;
                                }
                                points.push_back(std::move(vertex));
                            }
                        }
                    } else {
                        envelope.erase("shape");
                    }
                    for (auto&& [key, value] : {std::pair{"frame", frameJson(r.envelope->frame)},
                                                std::pair{"infill", infillJson(r.envelope->infill)}}) {
                        if (value.empty()) {
                            envelope.erase(key);
                        } else {
                            envelope[key] = value;
                        }
                    }
                    if (!r.envelope->passages.empty()) {
                        // Preserve extension fields on the same pair when editing another joint.
                        auto prior = envelope.value("passages", Json::array());
                        auto& joints = envelope["passages"] = Json::array();
                        for (const auto& joint : r.envelope->passages) {
                            const auto peer = idText(joint.peer);
                            const auto old = std::ranges::find_if(prior, [&](const auto& entry) {
                                return entry.at("peer") == peer && entry.at("side") == joint.side;
                            });
                            auto record = old == prior.end() ? Json::object() : *old;
                            record["peer"] = peer;
                            record["side"] = joint.side;
                            record["clearanceM"] = joint.clearanceM;
                            joints.push_back(std::move(record));
                        }
                    } else {
                        envelope.erase("passages");
                    }
                    auto& records = envelope["boundaries"];
                    if (records.is_null()) {
                        records = Json::object();
                    }
                    for (auto it = records.begin(); it != records.end();) {
                        if (!r.envelope->boundaries.contains(it.key())) {
                            it = records.erase(it);
                        } else {
                            ++it;
                        }
                    }
                    for (const auto& [side, edit] : r.envelope->boundaries) {
                        auto& record = records[side];
                        if (record.is_null()) {
                            record = Json::object();
                        }
                        if (edit.lockOrigin) {
                            record["lockOrigin"] = {{"x", edit.lockOrigin->x}, {"y", edit.lockOrigin->y}};
                        } else {
                            record.erase("lockOrigin");
                        }
                        record.erase("riseM");
                        record.erase("bowM");
                        if (edit.expansionM >= 0. || record.contains("expansionM")) {
                            record["expansionM"] = edit.expansionM;
                        }
                        if (edit.junctionM >= 0. || record.contains("junctionM")) {
                            record["junctionM"] = edit.junctionM;
                        }
                        record["thicknessM"] = edit.thicknessM;
                        record["opening"] = edit.opening;
                        record["openingOffsetM"] = edit.openingOffsetM;
                        record["openingSizeM"] = edit.openingSizeM;
                        record["lockedProfile"] = Json::array();
                        for (auto p : edit.lockedProfile) {
                            record["lockedProfile"].push_back({{"x", p.x}, {"y", p.y}});
                        }
                    }
                } else {
                    item.erase("roomEnvelopeV1");
                }
                if (fresh || r.purpose != "auto" || item.contains("purpose")) {
                    item["purpose"] = r.purpose;
                }
                if (fresh || r.openness != "auto" || item.contains("openness")) {
                    item["openness"] = r.openness;
                }
                if (!r.layer.empty()) {
                    item["depthLayer"] = r.layer;
                } else {
                    item.erase("depthLayer");
                }
                if (!r.snap || item.contains("snap")) {
                    item["snap"] = r.snap;
                }
                if (r.reservationOnly || item.contains("reservationOnly")) {
                    item["reservationOnly"] = r.reservationOnly;
                }
                if (!r.constraints.empty() || item.contains("constraints")) {
                    item["constraints"] = r.constraints;
                }
            });
    }
    if (hasArchitecture() && !opaqueChoices &&
        (!fieldChoices.empty() || raw.contains("nativeFieldChoicesV1"))) {
        auto previous = raw.value("nativeFieldChoicesV1", Json::object());
        auto table = Json::object();
        for (const auto& id : opaqueChoiceIds) {
            table[idText(id)] = previous.at(idText(id));
        }
        for (const auto& [id, choice] : fieldChoices) {
            auto record = Json::object();
            if (!choice.lockedRole.empty()) {
                record["lock"] = choice.lockedRole;
            }
            if (choice.suppressOpening) {
                record["suppressOpening"] = true;
            }
            if (choice.variation) {
                record["variation"] = *choice.variation;
            }
            table[idText(id)] = std::move(record);
        }
        if (table.empty()) {
            raw.erase("nativeFieldChoicesV1");
        } else {
            raw["nativeFieldChoicesV1"] = std::move(table);
        }
    }
    if (hasArchitecture() && (!fieldCorrections.empty() || raw.contains("organicFields"))) {
        if (raw.contains("organicFields") && !raw.at("organicFields").is_object()) {
            ensure(fieldCorrections.empty(),
                   "Cannot merge field edits into an unsupported correction format");
            return raw.dump(2) + "\n";
        }
        auto& stored = raw["organicFields"];
        if (stored.is_null()) {
            stored = Json::object();
        }
        for (auto it = stored.begin(); it != stored.end();) {
            if (it.value().is_string()) {
                it = stored.erase(it);
            } else {
                ++it;
            }
        }

        for (const auto& [field, role] : fieldCorrections) {
            raw["organicFields"][idText(field)] = role;
        }
    }
    return raw.dump(2) + "\n";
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
