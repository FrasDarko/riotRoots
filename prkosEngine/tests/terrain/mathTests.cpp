// Checks the jsm:: math functions against fingerprints of their results.
//
//     terrain_math_tests prkosEngine/tests/fixtures/terrain/math-reference.json
//
// Every result must have the same 64 bits as the reference (any NaN equals any NaN). The fixture was
// recorded once from the JavaScript engine the generator was first written for (SpiderMonkey 140 on
// x86-64 Linux); jsm reproduces it with every compiler on every platform, which is what makes a terrain
// the same everywhere. It is not recorded again (see prkosEngine/procgen/terrain/DETERMINISM.md).
//
// The fixture does not store the inputs: per function and input range it holds a recipe, and this
// program generates the inputs from an integer generator. It then compares the count, an FNV-1a hash
// over all results, and the first results one by one, so that a mismatch names an input. The recipes
// below are those the fixture was recorded with: the same operations in the same order. They are one
// product and one sum each; this program must not be built with options that fuse them (the supported
// x86-64 builds do not).
#include "prkos/procgen/terrain/jsMath.hpp"

#include <nlohmann/json.hpp>

#include <bit>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <limits>
#include <map>
#include <sstream>
#include <string>
#include <vector>

using nlohmann::json;
using namespace prkos::terrain;

namespace {
int failures = 0;
void fail(const std::string& what) {
    if (++failures <= 30) {
        std::cerr << "FAIL " << what << '\n';
    }
}
/// A value of the fixture: a number, or one of the strings for what JSON cannot carry.
double decode(const json& value) {
    if (value.is_string()) {
        const auto text = value.get<std::string>();
        if (text == "-0") {
            return -0.0;
        }
        if (text == "Infinity") {
            return std::numeric_limits<double>::infinity();
        }
        if (text == "-Infinity") {
            return -std::numeric_limits<double>::infinity();
        }
        return std::numeric_limits<double>::quiet_NaN();
    }
    return value.get<double>();
}
bool same(double a, double b) {
    return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b) ||
           (std::isnan(a) && std::isnan(b));
}
std::string show(double value) {
    std::ostringstream text;
    text.precision(17);
    text << value << " (" << std::hex << std::bit_cast<std::uint64_t>(value) << ')';
    return text.str();
}

/// The input generator of the script: `state = (Math.imul(state, 1103515245) + 12345) >>> 0`.
struct Generator {
    std::uint32_t state;
    double next() {
        state = state * 1103515245u + 12345u;
        return state / 4294967296.0;
    }
};
/// One argument of a range: `["uniform", lo, hi]`, `["scaled", [scales], signed]`,
/// `["choice", [values]]`, `["integer", lo, hi]` or `["near", step, kmax, spread]`.
struct Recipe {
    std::string kind;
    std::vector<double> values;
    double a = 0, b = 0, c = 0;
    bool isSigned = false;

    explicit Recipe(const json& recipe) : kind(recipe[0].get<std::string>()) {
        if (kind == "scaled" || kind == "choice") {
            for (const auto& value : recipe[1]) {
                values.push_back(decode(value));
            }
            isSigned = kind == "scaled" && recipe[2].get<bool>();
        } else {
            a = decode(recipe[1]);
            b = decode(recipe[2]);
            c = kind == "near" ? decode(recipe[3]) : 0;
        }
    }
    double draw(Generator& random) const {
        if (kind == "uniform") {
            return a + (b - a) * random.next();
        }
        if (kind == "scaled") {
            const double scale =
                values[static_cast<size_t>(std::floor(random.next() * static_cast<double>(values.size())))];
            const double mantissa = 1 + random.next();
            const double sign = (isSigned && random.next() < 0.5) ? -1 : 1;
            return sign * mantissa * scale;
        }
        if (kind == "choice") {
            return values[static_cast<size_t>(
                std::floor(random.next() * static_cast<double>(values.size())))];
        }
        if (kind == "integer") {
            return std::floor(a + (b - a + 1) * random.next());
        }
        const double k =
            std::floor(random.next() * (2 * b + 1)) - b; // "near": a = step, b = kmax, c = spread
        const double offset = (random.next() - 0.5) * c;
        return k * a + offset;
    }
};

using Function = double (*)(double, double);
const std::map<std::string, Function> functions = {
    {"sin", [](double x, double) { return jsm::sin(x); }},
    {"cos", [](double x, double) { return jsm::cos(x); }},
    {"tan", [](double x, double) { return jsm::tan(x); }},
    {"atan", [](double x, double) { return jsm::atan(x); }},
    {"atan2", [](double y, double x) { return jsm::atan2(y, x); }},
    {"exp", [](double x, double) { return jsm::exp(x); }},
    {"log2", [](double x, double) { return jsm::log2(x); }},
    {"pow", [](double base, double exponent) { return jsm::pow(base, exponent); }},
    {"hypot", [](double x, double y) { return jsm::hypot(x, y); }},
};

/// FNV-1a over the 8 bytes of a double, low byte first; every NaN counts as 7ff8000000000000.
std::uint32_t mix(std::uint32_t hash, double value) {
    const std::uint64_t bits = std::isnan(value) ? 0x7ff8000000000000u : std::bit_cast<std::uint64_t>(value);
    for (int i = 0; i < 8; i++) {
        hash = (hash ^ static_cast<std::uint32_t>((bits >> (8 * i)) & 0xff)) * 0x01000193u;
    }
    return hash;
}
std::string hex8(std::uint32_t value) {
    std::ostringstream text;
    text << std::hex << value;
    return std::string(8 - text.str().size(), '0') + text.str();
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: terrain_math_tests <math-reference.json>\n";
        return 2;
    }
    std::ifstream file(argv[1]);
    const json ref = json::parse(file);

    std::map<std::string, long> inputs; // per function
    for (const auto& range : ref.at("ranges")) {
        const auto name = range.at("fn").get<std::string>();
        const std::string where = name + ", range \"" + range.at("name").get<std::string>() + "\"";
        const Function function = functions.at(name);
        std::vector<Recipe> recipes;
        for (const auto& recipe : range.at("args")) {
            recipes.emplace_back(recipe);
        }
        const auto& samples = range.at("samples");
        Generator random{range.at("seed").get<std::uint32_t>()};
        const long count = range.at("count").get<long>();
        std::uint32_t hash = 0x811c9dc5u;
        bool sampleFailed = false;
        for (long i = 0; i < count; i++) {
            const double x = recipes[0].draw(random);
            const double y = recipes.size() > 1 ? recipes[1].draw(random) : 0.0;
            const double result = function(x, y);
            hash = mix(hash, result);
            if (static_cast<size_t>(i) < samples.size()) {
                const auto& sample = samples[static_cast<size_t>(i)];
                const bool inputsMatch =
                    same(x, decode(sample[0])) && (recipes.size() < 2 || same(y, decode(sample[1])));
                if (!inputsMatch) {
                    fail(where + ": input " + std::to_string(i) + " is generated differently, " + show(x) +
                         ", " + show(y) + " instead of " + sample.dump());
                    sampleFailed = true;
                } else if (!same(result, decode(sample.back()))) {
                    fail(where + ": " + name + "(" + show(x) + (recipes.size() > 1 ? ", " + show(y) : "") +
                         ") = " + show(result) + ", reference " + show(decode(sample.back())));
                    sampleFailed = true;
                }
            }
        }
        if (hex8(hash) != range.at("hash").get<std::string>() && !sampleFailed) {
            fail(where + ": the first " + std::to_string(samples.size()) +
                 " results match, but the hash over all " + std::to_string(count) + " is " + hex8(hash) +
                 ", reference " + range.at("hash").get<std::string>() +
                 " (raise SAMPLES in mathReference.js to find the input)");
        }
        inputs[name] += count;
    }
    long specials = 0;
    for (const auto& row : ref.at("special")) {
        const auto name = row[0].get<std::string>();
        const double x = decode(row[1][0]);
        const double y = row[1].size() > 1 ? decode(row[1][1]) : 0.0;
        const double result = functions.at(name)(x, y);
        if (!same(result, decode(row[2]))) {
            fail(name + row[1].dump() + " = " + show(result) + ", reference " + row[2].dump());
        }
        specials++;
    }
    if (failures) {
        std::cerr << failures << " failure(s)\n";
        return 1;
    }
    for (const auto& [name, count] : inputs) {
        std::cout << name << ": " << count << " results identical to the reference\n";
    }
    std::cout << specials << " special values identical to the reference\n";
    return 0;
}
