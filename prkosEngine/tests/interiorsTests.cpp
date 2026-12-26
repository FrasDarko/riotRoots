// The insides of buildings (prkos/procgen/interiors): what the survey says of rooms and tunnels, and the
// lights a plan hangs in them: each where its rule says, in free space, the same every time.
//
//     interiors_tests survey|lights|plan <default.json>
#include "prkos/procgen/interiors/lightLayout.hpp"
#include "prkos/procgen/interiors/lightPlan.hpp"
#include "prkos/procgen/interiors/survey.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace prkos::interiors;
using prkos::Id;
using prkos::WorldPoint;
namespace bd = prkos::buildings;

void require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}
bool near(double a, double b, double by) {
    return std::abs(a - b) <= by;
}

/// A tall hall with a platform and a window; right of it a low corridor; a cellar in the rock under the hall,
/// with a hatch between them; a tunnel down from the cellar; and a glass house standing apart.
struct House {
    std::vector<bd::Room> rooms{{u"hall", {0, 16, -10, 0}},
                                {u"corridor", {16, 28, -3.2, 0}},
                                {u"cellar", {0, 12, 0, 5}},
                                {u"glass", {40, 60, -7, 0}},
                                {u"shed", {28, 34, -5, 0}}};
    std::vector<bd::Tunnel> tunnels{{u"drift", {{{12, 5}}, {{22, 9}}, {{22, 20}}, {{34, 20}}}}};
    std::vector<bd::Platform> platforms{{.id = u"deck", .points = {{3, -4.5}, {8, -4.5}}}};
    std::vector<bd::Opening> openings{{bd::OpeningKind::Hatch, u"hall", u"cellar"}};
    std::vector<RoomUse> uses{{u"shed", Use::PowerPlant}, {u"gone", Use::Greenhouse}};
    bd::Style style;
    std::vector<bd::Building> built;

    static bool rock(WorldPoint p) {
        return p.y > .1;
    }
    House() {
        rooms[0].windows.push_back(bd::windowOf(bd::WindowKind::Plain, {9, 13, -6, -2}));
        rooms[3].windows.push_back(bd::windowOf(bd::WindowKind::Mosaic, {42, 58, -7, -6}, true));
        bd::Surroundings around;
        around.rock = rock;
        built = bd::generate(rooms, style, openings, {}, tunnels, platforms, around);
    }
    std::vector<Space> survey() const {
        return prkos::interiors::survey(
            {.rooms = rooms, .tunnels = tunnels, .style = style, .built = built, .rock = rock, .uses = uses});
    }
    /// Whether a point lies in the cast structure.
    bool solid(WorldPoint p) const {
        return std::ranges::any_of(built, [&](const auto& building) {
            bool in = false;
            for (const auto& ring : building.section) {
                in ^= prkos::insidePolygon(p, ring.ring);
            }
            return in;
        });
    }
};
const Space& spaceOf(const std::vector<Space>& spaces, const Id& id) {
    const auto found = std::ranges::find(spaces, id, &Space::id);
    require(found != spaces.end(), "there is no " + prkos::idText(id));
    return *found;
}
std::vector<const Run*> runsOf(const Space& space, Along along) {
    std::vector<const Run*> found;
    for (const Run& run : space.runs) {
        if (run.along == along) {
            found.push_back(&run);
        }
    }
    return found;
}

void surveyed() {
    const House house;
    const auto spaces = house.survey();
    require(spaces.size() == 6 && spaces.front().id == u"hall" && spaces.back().id == u"drift",
            "every room, then every tunnel");
    const std::map<Id, Use> uses{{u"hall", Use::Room},       {u"corridor", Use::Passage},
                                 {u"cellar", Use::Room},     {u"glass", Use::Greenhouse},
                                 {u"shed", Use::PowerPlant}, {u"drift", Use::Passage}};
    for (const Space& space : spaces) {
        const std::string name = prkos::idText(space.id);
        require(space.use == uses.at(space.id), name + " is for something else");
        require(space.buried == (space.id == u"cellar" || space.id == u"drift"),
                name + " lies elsewhere under the ground");
        require(space.windowed == (space.id == u"hall" || space.id == u"glass"), name + "'s windows");
        require(near(space.backM, 1.91, .01), name + "'s rear wall");
        require(runsOf(space, Along::Ceiling).size() == 1 && runsOf(space, Along::Floor).size() == 1,
                name + " has one ceiling and one floor");
        for (const Run& run : space.runs) {
            for (std::size_t k = 0; k < run.spots.size(); ++k) {
                const auto& [at, alongM, clearM] = run.spots[k];
                const double way = run.along == Along::Floor || run.along == Along::Roof ? -1 : 1;
                require(run.along == Along::Shaft || (!house.solid({at.x, at.y + way * .05}) &&
                                                      house.solid({at.x, at.y - way * .05}) &&
                                                      !house.solid({at.x, at.y + way * (clearM - .05)})),
                        name + ": the place at " + std::to_string(at.x) + ", " + std::to_string(at.y) +
                            " does not lie on what it goes along");
                require(k == 0 || alongM > run.spots[k - 1].alongM, name + ": places out of order");
            }
        }
    }
    const Space& hall = spaceOf(spaces, u"hall");
    const auto decks = runsOf(hall, Along::Platform);
    require(decks.size() == 1 && near(decks.front()->spots.front().at.y, -4.1, .05) &&
                near(decks.front()->spots.back().alongM - decks.front()->spots.front().alongM, 5, .6),
            "the underside of the platform");
    require(hall.panels.size() == 1 && hall.panels.front().left > 8 && hall.panels.front().right < 14,
            "the hall's window takes up its rear wall");
    const auto shaft = runsOf(spaceOf(spaces, u"drift"), Along::Shaft);
    require(shaft.size() == 1 && near(shaft.front()->spots.front().at.x, 22, 1e-9), "the tunnel's shaft");
    const auto roof = runsOf(spaceOf(spaces, u"glass"), Along::Roof);
    require(roof.size() == 1 && near(roof.front()->spots.front().at.y, -7.2, .5) &&
                roof.front()->spots.front().clearM > 10,
            "the sky over the roof window");
    const auto shared = [&](const Id& a, const Id& b) -> const Way* {
        for (const Way& way : spaceOf(spaces, a).ways) {
            for (const Way& other : spaceOf(spaces, b).ways) {
                if (way.number == other.number) {
                    return &way;
                }
            }
        }
        return nullptr;
    };
    require(shared(u"hall", u"corridor") && shared(u"hall", u"corridor")->upright, "the door of the hall");
    require(shared(u"hall", u"cellar") && !shared(u"hall", u"cellar")->upright, "the hatch in its floor");
    require(shared(u"cellar", u"drift") && !shared(u"corridor", u"cellar"), "the way into the tunnel");
    require(house.survey() == spaces, "measured twice, the same");
}

LightPlan planOf(const std::string& rule, const std::string& light = R"({"shape": "point"})") {
    return LightPlan::parse(R"({"lights": {"lamp": )" + light +
                            R"(}, "rules": [{"name": "it", "light": "lamp", )" + rule + "}]}");
}
void lit() {
    const House house;
    const auto spaces = house.survey();
    const auto hang = [&](const std::string& rule, const std::string& light = R"({"shape": "point"})") {
        const auto lights = layOutLights(spaces, planOf(rule, light));
        for (const auto& each : lights) {
            for (const double end : {-.5, 0., .5}) {
                require(!house.solid({each.at.x + end * each.light.lengthM, each.at.y}),
                        prkos::idText(each.id) + " hangs in the structure");
            }
        }
        return lights;
    };
    const std::string strip = R"({"shape": "strip", "lengthM": 1.6})";

    auto lights = hang(R"("place": "ceiling", "rooms": {"uses": ["passage"], "underGround": false},
                          "everyM": 4, "offsetM": 0.6)",
                       strip);
    require(lights.size() == 3 && lights[1].id == u"corridor/it/2" && near(lights[1].at.x, 22, .2) &&
                near(lights[1].at.x - lights[0].at.x, 4, .5),
            "three lights evenly under the corridor's ceiling");
    require(hang(R"("place": "ceiling", "rooms": {"uses": ["passage"], "underGround": false},
                    "everyM": 100)")
                    .size() == 1,
            "at least one light in a room");
    require(hang(R"("place": "ceiling", "rooms": {"uses": ["passage"]}, "leastM": 100)").empty(),
            "none along a ceiling that is too short");
    require(hang(R"("place": "ceiling", "rooms": {"heightM": [50, 60]})").empty(), "no such room, no light");

    lights = hang(R"("place": "platforms", "offsetM": 0.5, "depthM": 9)");
    require(lights.size() == 1 && near(lights.front().at.y, -3.6, .05) &&
                lights.front().depthM < spaces.front().backM,
            "one under the platform, no deeper than the rear wall");

    lights = hang(R"("place": "rearWall", "rooms": {"heightM": [9, 20]}, "everyM": 4, "offsetM": 3)", strip);
    const auto& window = spaces.front().panels.front();
    require(lights.size() >= 2 && std::ranges::all_of(lights,
                                                      [&](const PlacedLight& l) {
                                                          return near(l.at.y, -3, .05) &&
                                                                 (l.at.x + .8 < window.left ||
                                                                  l.at.x - .8 > window.right);
                                                      }),
            "on the wall beside the window");

    lights = hang(R"("place": "shafts", "everyM": 4)");
    require(lights.size() == 3 && near(lights[0].at.x, 22, 1e-9) && lights[2].at.y > lights[0].at.y + 6,
            "down the shaft");

    lights = hang(R"("place": "openings", "everyM": 0.5, "offsetM": 0.5)");
    std::size_t ways = 0;
    for (const Space& space : spaces) {
        for (const Way& way : space.ways) {
            ways = std::max(ways, way.number + 1);
        }
    }
    require(ways >= 4 && lights.size() == ways, "one light for each opening, though two rooms share it");
    require(hang(R"("place": "openings", "everyM": 100)").size() == 1, "and none near another");

    // One doorway of the cellar has its light, so of all the rooms only those without one get the last
    // rule's.
    const auto last =
        layOutLights(spaces, LightPlan::parse(R"({"lights": {"lamp": {"shape": "point"}}, "rules": [
        {"name": "last", "light": "lamp", "place": "ceiling", "rooms": {"unlit": true}, "everyM": 1000},
        {"name": "door", "light": "lamp", "place": "openings", "rooms": {"heightM": [4.9, 5.1], "underGround": true},
         "everyM": 0.5}]})"));
    require(std::ranges::none_of(last, [](const PlacedLight& l) { return l.id == u"cellar/last/1"; }) &&
                std::ranges::none_of(last, [](const PlacedLight& l) { return l.id == u"drift/last/1"; }) &&
                std::ranges::count_if(last, [](const PlacedLight& l) { return l.id == u"glass/last/1"; }) ==
                    1,
            "the last rule lights what is dark after all others, and nothing else");

    lights = hang(R"("place": "roofWindows", "everyM": 6, "offsetM": 3)", R"({"shape": "cone"})");
    require(lights.size() == 3 && lights.front().at.y < -9.5, "over the roof window, outdoors");
    require(layOutLights(spaces, planOf(R"("place": "openings")")) ==
                layOutLights(spaces, planOf(R"("place": "openings")")),
            "laid out twice, the same");
}

void planned(const std::string& file) {
    const auto plan = LightPlan::load(file);
    require(!plan.lights.empty() && !plan.rules.empty(), "the default plan says something");
    const auto refused = [](const std::string& json, const std::string& why) {
        try {
            LightPlan::parse(json);
        } catch (const std::invalid_argument& error) {
            require(std::string(error.what()).find(why) != std::string::npos,
                    "'" + std::string(error.what()) + "' does not say " + why);
            return;
        }
        throw std::runtime_error("read although " + why + ": " + json);
    };
    const std::string lamp = R"("lights": {"lamp": {"shape": "point"}})";
    refused("{", "parse error");
    refused(R"({"lights": {"lamp": {"shape": "ball"}}})", "point, strip, cone");
    refused(R"({"lights": {"lamp": {"shape": "point", "strength": -1}}})", "light \"lamp\" \"strength\"");
    refused(R"({"lights": {"lamp": {"shape": "point", "lengthM": 1}}})", "\"lengthM\"");
    refused("{" + lamp + R"(, "rules": [{"name": "a", "light": "lamb", "place": "ceiling"}]})", "\"lamb\"");
    refused("{" + lamp + R"(, "rules": [{"name": "a", "light": "lamp", "place": "sky"}]})", "ceiling");
    refused("{" + lamp + R"(, "rules": [{"name": "a", "light": "lamp", "place": "ceiling", "evryM": 3}]})",
            "rule \"a\" has no \"evryM\"");
    refused("{" + lamp + R"(, "rules": [{"name": "a", "light": "lamp", "place": "ceiling",
                                          "rooms": {"uses": ["cellar"]}}]})",
            "greenhouse");
    refused("{" + lamp + R"(, "rules": [{"name": "a", "light": "lamp", "place": "ceiling"},
                                         {"name": "a", "light": "lamp", "place": "shafts"}]})",
            "two rules");
    for (const Use use : {Use::Room, Use::Passage, Use::Greenhouse, Use::PowerPlant}) {
        require(useOfName(nameOf(use)) == use, "a use goes by its name");
    }
}
} // namespace

int main(int count, char** arguments) {
    const std::string part = count > 1 ? arguments[1] : "";
    try {
        if (part == "survey") {
            surveyed();
        } else if (part == "lights") {
            lit();
        } else if (part == "plan" && count > 2) {
            planned(arguments[2]);
        } else {
            throw std::runtime_error("usage: interiors_tests survey|lights|plan <default.json>");
        }
    } catch (const std::exception& error) {
        std::fprintf(stderr, "FAILED %s\n", error.what());
        return 1;
    }
    std::printf("ok\n");
}
