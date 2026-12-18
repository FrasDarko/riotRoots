// engine.biped.tuning: every number of a default biped::Tuning against the prototype's motion.js tables, by
// name. The fixture holds the tables as the prototype's module has them at run time; bipedTuningFields.hpp
// (generated with tuning.hpp) names the member of each value. Every value of the fixture must be compared,
// and nothing else: a typo, a reordered row or a dropped key fails.
#include "bipedTuningFields.hpp"
#include "prkos/motion/biped/body.hpp"
#include "prkos/motion/biped/tuning.hpp"
#include "reference.hpp"

#include <map>
#include <set>
#include <string>

using namespace prkos;
using reference::Json;

namespace {

/// Every value of the fixture's tables by its path: `gait.batLow.v[0]`, `air.arms.ext.R[2]`.
void flatten(const Json& j, const std::string& path, std::map<std::string, const Json*>& out) {
    if (j.is_object()) {
        for (const auto& [key, value] : j.items()) {
            flatten(value, path.empty() ? key : path + "." + key, out);
        }
    } else if (j.is_array()) {
        for (std::size_t i = 0; i < j.size(); ++i) {
            flatten(j[i], path + "[" + std::to_string(i) + "]", out);
        }
    } else {
        out[path] = &j;
    }
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: biped_tuning_tests <biped-tuning-reference.json>\n");
        return 2;
    }
    reference::Check check(argv[1], 0);
    std::map<std::string, const Json*> expected;
    flatten(check.doc()["tables"], "", expected);
    const biped::Body body(biped::defaultBodySpec());
    const biped::Tuning tuning;

    std::set<std::string> seen;
    const auto find = [&](const char* path) -> const Json* {
        const auto it = expected.find(path);
        check.require(it != expected.end(), std::string("fixture has ") + path);
        check.require(seen.insert(path).second, std::string("compared once: ") + path);
        return it != expected.end() ? it->second : nullptr;
    };
    const auto compare = [&](const char* path, const auto& value) {
        using T = std::decay_t<decltype(value)>;
        const Json* e = find(path);
        if (e == nullptr) {
            return;
        }
        if constexpr (std::is_same_v<T, double>) {
            check.require(e->is_number(), std::string(path) + " is a number");
            check.near(value, *e, path);
        } else if constexpr (std::is_same_v<T, bool>) {
            check.equal(value, e->get<bool>(), path);
        } else if constexpr (std::is_same_v<T, biped::Bone>) {
            check.require(body.bone(value).id == e->get<std::string>(),
                          std::string(path) + " is " + e->dump());
        } else if constexpr (std::is_same_v<T, biped::Side>) {
            check.require((value == biped::Side::Right ? "R" : "L") == e->get<std::string>(),
                          std::string(path) + " is " + e->dump());
        } else {
            // An optional table that the prototype leaves null (`gait.batLow.aim`).
            check.require(e->is_null() && !value.has_value(), std::string(path) + " is unset");
        }
    };
    bipedTuningFields::visitTuning(tuning, compare);

    for (const auto& [path, value] : expected) {
        check.require(seen.contains(path), "Tuning has " + path);
    }
    return check.finish("engine.biped.tuning");
}
