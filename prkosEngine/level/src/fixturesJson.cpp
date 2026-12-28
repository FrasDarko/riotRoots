#include "fixturesJson.hpp"

#include <algorithm>
#include <cstdio>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string>
#include <utility>

namespace prkos {
namespace {
using Json = nlohmann::json;
using namespace lightFixtures;

constexpr std::array<std::string_view, sideCount> sideNames{"left", "right", "ceiling", "floor"};
constexpr std::array<std::pair<const char*, double Shape::*>, 10> shapeNames{
    {{"size", &Shape::size},
     {"shape", &Shape::shape},
     {"variation", &Shape::variation},
     {"length", &Shape::length},
     {"spread", &Shape::spread},
     {"bend", &Shape::bend},
     {"forkAt", &Shape::forkAt},
     {"thick", &Shape::thick},
     {"wrap", &Shape::wrap},
     {"gravity", &Shape::gravity}}};

std::string text(const Colour& c) {
    char written[8];
    std::snprintf(written, sizeof written, "#%02X%02X%02X", c[0], c[1], c[2]);
    return written;
}
Colour colourFrom(const Json& object, const Colour& usual) {
    if (!object.contains("colour")) {
        return usual;
    }
    const auto written = object.at("colour").get<std::string>();
    unsigned r = 0, g = 0, b = 0;
    char more = 0;
    if (written.size() != 7 || std::sscanf(written.c_str(), "#%2x%2x%2x%c", &r, &g, &b, &more) != 3) {
        throw std::invalid_argument("A colour of a lamp must be text like #9A805D");
    }
    return {std::uint8_t(r), std::uint8_t(g), std::uint8_t(b)};
}
Id idIn(const Json& object, const char* key = "id") {
    return idFromText(object.at(key).get<std::string>());
}
/// A number of the file, which other than get() must be whole and in range.
std::uint32_t whole(const Json& value) {
    if (!value.is_number_unsigned() || value.get<std::uint64_t>() > UINT32_MAX) {
        throw std::invalid_argument("A seed or a generator of a lamp must be an unsigned 32-bit integer");
    }
    return value.get<std::uint32_t>();
}

Lamp lampFrom(const Json& record) {
    if (record.at("type") != "castGlass") {
        throw std::invalid_argument("Unknown kind of lamp");
    }
    Lamp lamp{.id = idIn(record), .room = idIn(record, "room")};
    lamp.generator = whole(record.at("generator"));
    if (lamp.generator != generatorVersion) {
        throw std::invalid_argument("A lamp was made by a generator this version does not have");
    }
    lamp.seed = whole(record.at("seed"));
    lamp.glassM = record.value("glassM", lamp.glassM);
    lamp.beforeWallM = record.value("beforeWallM", lamp.beforeWallM);
    for (const auto& mount : record.at("mounts")) {
        const auto side = std::ranges::find(sideNames, mount.at("side").get<std::string>());
        if (side == sideNames.end()) {
            throw std::invalid_argument("Unknown side of a room under a lamp");
        }
        lamp.mounts.push_back({idIn(mount), Side(side - sideNames.begin()), mount.at("at").get<double>()});
    }
    for (const auto& given : record.at("balloons")) {
        Balloon& balloon = lamp.balloons.emplace_back(Balloon{idIn(given), {}});
        for (const auto& held : given.at("contacts")) {
            Contact& contact = balloon.contacts.emplace_back(Contact{.id = idIn(held)});
            if (held.contains("mount")) {
                contact.mount = idIn(held, "mount");
            }
            if (held.contains("moveM")) {
                contact.moveM = {held.at("moveM").at("x"), held.at("moveM").at("y")};
            }
        }
    }
    if (record.contains("shape")) {
        for (const auto& [name, member] : shapeNames) {
            lamp.shape.*member = record.at("shape").value(name, lamp.shape.*member);
        }
    }
    if (record.contains("metal")) {
        const auto& metal = record.at("metal");
        lamp.metal = {colourFrom(metal, lamp.metal.colour), metal.value("metallic", lamp.metal.metallic),
                      metal.value("roughness", lamp.metal.roughness)};
    }
    if (record.contains("glass")) {
        const auto& glass = record.at("glass");
        lamp.glass = {colourFrom(glass, lamp.glass.colour), glass.value("roughness", lamp.glass.roughness),
                      glass.value("fresnel", lamp.glass.fresnel)};
    }
    if (record.contains("light")) {
        const auto& light = record.at("light");
        lamp.light = {light.value("on", lamp.light.on), light.value("power", lamp.light.power),
                      colourFrom(light, lamp.light.colour), light.value("strength", lamp.light.strength)};
    }
    lamp.supply = idIn(record, "supply");
    return lamp;
}
} // namespace

Json fixturesJson(const std::vector<Lamp>& lamps) {
    Json written = Json::array();
    for (const auto& lamp : lamps) {
        Json mounts = Json::array(), balloons = Json::array(), shape;
        for (const auto& mount : lamp.mounts) {
            mounts.push_back(
                {{"id", idText(mount.id)}, {"side", sideNames[std::size_t(mount.side)]}, {"at", mount.at}});
        }
        for (const auto& balloon : lamp.balloons) {
            Json contacts = Json::array();
            for (const auto& contact : balloon.contacts) {
                Json& held = contacts.emplace_back(Json{{"id", idText(contact.id)}});
                if (contact.mount) {
                    held["mount"] = idText(*contact.mount);
                }
                if (contact.moveM != WorldPoint{}) {
                    held["moveM"] = {{"x", contact.moveM.x}, {"y", contact.moveM.y}};
                }
            }
            balloons.push_back({{"id", idText(balloon.id)}, {"contacts", std::move(contacts)}});
        }
        for (const auto& [name, member] : shapeNames) {
            shape[name] = lamp.shape.*member;
        }
        written.push_back({{"id", idText(lamp.id)},
                           {"room", idText(lamp.room)},
                           {"type", "castGlass"},
                           {"generator", lamp.generator},
                           {"seed", lamp.seed},
                           {"glassM", lamp.glassM},
                           {"beforeWallM", lamp.beforeWallM},
                           {"mounts", std::move(mounts)},
                           {"balloons", std::move(balloons)},
                           {"shape", std::move(shape)},
                           {"metal",
                            {{"colour", text(lamp.metal.colour)},
                             {"metallic", lamp.metal.metallic},
                             {"roughness", lamp.metal.roughness}}},
                           {"glass",
                            {{"colour", text(lamp.glass.colour)},
                             {"roughness", lamp.glass.roughness},
                             {"fresnel", lamp.glass.fresnel}}},
                           {"light",
                            {{"on", lamp.light.on},
                             {"power", lamp.light.power},
                             {"colour", text(lamp.light.colour)},
                             {"strength", lamp.light.strength}}},
                           {"supply", idText(lamp.supply)}});
    }
    return {{"lamps", std::move(written)}};
}

std::vector<Lamp> fixturesFrom(const Json& block) {
    std::vector<Lamp> lamps;
    if (block.contains("lamps")) {
        for (const auto& record : block.at("lamps")) {
            lamps.push_back(lampFrom(record));
        }
    }
    return lamps;
}
} // namespace prkos
