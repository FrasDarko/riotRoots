#include "prkos/procgen/interiors/lightPlan.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <utility>

namespace prkos::interiors {
namespace {
using Json = nlohmann::ordered_json; // the lights stay in the order of the file

template <typename Value, std::size_t n> using Names = std::array<std::pair<std::string_view, Value>, n>;
constexpr Names<Use, 4> uses{{{"room", Use::Room},
                              {"passage", Use::Passage},
                              {"greenhouse", Use::Greenhouse},
                              {"powerPlant", Use::PowerPlant}}};
constexpr Names<LightShape, 3> shapes{
    {{"point", LightShape::Point}, {"strip", LightShape::Strip}, {"cone", LightShape::Cone}}};
constexpr Names<Place, 6> places{{{"ceiling", Place::Ceiling},
                                  {"platforms", Place::Platforms},
                                  {"rearWall", Place::RearWall},
                                  {"shafts", Place::Shafts},
                                  {"openings", Place::Openings},
                                  {"roofWindows", Place::RoofWindows}}};

/// One object of the file: every field read is ticked off, and one left over is a mistake.
class Fields {
public:
    Fields(const Json& from, std::string called) : object(from), name(std::move(called)) {
        ensure(object.is_object(), "must be an object");
    }
    /// @throws std::invalid_argument when a field was not read.
    void end() const {
        for (const auto& [key, value] : object.items()) {
            ensure(std::ranges::find(read, key) != read.end(), "has no \"" + key + "\"");
        }
    }
    const Json* find(const char* key) {
        read.emplace_back(key);
        return object.contains(key) ? &object.at(key) : nullptr;
    }
    void number(const char* key, double& value, double least, double most) {
        if (const Json* found = find(key)) {
            ensure(found->is_number(), std::string("\"") + key + "\" must be a number");
            value = found->get<double>();
            ensure(std::isfinite(value) && value >= least && value <= most,
                   std::string("\"") + key + "\" must lie from " + brief(least) + " to " + brief(most));
        }
    }
    void range(const char* key, std::array<double, 2>& value) {
        if (const Json* found = find(key)) {
            ensure(found->is_array() && found->size() == 2 && found->at(0).is_number() &&
                       found->at(1).is_number() && found->at(0) <= found->at(1),
                   std::string("\"") + key + "\" must be two numbers, the smaller first");
            value = {found->at(0).get<double>(), found->at(1).get<double>()};
        }
    }
    void flag(const char* key, std::optional<bool>& value) {
        if (const Json* found = find(key)) {
            ensure(found->is_boolean(), std::string("\"") + key + "\" must be true or false");
            value = found->get<bool>();
        }
    }
    template <typename Value, std::size_t n>
    Value choice(const Json& of, const char* key, const Names<Value, n>& names) const {
        const std::string text = of.is_string() ? of.get<std::string>() : std::string();
        std::string all;
        for (const auto& [known, value] : names) {
            if (known == text) {
                return value;
            }
            all += (all.empty() ? "" : ", ") + std::string(known);
        }
        ensure(false, std::string("\"") + key + "\" must be one of: " + all);
        return {};
    }
    std::string text(const char* key) {
        const Json* found = find(key);
        ensure(found && found->is_string() && !found->get<std::string>().empty(),
               std::string("needs a \"") + key + "\"");
        return found->get<std::string>();
    }
    void ensure(bool test, const std::string& what) const {
        if (!test) {
            throw std::invalid_argument("Light plan: " + name + " " + what);
        }
    }

private:
    static std::string brief(double value) {
        return Json(value).dump();
    }
    const Json& object;
    std::string name;
    std::vector<std::string> read;
};

Light lightFrom(const std::string& name, const Json& record) {
    Fields in(record, "light \"" + name + "\"");
    Light light{.name = name};
    const Json* shape = in.find("shape");
    in.ensure(shape, "needs a \"shape\"");
    light.shape = in.choice(*shape, "shape", shapes);
    if (const Json* colour = in.find("colour")) {
        in.ensure(
            colour->is_array() && colour->size() == 3 &&
                std::ranges::all_of(*colour, [](const Json& c) { return c.is_number() && c >= 0 && c <= 1; }),
            "\"colour\" must be three numbers from 0 to 1");
        light.colour = {colour->at(0).get<float>(), colour->at(1).get<float>(), colour->at(2).get<float>()};
    }
    in.number("strength", light.strength, 0, 1000);
    in.number("reachM", light.reachM, .1, 20);
    in.number("radiusM", light.radiusM, .01, 1);
    in.number("fogShare", light.fogShare, 0, 1);
    if (light.shape == LightShape::Strip) {
        light.lengthM = 1.6;
        in.number("lengthM", light.lengthM, .1, 2 * light.reachM);
    }
    if (light.shape == LightShape::Cone) {
        in.number("openingDeg", light.openingDeg, 1, 170);
        in.number("headingDeg", light.headingDeg, -360, 360);
        in.number("intoDepthDeg", light.intoDepthDeg, -90, 90);
        in.number("hoodM", light.hoodM, 0, 3);
    }
    in.end();
    return light;
}
Rule ruleFrom(const Json& record, std::size_t index) {
    const std::string called = record.is_object() && record.contains("name") && record.at("name").is_string()
                                   ? "\"" + record.at("name").get<std::string>() + "\""
                                   : std::to_string(index + 1);
    Fields in(record, "rule " + called);
    Rule rule;
    rule.name = in.text("name");
    in.ensure(rule.name.find('/') == std::string::npos, "must have a name without \"/\"");
    rule.light = in.text("light");
    const Json* place = in.find("place");
    in.ensure(place, "needs a \"place\"");
    rule.place = in.choice(*place, "place", places);
    if (const Json* rooms = in.find("rooms")) {
        Fields of(*rooms, "rule " + called + ", rooms,");
        if (const Json* list = of.find("uses")) {
            of.ensure(list->is_array(), "\"uses\" must be a list");
            for (const Json& use : *list) {
                rule.rooms.uses.push_back(of.choice(use, "uses", uses));
            }
        }
        of.flag("underGround", rule.rooms.underGround);
        of.flag("windowed", rule.rooms.windowed);
        std::optional<bool> unlit;
        of.flag("unlit", unlit);
        rule.rooms.unlit = unlit.value_or(false);
        of.range("heightM", rule.rooms.heightM);
        of.range("widthM", rule.rooms.widthM);
        of.end();
    }
    in.number("everyM", rule.everyM, .5, 1000);
    in.number("leastM", rule.leastM, 0, 1000);
    in.number("offsetM", rule.offsetM, 0, 20);
    in.number("depthM", rule.depthM, -4, 20);
    in.end();
    return rule;
}
} // namespace

bool Rooms::fit(const Space& space) const {
    const double height = space.bounds.bottom - space.bounds.top,
                 width = space.bounds.right - space.bounds.left;
    return (uses.empty() || std::ranges::find(uses, space.use) != uses.end()) &&
           (!underGround || *underGround == space.buried) && (!windowed || *windowed == space.windowed) &&
           height >= heightM[0] && height <= heightM[1] && width >= widthM[0] && width <= widthM[1];
}

const Light& LightPlan::light(std::string_view name) const {
    const auto found = std::ranges::find(lights, name, &Light::name);
    if (found == lights.end()) {
        throw std::invalid_argument("Light plan: there is no light \"" + std::string(name) + "\"");
    }
    return *found;
}

LightPlan LightPlan::parse(std::string_view json) {
    Json record;
    try {
        record = Json::parse(json);
    } catch (const Json::parse_error& error) {
        throw std::invalid_argument(std::string("Light plan: ") + error.what());
    }
    LightPlan plan;
    Fields in(record, "the file");
    if (const Json* lights = in.find("lights")) {
        in.ensure(lights->is_object(), "\"lights\" must be an object");
        for (const auto& [name, light] : lights->items()) {
            plan.lights.push_back(lightFrom(name, light));
        }
    }
    if (const Json* rules = in.find("rules")) {
        in.ensure(rules->is_array(), "\"rules\" must be a list");
        for (const Json& item : *rules) {
            Rule rule = ruleFrom(item, plan.rules.size());
            in.ensure(std::ranges::find(plan.rules, rule.name, &Rule::name) == plan.rules.end(),
                      "has two rules \"" + rule.name + "\"");
            plan.light(rule.light); // there is one
            plan.rules.push_back(std::move(rule));
        }
    }
    in.end();
    return plan;
}
LightPlan LightPlan::load(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        throw std::runtime_error("Cannot open the light plan " + path.string());
    }
    const std::string text{std::istreambuf_iterator<char>(in), {}};
    try {
        return parse(text);
    } catch (const std::invalid_argument& error) {
        throw std::invalid_argument(path.filename().string() + ": " + error.what());
    }
}

std::optional<Use> useOfName(std::string_view name) {
    const auto found = std::ranges::find(uses, name, &std::pair<std::string_view, Use>::first);
    return found == uses.end() ? std::nullopt : std::optional(found->second);
}
std::string_view nameOf(Use use) {
    return std::ranges::find(uses, use, &std::pair<std::string_view, Use>::second)->first;
}
} // namespace prkos::interiors
