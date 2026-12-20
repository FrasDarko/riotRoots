// engine.render.triangle-runs: which triangles of a level's buildings a view is given. Every triangle whose
// box reaches into the view is among them, also where it only touches it; they keep their order, none comes
// twice, runs that follow each other are one; far fewer are given than there are. No GPU.
#include "render/src/triangleRuns.hpp"

#include <algorithm>
#include <iostream>
#include <random>
#include <stdexcept>
#include <string>

using namespace prkos;
using namespace prkos::paint;

namespace {
using Run = TriangleRuns::Run;

void require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}
/// Small triangles in the order of a walk along an outline from `left` on, each up to `size` wide.
std::vector<BuildingVertex> outline(std::mt19937& random, std::size_t triangles, float left, float size) {
    std::uniform_real_distribution<float> off(-size, size);
    std::vector<BuildingVertex> made;
    float x = left, y = 0;
    for (std::size_t t = 0; t < triangles; ++t) {
        x += size / 8;
        y += off(random) / 4;
        for (int corner = 0; corner < 3; ++corner) {
            made.push_back({.x = x + off(random), .y = y + off(random)});
        }
    }
    return made;
}
bool reaches(std::span<const BuildingVertex> triangle, const Bounds& area) {
    const auto [left, right] = std::ranges::minmax(triangle, {}, &BuildingVertex::x);
    const auto [top, bottom] = std::ranges::minmax(triangle, {}, &BuildingVertex::y);
    return right.x >= area.left && left.x <= area.right && bottom.y >= area.top && top.y <= area.bottom;
}
/// Check what `runs` gives for `area` against every single triangle. @return How many triangles it gives.
std::size_t check(const TriangleRuns& runs, std::span<const BuildingVertex> vertices, const Bounds& area) {
    std::vector<Run> found{{7, 3}}; // what was there before does not stay
    runs.within(area, found);
    std::vector<bool> given(vertices.size() / 3, false);
    std::size_t count = 0, after = 0;
    for (std::size_t i = 0; i < found.size(); ++i) {
        const auto [first, size] = found[i];
        require(size > 0 && first % 3 == 0 && size % 3 == 0, "a run holds whole triangles");
        require(i == 0 || first > after, "runs lie in order, apart from each other");
        require(first + size <= vertices.size(), "a run ends with the list");
        std::fill(given.begin() + first / 3, given.begin() + (first + size) / 3, true);
        after = first + size;
        count += size / 3;
    }
    for (std::size_t t = 0; t < given.size(); ++t) {
        require(given[t] || !reaches(vertices.subspan(3 * t, 3), area), "a triangle in the view is missing");
    }
    return count;
}
void single() {
    const std::vector<BuildingVertex> one{{.x = 1, .y = 1}, {.x = 2, .y = 1}, {.x = 1, .y = 3}};
    const TriangleRuns runs(one);
    require(runs.bounds() == Bounds{1, 2, 1, 3}, "the box lies round all of them");
    require(check(runs, one, {2, 9, 3, 9}) == 1, "a triangle that touches the view is given");
    require(check(runs, one, {1.2, 1.3, 1.2, 1.3}) == 1, "so is one the view lies in");
    require(check(runs, one, {2.1, 9, 0, 9}) == 0 && check(runs, one, {0, .9, 0, 9}) == 0 &&
                check(runs, one, {0, 9, 3.1, 9}) == 0 && check(runs, one, {0, 9, 0, .9}) == 0,
            "one beside the view, above or below it is not");
    const TriangleRuns none(std::span<const BuildingVertex>{});
    require(check(none, {}, {0, 1, 0, 1}) == 0 && none.bounds() == Bounds{}, "none gives none");
}
void many() {
    std::mt19937 random(9);
    // Three buildings apart from each other, the last chunk of them not full.
    std::vector<BuildingVertex> level;
    for (const auto& [triangles, left] : {std::pair{5000u, 0.f}, {3000u, 400.f}, {1234u, -300.f}}) {
        const auto building = outline(random, triangles, left, .5f);
        level.insert(level.end(), building.begin(), building.end());
    }
    const TriangleRuns runs(level);
    const std::size_t all = level.size() / 3;
    std::vector<Run> found;
    runs.within(runs.bounds(), found);
    require(found == std::vector<Run>{{0, std::uint32_t(level.size())}}, "all of them are one run");
    require(check(runs, level, {350, 390, -1000, 1000}) <= 2 * TriangleRuns::trianglesEach,
            "a view between two buildings is given no more than the chunks that go on from one to the next");
    require(check(runs, level, {0, 100, 500, 600}) == 0, "a view below them is given none");
    std::uniform_real_distribution<double> across(-350, 650), down(-20, 20), wide(1, 30);
    std::size_t most = 0, some = 0;
    for (int view = 0; view < 400; ++view) {
        const double x = across(random), y = down(random), w = wide(random);
        const std::size_t count = check(runs, level, {x, x + w, y, y + w * 9 / 16});
        most = std::max(most, count);
        some += count > 0;
    }
    require(some > 50, "the views show some of them");
    require(most <= 4 * TriangleRuns::trianglesEach, "a view is given few more than it shows");
    std::cout << "of " << all << " triangles a view gets " << most << " at most\n";
}
} // namespace

int main() {
    try {
        single();
        many();
    } catch (const std::exception& error) {
        std::cerr << "FAIL " << error.what() << "\n";
        return 1;
    }
    std::cout << "triangle runs: all checks pass\n";
}
