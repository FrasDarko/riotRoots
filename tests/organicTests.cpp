#include "riot/organic.hpp"
#include <algorithm>
#include <array>
#include <cstdio>
#include <stdexcept>
using namespace riot::organic;
namespace {
void require(bool value, const char* message) {
    if (!value) {
        throw std::runtime_error(message);
    }
}
Part rectangle(double left, double right) {
    return {u"rect", "fixture", {{left, 0}, {right, 0}, {right, 2}, {left, 2}}, {}, {}, {}};
}
void verify() {
    Input input{37, {{u"deck", {{-.52, 0}, {.5, 0}}}}, {{u"mount", {0, 6.4}}}, {}};
    const auto world = generate(input);
    require(world.built.size() == 1 && !world.contours.empty(), "Expected rooted direct bearing");
    require(invalidSupports(world.graph, input.anchors).empty(), "Valid graph rejected");
    require(!invalidSupports(world.graph, {}).empty(), "Missing anchor accepted");
    auto broken = world.graph;
    broken.edges.front().from = broken.edges.front().to;
    require(!invalidSupports(broken, input.anchors).empty(), "Cyclic or disconnected bearing accepted");
    broken = world.graph;
    broken.edges.front().points.front().x += .25;
    require(!invalidSupports(broken, input.anchors).empty(), "Misaligned joint accepted");
    input.reservations.push_back({u"corridor", {-8, 8, 2, 3}});
    require(generate(input).decisions.at(0).rejection == "reserved-support", "Reserved support accepted");
    input.anchors.clear();
    input.reservations.clear();
    auto draft = generate(input);
    require(draft.parts.empty() && draft.contours.empty() && draft.gameplay.size() == 1 &&
                draft.decisions.at(0).rejection == "no-anchor",
            "Unsupported deck lost");
    const std::array castings{rectangle(-2, 0), rectangle(0, 2)};
    const auto joined = unite(castings);
    require(joined.size() == 1, "Lattice-line join split the solid");
    bool inside = false;
    const auto& ring = joined.front();
    for (size_t i = 0; i < ring.size(); ++i) {
        const auto a = ring[i], b = ring[(i + 1) % ring.size()];
        if ((a.y > .8) != (b.y > .8) && 0 < (b.x - a.x) * (.8 - a.y) / (b.y - a.y) + a.x) {
            inside = !inside;
        }
    }
    require(inside, "Expected positive material at the shared edge");
    input.paths.front().points[1].x = input.paths.front().points[0].x;
    try {
        generate(input);
    } catch (const std::invalid_argument&) {
        return;
    }
    throw std::runtime_error("Degenerate tread accepted");
}
} // namespace
int main() {
    try {
        verify();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
