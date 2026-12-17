#include "prkos/level/constructionIslands.hpp"
#include <algorithm>
#include <fstream>
#include <iostream>
#include <nlohmann/json.hpp>

namespace {
using namespace prkos;
using Json = nlohmann::json;
Json points(const organic::Ring& ring) {
    auto result = Json::array();
    for (auto p : ring) {
        result.push_back({{"x", p.x}, {"y", p.y}});
    }
    return result;
}
Json snapshot(const ConstructionIslands& islands) {
    Json buildings = Json::array(), reasons = Json::array(), joins = Json::array();
    auto record = [&](const auto& d) { reasons.push_back({idText(d.owner), d.reason}); };
    for (const auto& d : islands.openRoutes()) {
        record(d);
    }
    for (const auto& [id, site] : islands.architectureSites()) {
        for (const auto& d : site.plan->decisions) {
            record(d);
        }
        for (const auto& h : site.plan->buildings) {
            for (const auto& e : h.entrances) {
                joins.push_back({{"connection", idText(e.connection)},
                                 {"building", idText(h.id)},
                                 {"route", idText(e.route)},
                                 {"root", idText(e.root)},
                                 {"receiver", idText(e.receiver)},
                                 {"x", e.point.x},
                                 {"y", e.point.y}});
            }
            auto roots = Json::array(), dividers = Json::array(), panels = Json::array();
            for (const auto& root : h.roots) {
                roots.push_back(idText(root.id));
            }
            for (const auto& divider : h.dividers) {
                dividers.push_back(idText(divider.id));
            }
            for (const auto& panel : h.panels) {
                auto bearings = Json::array();
                for (const auto& key : panel.roots) {
                    bearings.push_back(idText(key));
                }
                panels.push_back({{"id", idText(panel.id)},
                                  {"room", idText(panel.room)},
                                  {"role", panel.role},
                                  {"reason", panel.reason},
                                  {"mount", idText(panel.mount)},
                                  {"roots", bearings},
                                  {"target", idText(panel.target)},
                                  {"outline", points(panel.outline)},
                                  {"rim", points(panel.rim)}});
            }
            buildings.push_back({{"id", idText(h.id)},
                                 {"roof", points(h.roof)},
                                 {"floor", points(h.floor)},
                                 {"roots", roots},
                                 {"dividers", dividers},
                                 {"panels", panels}});
        }
    }
    return {{"buildings", buildings}, {"reasons", reasons}, {"joins", joins}};
}
void normalize(Json& value) {
    if (value.contains("joins")) {
        auto& list = value.at("joins").get_ref<Json::array_t&>();
        std::sort(list.begin(), list.end(), [](const Json& a, const Json& b) { return a.dump() < b.dump(); });
    }
    auto& reasons = value.at("reasons").get_ref<Json::array_t&>();
    std::sort(reasons.begin(), reasons.end(),
              [](const Json& a, const Json& b) { return a.dump() < b.dump(); });
    auto& buildings = value.at("buildings").get_ref<Json::array_t&>();
    std::sort(buildings.begin(), buildings.end(), [](const Json& a, const Json& b) {
        return a.at("id").get<std::string>() < b.at("id").get<std::string>();
    });
}
void compare(const Json& a, const Json& b, const std::string& path) {
    if (a == b || (a.is_number() && b.is_number() && std::abs(a.get<double>() - b.get<double>()) < 1e-8)) {
        return;
    }
    if (a.is_object() && b.is_object() && a.size() == b.size()) {
        for (auto it = b.begin(); it != b.end(); ++it) {
            compare(a.at(it.key()), it.value(), path + "/" + it.key());
        }
        return;
    }
    if (a.is_array() && b.is_array() && a.size() == b.size()) {
        for (size_t i = 0; i < b.size(); ++i) {
            compare(a[i], b[i], path + "/" + std::to_string(i));
        }
        return;
    }
    throw std::runtime_error(path + " actual " + a.dump().substr(0, 220) + " expected " +
                             b.dump().substr(0, 220));
}
} // namespace
int main(int argc, char** argv) {
    if (argc != 2) {
        return 2;
    }
    std::ifstream file(argv[1]);
    Json cases = Json::parse(file);
    size_t failures = 0;
    for (auto& [name, fixture] : cases.items()) {
        try {
            auto doc = LevelDocument::parse(fixture.at("doc").dump());
            ConstructionIslands islands;
            islands.update(doc);
            auto actual = snapshot(islands);
            Json expected = fixture;
            expected.erase("doc");
            if (!expected.contains("joins")) {
                actual.erase("joins");
            }
            normalize(actual);
            normalize(expected);
            compare(actual, expected, name);
            if (name == "connection") {
                const auto& primary = islands.assemblies().begin()->second;
                const auto finishes = primary.landingFinishes;
                if (!finishes || finishes->size() != 2) {
                    throw std::runtime_error("Both confirmed landings must dress the primary casting");
                }
                const auto plan = islands.architectureSites().begin()->second.plan;
                doc.fieldCorrections[plan->buildings.front().panels.front().id] = "solid";
                islands.update(doc);
                if (islands.assemblies().begin()->second.landingFinishes != finishes) {
                    throw std::runtime_error("A facade correction replaced unchanged landing fittings");
                }
            }
            // Re-evaluating one plane can change sightlines, but an unchanged neighbor must retain its GPU
            // identity.
            if (name == "rear") {
                const auto& sites = islands.architectureSites();
                auto initial = sites.begin()->second.plan;
                const auto& edited = initial->buildings.front();
                doc.fieldCorrections[edited.panels.front().id] = "solid";
                auto update = islands.update(doc);
                const auto after = sites.begin()->second.plan;
                if (update.generated || update.architecture.framesBuilt ||
                    after->buildings.front().meshIdentity == edited.meshIdentity ||
                    after->buildings.back().meshIdentity != initial->buildings.back().meshIdentity) {
                    throw std::runtime_error(
                        "A field correction replaced an unrelated mesh or primary casting");
                }
            }
            if (name == "04-hala-37") {
                auto original = islands.assemblies().begin()->second.world;
                architecture::Region shaft;
                shaft.id = u"Vertical route";
                shaft.bounds = {-3, 3, -21, 5};
                shaft.reservationOnly = true;
                shaft.constraints = {"route", "keep-open"};
                doc.regions.push_back(shaft);
                auto update = islands.update(doc);
                if (update.generated || islands.assemblies().begin()->second.world != original) {
                    throw std::runtime_error("Sky reservation replaced gameplay geometry");
                }
                for (const auto& [key, site] : islands.architectureSites()) {
                    if (site.plan->buildings.size() != 2) {
                        throw std::runtime_error(
                            "Protected shaft must separate the two supported roof spans");
                    }
                    for (const auto& h : site.plan->buildings) {
                        if (h.bounds.right > shaft.bounds.left && h.bounds.left < shaft.bounds.right) {
                            throw std::runtime_error("Roof crosses protected vertical route");
                        }
                    }
                }
                // An outdoor room can explicitly reserve the same shaft as its implicit sky rule.
                // A duplicate ID must not reach the roof solver or report two reservations.
                doc.regions.back().reservationOnly = false;
                doc.regions.back().purpose = "exterior";
                doc.regions.back().bounds = {-3, 3, -12, -4};
                islands.update(doc);
                size_t cuts = 0;
                for (const auto& entry : islands.architectureSites()) {
                    for (const auto& decision : entry.second.plan->decisions) {
                        cuts += decision.reason == "reservation" && decision.source == shaft.id;
                    }
                }
                if (cuts != 1) {
                    throw std::runtime_error("The same authored sky reservation must be counted once");
                }
            }
            auto repeated = islands.update(LevelDocument::parse(doc.serialize()));
            if (repeated.generated || repeated.architecture.generated) {
                throw std::runtime_error(name + " invalidated on round trip");
            }
        } catch (const std::exception& e) {
            std::cerr << name << " " << e.what() << "\n";
            ++failures;
        }
    }
    std::cout << cases.size() - failures << "/" << cases.size() << " locked architectural cases matched\n";
    return failures ? 1 : 0;
}
