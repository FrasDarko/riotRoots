#include "riot/geometry/metricCurve.hpp"
#include "riot/procgen/legacyTerrain/rockStem.hpp"
#include "riot/geometry/walkContact.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <numbers>
#include <numeric>
#include <set>
#include <stdexcept>

namespace {
using namespace riot;
using namespace riot::legacyTerrain;
using Clock = std::chrono::steady_clock;
void require(bool ok, const std::string& message) {
    if (!ok) {
        throw std::runtime_error(message);
    }
}
double area2(WorldPoint a, WorldPoint b, WorldPoint c) {
    return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}
void verify(const StemGeometry& rock, const StemInput& in) {
    require(rock.diagnostic.empty(), rock.diagnostic + " (" + std::to_string(in.rootX) + ")");
    double surface = 0., polygon = 0.;
    for (const auto& tri : rock.triangles) {
        double a = area2(tri[0], tri[1], tri[2]);
        require(a > 0. && std::isfinite(a), "Invalid triangle winding");
        surface += a;
    }
    auto last = rock.outline.back();
    for (auto p : rock.outline) {
        polygon += area2(rock.outline.front(), last, p);
        last = p;
    }
    require(polygon > 0 && std::abs(surface - polygon) < 1e-8 * std::max(1., polygon),
            "Triangulation lost positive rock area");
    for (auto p : in.platform.points) {
        require(std::find(rock.outline.begin(), rock.outline.end(), p) != rock.outline.end(),
                "Moved authored platform vertex");
    }
    for (auto p : rock.root) {
        auto seat = walkContact(in.ground.points, p.x);
        require(seat && std::abs(seat->point.y - p.y) < 1e-9, "Unseated root");
    }
}
void test(const std::filesystem::path& dir) {
    size_t generalizations = 0;
    for (const auto& file : std::filesystem::directory_iterator(dir)) {
        if (file.path().extension() != ".json") {
            continue;
        }
        auto input = StemInput::load(file.path());
        RockStem instance;
        const auto& g = instance.update(input, StemMethod::Independent);
        verify(g, input);
        StemTimings timing;
        const auto* storage = g.triangles.data();
        instance.update(input, StemMethod::Independent, &timing);
        require(timing.reused && g.triangles.data() == storage, "Unchanged owner replaced immutable mesh");
        // Reversed authored order changes neither geometry nor the original caller's segments.
        auto reversed = input;
        std::reverse(reversed.platform.points.begin(), reversed.platform.points.end());
        std::reverse(reversed.ground.points.begin(), reversed.ground.points.end());
        RockStem second;
        require(second.update(reversed, StemMethod::Independent).triangles == g.triangles,
                "Order-dependent reconstruction");
        for (auto waist : g.neck) {
            auto it = std::find(g.outline.begin(), g.outline.end(), waist);
            require(it != g.outline.end() && it != g.outline.begin() && it + 1 < g.outline.end(),
                    "Missing waist station");
            auto a = *(it - 1), b = *(it + 1);
            const double cosine =
                ((waist.x - a.x) * (b.x - waist.x) + (waist.y - a.y) * (b.y - waist.y)) /
                (std::hypot(waist.x - a.x, waist.y - a.y) * std::hypot(b.x - waist.x, b.y - waist.y));
            require(cosine > .70, "Abrupt sampled tangent at the waist");
        }
        if (input.neckRatio == 0) {
            ++generalizations;
        }
        verify(second.update(input, StemMethod::VariableWidth), input);
        verify(second.update(input, StemMethod::Blended), input);
    }
    require(generalizations >= 20, "Incomplete generalization corpus");
    // An uphill toe that nearly meets the upper lip leaves too little room for
    // both transitions. Supply that real competing constraint and expect a diagnostic.
    auto tight = StemInput::load(dir / "wide-4.json");
    for (auto& p : tight.ground.points) {
        p.y = -.38 * p.x;
    }
    RockStem constrained;
    require(!constrained.update(tight, StemMethod::Independent).diagnostic.empty(),
            "Unusable uphill toe accepted");
    auto in = StemInput::load(dir / "tall.json");
    RockStem instance;
    in.rootX = std::midpoint(in.platform.points.front().x, in.platform.points.back().x);
    in.neckRatio = .009;
    in.ground.points = {{-18, 6}, {18, 6}};
    for (unsigned seed = 0; seed < 64; ++seed) {
        in.seed = seed;
        auto& result = instance.update(in, StemMethod::Independent);
        verify(result, in);
        require(result.neck[1].x - result.neck[0].x < .07, "Thin connection was silently reinforced");
    }
    auto changed = in;
    changed.platform.points.back().y += .29;
    RockStem cold;
    require(cold.update(changed, StemMethod::Independent).outline ==
                instance.update(changed, StemMethod::Independent).outline,
            "Local edit differs from fresh generation");
    const auto waist = instance.update(changed, StemMethod::Independent).neck;
    const double x = std::midpoint(waist[0].x, waist[1].x), y = std::midpoint(waist[0].y, waist[1].y);
    changed.reservations.push_back({u"passage", {x - .1, x + .1, y - .2, y + .2}});
    require(!instance.update(changed, StemMethod::Independent).diagnostic.empty() &&
                instance.update(changed, StemMethod::Independent).triangles.empty(),
            "Protected volume silently filled");
    changed = in;
    changed.rootX = 100;
    require(!instance.update(changed, StemMethod::Independent).diagnostic.empty(),
            "Fabricated a root across a gap");
    changed = in;
    changed.ground.points[1].x = changed.ground.points[0].x;
    require(!instance.update(changed, StemMethod::Independent).diagnostic.empty(),
            "Accepted vertical receiver");
    // A cubic inflection can put its midpoint exactly on the chord. Quarter probes must catch both lobes.
    const std::array<WorldPoint, 4> controls{{{0, 0}, {1, 2}, {2, -2}, {3, 0}}};
    auto curve = [&](double t) { return geometry::cubicPoint(controls, t); };
    organic::Ring sampled{controls[0]};
    require(geometry::sampleCurve(curve, 0., 1., controls[0], controls[3], .004, sampled) &&
                sampled.size() > 5,
            "Lost cubic inflection");
}
double directionChange(WorldPoint a, WorldPoint b) {
    return std::atan2(std::abs(a.x * b.y - a.y * b.x), a.x * b.x + a.y * b.y) * 180 / std::numbers::pi;
}
void landmarks(const std::filesystem::path& dir, const std::filesystem::path& report) {
    std::ofstream out(report);
    out.exceptions(std::ios::failbit | std::ios::badbit);
    out << "example,method,side,neck_turn_deg,root_tangent_error_deg,vertices,triangles\n";
    std::set<std::filesystem::path> paths;
    for (const auto& file : std::filesystem::directory_iterator(dir)) {
        if (file.path().extension() == ".json") {
            paths.insert(file.path());
        }
    }
    for (const auto& path : paths) {
        const auto input = StemInput::load(path);
        RockStem stem;
        for (auto method : {StemMethod::Independent, StemMethod::VariableWidth, StemMethod::Blended}) {
            const auto& g = stem.update(input, method);
            verify(g, input);
            for (size_t side = 0; side < 2; ++side) {
                const auto neck = g.neck[side], foot = g.root[side];
                auto at = std::find(g.outline.begin(), g.outline.end(), neck);
                require(at != g.outline.end() && at != g.outline.begin() && at + 1 != g.outline.end(),
                        "Missing interior neck");
                auto prev = *(at - 1), next = *(at + 1);
                const double bend =
                    directionChange({neck.x - prev.x, neck.y - prev.y}, {next.x - neck.x, next.y - neck.y});
                at = std::find(g.outline.begin(), g.outline.end(), foot);
                require(at != g.outline.end() && at != g.outline.begin() && at + 1 != g.outline.end(),
                        "Missing toe");
                const auto inside = side == 0 ? *(at + 1) : *(at - 1);
                const auto seat =
                    walkContact(input.ground.points, std::nextafter(foot.x, input.rootX)).value();
                const double sign = side == 0 ? -1. : 1.;
                // Compare the finite terminal segment with the outward receiver tangent.
                // This exposes apparent corners at the actual 4 mm sampling tolerance.
                const double exit = directionChange({foot.x - inside.x, foot.y - inside.y},
                                                    {sign, -sign * seat.normal.x / seat.normal.y});
                out << path.stem().string() << ',' << int(method) << ',' << side << ',' << bend << ',' << exit
                    << ',' << g.outline.size() << ',' << g.triangles.size() << '\n';
            }
        }
    }
}
void bench(const std::filesystem::path& dir, const std::filesystem::path& report) {
    std::ofstream out(report);
    out.exceptions(std::ios::failbit | std::ios::badbit);
    out << "owners,trial,operation,method,construction_us,sampling_us,blend_us,validation_us,triangulation_"
           "us,total_us,rebuilt,reused,contour_vertices,triangles,payload_bytes\n";
    std::vector<StemInput> examples;
    for (auto label : {"medium-2", "tall-3", "short-1", "wide-2", "hillside-1", "narrow-2"}) {
        examples.push_back(StemInput::load(dir / (std::string(label) + ".json")));
    }
    for (auto method : {StemMethod::Independent, StemMethod::VariableWidth, StemMethod::Blended}) {
        for (size_t count : {1u, 50u, 150u}) {
            // The same authored placements, edits and seeds are replayed for all three constructions.
            std::vector<StemInput> inputs;
            for (size_t i = 0; i < count; ++i) {
                auto in = examples[i % examples.size()];
                const double dx = i * 25.;
                in.rootX += dx;
                for (auto* path : {&in.platform, &in.ground}) {
                    path->id += char16_t(65 + i);
                    for (auto& p : path->points) {
                        p.x += dx;
                    }
                }
                inputs.push_back(std::move(in));
            }
            for (size_t trial = 0; trial < 101; ++trial) {
                std::vector<RockStem> owners(count);
                const size_t edited = trial % count;
                auto& height = inputs[edited].platform.points.front().y;
                const double original = height;
                for (std::string_view operation : {"cold", "edit", "warm"}) {
                    if (operation == "edit") {
                        height += .065;
                    }
                    StemTimings sums;
                    size_t built = 0, vertices = 0, triangles = 0, bytes = 0;
                    auto start = Clock::now();
                    for (size_t i = 0; i < count; ++i) {
                        StemTimings t;
                        const auto& g = owners[i].update(inputs[i], method, &t);
                        require(g.diagnostic.empty(), g.diagnostic);
                        sums.construction += t.construction;
                        sums.sampling += t.sampling;
                        sums.blending += t.blending;
                        sums.validation += t.validation;
                        sums.triangulation += t.triangulation;
                        built += !t.reused;
                        vertices += g.outline.size();
                        triangles += g.triangles.size();
                        bytes += g.outline.capacity() * sizeof(WorldPoint) +
                                 g.triangles.capacity() * sizeof(g.triangles.front());
                    }
                    const double us = std::chrono::duration<double, std::micro>(Clock::now() - start).count();
                    require(built == (operation == "cold"   ? count
                                      : operation == "edit" ? 1u
                                                            : 0u),
                            "Invalid local work count");
                    out << count << ',' << trial << ',' << operation << ',' << int(method) << ','
                        << sums.construction << ',' << sums.sampling << ',' << sums.blending << ','
                        << sums.validation << ',' << sums.triangulation << ',' << us << ',' << built << ','
                        << count - built << ',' << vertices << ',' << triangles << ',' << bytes << '\n';
                }
                height = original;
            }
        }
    }
}
} // namespace
int main(int argc, char** argv) {
    try {
        if (argc == 3 && std::string_view(argv[1]) == "--inspect") {
            auto input = StemInput::load(argv[2]);
            RockStem stem;
            for (auto method : {StemMethod::Independent, StemMethod::VariableWidth, StemMethod::Blended}) {
                const auto& g = stem.update(input, method);
                std::cout << int(method) << ' ' << g.outline.size() << ' ' << g.diagnostic << '\n';
            }
        } else if (argc == 2) {
            test(argv[1]);
            std::cout << "Reference shapes, generalization corpus and invariants passed.\n";
        } else if (argc == 4 && std::string_view(argv[1]) == "--benchmark") {
            bench(argv[2], argv[3]);
        } else if (argc == 4 && std::string_view(argv[1]) == "--landmarks") {
            landmarks(argv[2], argv[3]);
        } else {
            return 2;
        }
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
