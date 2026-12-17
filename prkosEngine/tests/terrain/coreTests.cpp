// Checks layer 0 of the terrain generator (random numbers, hashes, noise, ring helpers, number
// formatting) against fixed reference values.
//
//     terrain_core_tests prkosEngine/tests/fixtures/terrain/core-reference.json
//
// Everything must match bit for bit, the transcendental functions included. The values were recorded
// once from the JavaScript prototype the generator was first written in; they define these functions
// now and are not recorded again: a change of any of them changes every terrain (see
// prkosEngine/procgen/terrain/DETERMINISM.md).
#include "prkos/procgen/terrain/core.hpp"
#include "prkos/procgen/terrain/jsFormat.hpp"

#include <nlohmann/json.hpp>

#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>

using nlohmann::json;
using namespace prkos::terrain;

namespace {
int failures = 0;
void fail(const std::string& what) {
    if (++failures <= 30) {
        std::cerr << "FAIL " << what << '\n';
    }
}
bool same(double a, double b) {
    return std::memcmp(&a, &b, sizeof a) == 0 || (a == 0 && b == 0); // JSON cannot carry -0
}
void expect(double actual, const json& expected, const std::string& what) {
    const double want = expected.get<double>();
    if (!same(actual, want)) {
        std::ostringstream text;
        text.precision(17);
        text << what << ": got " << actual << ", reference " << want;
        fail(text.str());
    }
}
void expectAll(const std::vector<double>& actual, const json& expected, const std::string& what) {
    if (actual.size() != expected.size()) {
        fail(what + ": " + std::to_string(actual.size()) + " values, reference " +
             std::to_string(expected.size()));
        return;
    }
    for (size_t i = 0; i < actual.size(); i++) {
        expect(actual[i], expected[i], what + "[" + std::to_string(i) + "]");
    }
}
std::vector<double> doubles(const json& array) {
    return array.get<std::vector<double>>();
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: terrain_core_tests <core-reference.json>\n";
        return 2;
    }
    std::ifstream file(argv[1]);
    const json ref = json::parse(file);

    for (const auto& row : ref.at("mulberry")) {
        core::Mulberry32 random(row[0].get<double>());
        for (size_t i = 1; i < row.size(); i++) {
            expect(random(), row[i], "mulberry32 seed " + row[0].dump());
        }
    }
    for (const auto& row : ref.at("ihash")) {
        expect(core::ihash(row[0].get<double>(), row[1].get<double>(), row[2].get<double>()), row[3],
               "ihash " + row.dump());
    }
    for (const auto& row : ref.at("perlin")) {
        expect(core::perlin(row[0].get<double>(), row[1].get<double>(), row[2].get<double>()), row[3],
               "perlin " + row.dump());
    }
    for (const auto& row : ref.at("round")) {
        expect(jsm::round(row[0].get<double>()), row[1], "Math.round " + row[0].dump());
        expect(core::r2(row[0].get<double>()), row[2], "r2 " + row[0].dump());
    }
    {
        std::vector<Point> points;
        for (const auto& p : ref.at("sampler").at("points")) {
            points.push_back({p[0].get<double>(), p[1].get<double>()});
        }
        const core::MonotoneSampler sampler(points);
        for (const auto& row : ref.at("sampler").at("samples")) {
            expect(sampler(row[0].get<double>()), row[1], "monotoneSampler " + row[0].dump());
        }
        expect(core::MonotoneSampler({{3, 9}})(100), ref.at("samplerSingle"), "monotoneSampler single point");
    }
    {
        const auto& c = ref.at("chamfer");
        const auto d = core::chamferDT(c.at("mask").get<std::vector<std::uint8_t>>(), c.at("w").get<int>(),
                                       c.at("h").get<int>(), c.at("unit").get<double>());
        expectAll({d.begin(), d.end()}, c.at("d"), "chamferDT");
    }
    {
        const auto& b = ref.at("blur");
        const auto in32 = b.at("in32").get<std::vector<float>>();
        std::vector<float> a32(in32);
        core::blur1D(a32, b.at("r").get<int>());
        expectAll({a32.begin(), a32.end()}, b.at("out32"), "blur1D float");
        auto a64 = doubles(b.at("in64"));
        core::blur1D(a64, b.at("r").get<int>());
        expectAll(a64, b.at("out64"), "blur1D double");
    }
    {
        const auto& p = ref.at("polygon");
        const Ring ring = doubles(p.at("ring"));
        expect(core::ringArea(ring), p.at("area"), "ringArea");
        const auto box = core::ringBBox(ring);
        expectAll({box.begin(), box.end()}, p.at("bbox"), "ringBBox");
        expectAll(core::reverseRing(ring), p.at("reversed"), "reverseRing");
        const Rings rings{ring, core::ellipseRing(300, 200, 20, 10, 0.3, 12)};
        for (const auto& row : p.at("inside")) {
            if (core::pointInRings(rings, row[0].get<double>(), row[1].get<double>()) != row[2].get<bool>()) {
                fail("pointInRings " + row.dump());
            }
        }
        for (const auto& row : p.at("simplified")) {
            expectAll(core::simplifyRing(ring, row[0].get<double>()), row[1],
                      "simplifyRing eps " + row[0].dump());
        }
        expectAll(core::simplifyRing({0.123456, 1.987654, 5.5, 2.25, 3.14159, 9.99999}, 1), p.at("tiny"),
                  "simplifyRing of a triangle");
    }
    for (const auto& row : ref.at("ellipse")) {
        const auto a = doubles(row[0]);
        expectAll(core::ellipseRing(a[0], a[1], a[2], a[3], a[4], static_cast<int>(a[5])), row[1],
                  "ellipseRing " + row[0].dump());
    }
    for (const auto& row : ref.at("swept")) {
        const auto a = doubles(row[0]);
        expectAll(core::sweptEllipseRing(a[0], a[1], a[2], a[3], a[4], a[5], a[6], static_cast<int>(a[7])),
                  row[1], "sweptEllipseRing " + row[0].dump());
    }
    expectAll(core::sweptEllipseRing(100, 50, 30, 12, 0.4, 5, -11, 16,
                                     [](double t) { return 2 * jsm::sin(3 * t); }),
              ref.at("sweptWobble"), "sweptEllipseRing with wobble");
    {
        // The text itself must match: this is what the golden hashes are computed from.
        JsonWriter writer;
        writer.numbers(doubles(ref.at("numbers").at("values")));
        if (writer.text() != ref.at("numbers").at("text").get<std::string>()) {
            fail("JSON number text: got " + writer.text() + ", reference " +
                 ref.at("numbers").at("text").get<std::string>());
        }
        if (fnv1aHex("hello") != "4f9f2cab") {
            fail("fnv1aHex(\"hello\") = " + fnv1aHex("hello"));
        }
    }
    {
        // Transcendental functions: the same bits as the reference engine. terrain_math_tests covers
        // them in depth; these are the argument ranges of the generator.
        const char* const names[] = {"sin(x)",      "cos(x)", "tan(x)",          "atan(x)",
                                     "atan2(y, x)", "exp(x)", "pow(|x|, 1.7)",   "hypot(x, y)",
                                     "sin(y)",      "cos(y)", "log2(|y| + 1e-3)"};
        for (const auto& row : ref.at("math")) {
            const double x = row[0].get<double>(), y = row[1].get<double>();
            const double got[] = {jsm::sin(x),
                                  jsm::cos(x),
                                  jsm::tan(x),
                                  jsm::atan(x),
                                  jsm::atan2(y, x),
                                  jsm::exp(x),
                                  jsm::pow(std::abs(x), 1.7),
                                  jsm::hypot(x, y),
                                  jsm::sin(y),
                                  jsm::cos(y),
                                  jsm::log2(std::abs(y) + 1e-3)};
            for (size_t i = 0; i < std::size(got); i++) {
                expect(got[i], row[i + 2],
                       std::string(names[i]) + " at x = " + row[0].dump() + ", y = " + row[1].dump());
            }
        }
    }
    if (failures) {
        std::cerr << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "terrain core matches the reference\n";
    return 0;
}
