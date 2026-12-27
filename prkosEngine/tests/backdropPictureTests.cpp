// The pictures of prkos::backdrops: every kind can be painted, twice the same, and joins at its edges.
#include "prkos/procgen/backdrops/backdrops.hpp"

#include <cstdio>
#include <cstdlib>
#include <stdexcept>

namespace {
using namespace prkos::backdrops;

void require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}
/// The mean step between two columns, all channels.
double step(const Picture& p, int a, int b) {
    double sum = 0;
    for (int y = 0; y < p.height; ++y) {
        for (int c = 0; c < 4; ++c) {
            const auto at = [&](int x) { return int(p.rgba[std::size_t(4 * (y * p.width + x) + c)]); };
            sum += std::abs(at(a) - at(b));
        }
    }
    return sum / (4 * p.height);
}
void run() {
    for (const Kind& kind : kinds()) {
        const std::string name(kind.name);
        Recipe recipe{.kind = name, .seed = 11, .width = 256, .height = 128, .numbers = {}};
        const Picture picture = paint(recipe);
        require(picture.rgba.size() == 4U * 256 * 128, name + " has another size than asked for");
        require(paint(recipe).rgba == picture.rgba, name + " differs the second time");
        recipe.seed = 12;
        require(paint(recipe).rgba != picture.rgba, name + " does not depend on its seed");
        double inside = 0;
        for (int x = 0; x < 255; ++x) {
            inside = std::max(inside, step(picture, x, x + 1));
        }
        require(step(picture, 255, 0) <= inside + 1, name + " does not join at its edges");
        for (const Number& number : kind.numbers) {
            recipe.numbers = {{std::string(number.name), number.most + 1}};
            require(!problem(recipe).empty(), name + " takes any " + std::string(number.name));
            for (const double value : {number.least, number.most}) {
                recipe.numbers = {{std::string(number.name), value}};
                recipe.width = recipe.height = 32;
                paint(recipe);
            }
        }
    }
    const Picture range = paint({.kind = "mountains", .seed = 3, .width = 256, .height = 128, .numbers = {}});
    for (int x = 0; x < 256; ++x) {
        require(range.rgba[std::size_t(4 * (127 * 256 + x) + 3)] == 255,
                "the foot of the mountains has a hole");
        for (int y = 1; y < 128; ++y) {
            const auto cover = [&](int row) { return range.rgba[std::size_t(4 * (row * 256 + x) + 3)]; };
            require(cover(y) >= cover(y - 1), "sky shows through the mountains");
        }
    }
    require(!problem({.kind = "moon", .numbers = {}}).empty() &&
                !problem({.kind = "stars", .width = 4, .numbers = {}}).empty() &&
                !problem({.kind = "stars", .numbers = {{"peaks", 3}}}).empty(),
            "a recipe that cannot be painted was accepted");
}
} // namespace

int main() {
    try {
        run();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
    return 0;
}
