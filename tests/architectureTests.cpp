#include "riot/constructionIslands.hpp"
#include <algorithm>
#include <fstream>
#include <iostream>
#include <nlohmann/json.hpp>

namespace {
using namespace riot;
using Json = nlohmann::json;
Json points(const organic::Ring& ring) {
    auto result = Json::array();
    for (auto p : ring)
        result.push_back({{"x", p.x}, {"y", p.y}});
    return result;
}
Json snapshot(const ConstructionIslands& islands) {
    Json buildings = Json::array(), reasons = Json::array();
    auto record = [&](const auto& d) { reasons.push_back({idText(d.owner), d.reason}); };
    for (const auto& d : islands.openRoutes())
        record(d);
    for (const auto& [id, site] : islands.architectureSites()) {
        for (const auto& d : site.plan->decisions)
            record(d);
        for (const auto& h : site.plan->buildings) {
            auto roots = Json::array(), dividers = Json::array(), panels = Json::array();
            for (const auto& root : h.roots)
                roots.push_back(idText(root.id));
            for (const auto& divider : h.dividers)
                dividers.push_back(idText(divider.id));
            for (const auto& panel : h.panels) {
                auto bearings = Json::array();
                for (const auto& key : panel.roots)
                    bearings.push_back(idText(key));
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
    return {{"buildings", buildings}, {"reasons", reasons}};
}
void normalize(Json& value) {
    auto& reasons = value.at("reasons").get_ref<Json::array_t&>();
    std::sort(reasons.begin(), reasons.end(),
              [](const Json& a, const Json& b) { return a.dump() < b.dump(); });
    auto& buildings = value.at("buildings").get_ref<Json::array_t&>();
    std::sort(buildings.begin(), buildings.end(), [](const Json& a, const Json& b) {
        return a.at("id").get<std::string>() < b.at("id").get<std::string>();
    });
}
void compare(const Json& a, const Json& b, const std::string& path) {
    if (a == b || (a.is_number() && b.is_number() && std::abs(a.get<double>() - b.get<double>()) < 1e-8))
        return;
    if (a.is_object() && b.is_object() && a.size() == b.size()) {
        for (auto it = b.begin(); it != b.end(); ++it)
            compare(a.at(it.key()), it.value(), path + "/" + it.key());
        return;
    }
    if (a.is_array() && b.is_array() && a.size() == b.size()) {
        for (size_t i = 0; i < b.size(); ++i)
            compare(a[i], b[i], path + "/" + std::to_string(i));
        return;
    }
    throw std::runtime_error(path + " actual " + a.dump().substr(0, 220) + " expected " +
                             b.dump().substr(0, 220));
}
} // namespace
int main(int argc, char** argv) {
    if (argc != 2)
        return 2;
    std::ifstream file(argv[1]);
    Json cases = Json::parse(file);
    size_t failures = 0;
    for (auto& [name, fixture] : cases.items())
        try {
            auto doc = LevelDocument::parse(fixture.at("doc").dump());
            ConstructionIslands islands;
            islands.update(doc);
            auto actual = snapshot(islands);
            Json expected = fixture;
            expected.erase("doc");
            normalize(actual);
            normalize(expected);
            compare(actual, expected, name);
            auto repeated = islands.update(LevelDocument::parse(doc.serialize()));
            if (repeated.generated || repeated.architecture.generated)
                throw std::runtime_error(name + " invalidated on round trip");
        } catch (const std::exception& e) {
            std::cerr << name << " " << e.what() << "\n";
            ++failures;
        }
    std::cout << cases.size() - failures << "/" << cases.size() << " locked architectural cases matched\n";
    return failures ? 1 : 0;
}
