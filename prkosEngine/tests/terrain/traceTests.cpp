// Checks the contour tracer of the terrain generator against the outlines recorded for analytic shapes.
//
//     terrain_trace_tests [--record] prkosEngine/tests/fixtures/terrain/trace-reference.json
//
// Every coordinate must match bit for bit, and so must the order of the rings. The fixture names the
// shape and the grid of each case; the shapes are the table below. `--record` writes the outlines
// traced now into the fixture (fixture.hpp). The tracing of a layout's region field
// (trace::sampleField) is covered by terrain_golden_tests.
#include "fixture.hpp"

#include "prkos/procgen/terrain/trace.hpp"

#include <cmath>
#include <cstring>
#include <iostream>
#include <map>
#include <string>

using namespace prkos::terrain;
using terrainTest::json;

namespace {
double sq(double v) {
    return v * v;
}
// The shapes of the fixture's cases, by name.
const std::map<std::string, trace::Inside> shapes{
    {"disc", [](double x, double y) { return sq(x - 50.3) + sq(y - 40.7) < sq(30.2); }},
    {"annulus",
     [](double x, double y) {
         const double d = sq(x - 61) + sq(y - 47.5);
         return d < sq(36) && d > sq(14.5);
     }},
    {"quadrants",
     [](double x, double y) { return (x - 50.2) * (y - 40.9) > 0 && sq(x - 50.2) + sq(y - 40.9) < sq(33); }},
    {"slope", [](double x, double y) { return y > 30 + 0.21 * x; }},
    {"specks",
     [](double x, double y) {
         return sq(x - 20) + sq(y - 20) < 0.3 || sq(x - 70.4) + sq(y - 33.1) < sq(16.3) ||
                (x > 30 && x < 55 && y > 60.2 && y < 61.1);
     }},
    {"lattice",
     [](double x, double y) {
         const double u = x - 24 * std::floor(x / 24) - 12, v = y - 20 * std::floor(y / 20) - 10;
         return sq(u) + sq(v) * 1.7 < 61;
     }},
};
bool same(double a, double b) {
    return std::memcmp(&a, &b, sizeof a) == 0 || (a == 0 && b == 0); // JSON cannot carry -0
}
} // namespace

int main(int argc, char** argv) {
    terrainTest::takeRecordFlag(argc, argv);
    if (argc != 2) {
        std::cerr << "usage: terrain_trace_tests [--record] <trace-reference.json>\n";
        return 2;
    }
    json ref = terrainTest::readFixture(argv[1]);
    int failures = 0, traced = 0;
    for (json& c : ref.at("cases")) {
        const std::string shape = c.at("shape").get<std::string>();
        const double x0 = c.at("x0").get<double>(), y0 = c.at("y0").get<double>();
        const double grid = c.at("grid").get<double>(), eps = c.at("eps").get<double>();
        const int nx = c.at("nx").get<int>(), ny = c.at("ny").get<int>(), steps = c.at("steps").get<int>();
        const trace::Inside& inside = shapes.at(shape);

        std::vector<std::uint8_t> mask(static_cast<std::size_t>(nx) * ny);
        for (int j = 0; j < ny; j++) {
            for (int i = 0; i < nx; i++) {
                mask[static_cast<std::size_t>(j) * nx + i] = inside(x0 + i * grid, y0 + j * grid) ? 1 : 0;
            }
        }
        const Rings rings = trace::gridContours(x0, y0, nx, ny, grid, mask, inside, steps, eps);
        traced += static_cast<int>(rings.size());
        if (terrainTest::recording) {
            c["rings"] = rings;
            continue;
        }
        const auto want = c.at("rings").get<std::vector<std::vector<double>>>();

        const std::string label = shape + " (grid " + std::to_string(grid) + ")";
        bool equal = rings.size() == want.size();
        for (std::size_t r = 0; equal && r < rings.size(); r++) {
            equal = rings[r].size() == want[r].size();
            for (std::size_t k = 0; equal && k < rings[r].size(); k++) {
                equal = same(rings[r][k], want[r][k]);
            }
        }
        if (!equal) {
            failures++;
            std::cerr << "FAIL " << label << ": " << rings.size() << " rings, fixture " << want.size()
                      << "; the outlines differ\n";
        }
    }
    if (terrainTest::recording) {
        terrainTest::writeFixture(argv[1], ref);
        std::cout << "tracer: " << ref.at("cases").size() << " cases, " << traced << " rings recorded\n";
        return 0;
    }
    if (failures) {
        std::cerr << failures << " tracer case(s) differ from the fixture\n";
        return 1;
    }
    std::cout << "tracer: " << ref.at("cases").size() << " cases, " << traced
              << " rings identical to the fixture\n";
    return 0;
}
