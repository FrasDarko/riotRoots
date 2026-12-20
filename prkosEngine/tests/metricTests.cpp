#include "prkos/core/localSeed.hpp"
#include "prkos/geometry/camera.hpp"
#include "prkos/geometry/worldScale.hpp"

#include <cmath>
#include <cstdio>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

void near(double actual, double expected, const char* context) {
    // Fixtures use small local displacements. One picometer covers libm rounding in these rotations.
    require(std::abs(actual - expected) <= 1e-12, context);
}

void seedCase(const char* label, std::uint32_t seed, std::initializer_list<prkos::SeedKey> keys,
              std::uint32_t expected) {
    for (int repeat = 0; repeat < 2; ++repeat) {
        require(prkos::localSeed(seed, keys) == expected, label);
    }
}
using Profile = std::vector<prkos::WorldPoint>;
void lineCase(const Profile& profile, const Profile& expected) {
    const auto actual = prkos::mergeCollinear(profile);
    require(actual.size() == expected.size(), "merged vertex count");
    for (std::size_t i = 0; i < actual.size(); ++i) {
        require(actual[i].x == expected[i].x && actual[i].y == expected[i].y, "retained vertex");
    }
}

// The committed N1 vectors contain callable C++ expressions. Keep their original spellings
// confined to the fixture boundary so its contents and generator remain byte-for-byte reproducible.
namespace referenceFixture {
namespace prkos {
using ::prkos::WorldPoint;
// NOLINTNEXTLINE(readability-identifier-naming)
constexpr auto compare_ids = ::prkos::compareIds;
// NOLINTNEXTLINE(readability-identifier-naming)
constexpr auto is_resolvable_coordinate = ::prkos::isResolvableCoordinate;
// NOLINTNEXTLINE(readability-identifier-naming)
constexpr auto editor_grid_m = ::prkos::editorGridM;
// NOLINTNEXTLINE(readability-identifier-naming)
constexpr auto minimum_point_spacing_m = ::prkos::minimumPointSpacingM;
} // namespace prkos
// NOLINTNEXTLINE(readability-identifier-naming)
constexpr auto seed_case = seedCase;
// NOLINTNEXTLINE(readability-identifier-naming)
constexpr auto line_case = lineCase;
void run() {
#include "fixtures/world-scale.inc"
}
} // namespace referenceFixture

void cameraCases() {
    for (const prkos::Viewport view : {prkos::Viewport{800, 600, 800, 600},
                                       {800, 600, 1600, 1200},
                                       {601, 302, 751, 378},
                                       {430, 900, 860, 1800}}) {
        prkos::Camera camera{{2.5, -3}, 1.4};
        const auto pixel = view.toPixels(123.4, 90.6);
        near(pixel.x, 123.4 * view.pixelWidth / view.windowWidth, "window X to drawable");
        near(pixel.y, 90.6 * view.pixelHeight / view.windowHeight, "window Y to drawable");
        const auto original = camera.unproject(pixel, view);
        for (double steps : {-3., 1., 100., -100.}) {
            camera.zoomAt(pixel, steps, view);
            const auto underCursor = camera.unproject(pixel, view);
            near(original.x, underCursor.x, "zoom anchor X");
            near(original.y, underCursor.y, "zoom anchor Y");
            const auto back = camera.project(underCursor, view);
            near(back.x, pixel.x, "round trip X");
            near(back.y, pixel.y, "round trip Y");
        }
        camera.pan({17, -28}, view);
        const auto shifted = camera.project(original, view);
        near(shifted.x, pixel.x + 17, "pan X");
        near(shifted.y, pixel.y - 28, "pan Y");
    }
}
} // namespace
int main() {
    try {
        referenceFixture::run();
        cameraCases();
        std::puts("Metric reference and camera checks passed.");
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "Metric test failed: %s\n", error.what());
        return 1;
    }
}
