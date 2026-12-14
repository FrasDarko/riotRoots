#include "riot/core/localSeed.hpp"
#include "riot/geometry/camera.hpp"
#include "riot/geometry/polygonChecks.hpp"
#include "riot/geometry/worldScale.hpp"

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

void optionalNear(std::optional<double> actual, std::optional<double> expected, const char* context) {
    require(actual.has_value() == expected.has_value(), context);
    if (expected) {
        near(*actual, *expected, context);
    }
}

void seedCase(const char* label, std::uint32_t seed, std::initializer_list<riot::SeedKey> keys,
              std::uint32_t expected) {
    for (int repeat = 0; repeat < 2; ++repeat) {
        require(riot::localSeed(seed, keys) == expected, label);
    }
}
using Profile = std::vector<riot::WorldPoint>;
void sampleCase(const char* label, const Profile& profile, double x, std::optional<double> expected) {
    optionalNear(riot::sampleSurface(profile, x), expected, label);
}

void lineCase(const Profile& profile, const Profile& expected) {
    const auto actual = riot::mergeCollinear(profile);
    require(actual.size() == expected.size(), "merged vertex count");
    for (std::size_t i = 0; i < actual.size(); ++i) {
        require(actual[i].x == expected[i].x && actual[i].y == expected[i].y, "retained vertex");
    }
}

void bayCase(const Profile& profile, double left, double right,
             const std::vector<riot::ProfileSample>& expected) {
    const auto actual = riot::bridgeBay(profile, left, right);
    require(actual.size() == expected.size(), "bay vertex count");
    for (std::size_t i = 0; i < actual.size(); ++i) {
        require(actual[i].x == expected[i].x, "bay X");
        optionalNear(actual[i].y, expected[i].y, "bay height");
    }
}

void mountCase(const std::vector<riot::Mount>& input, const riot::ModulePlacement& module,
               const std::vector<riot::Mount>& expected) {
    const auto actual = riot::placedAnchors(input, std::span{&module, 1});
    require(actual.size() == expected.size(), "mount count");
    for (std::size_t i = 0; i < actual.size(); ++i) {
        require(actual[i].id == expected[i].id && actual[i].kind == expected[i].kind, "mount identity");
        near(actual[i].position.x, expected[i].position.x, "mount world X");
        near(actual[i].position.y, expected[i].position.y, "mount world Y");
    }
}

// The committed N1 vectors contain callable C++ expressions. Keep their original spellings
// confined to the fixture boundary so its contents and generator remain byte-for-byte reproducible.
namespace referenceFixture {
namespace riot {
using ::riot::WorldPoint;
// NOLINTNEXTLINE(readability-identifier-naming)
constexpr auto clamp_value = ::riot::clampValue;
// NOLINTNEXTLINE(readability-identifier-naming)
constexpr auto compare_ids = ::riot::compareIds;
// NOLINTNEXTLINE(readability-identifier-naming)
constexpr auto is_heavy_profile = ::riot::isHeavyProfile;
// NOLINTNEXTLINE(readability-identifier-naming)
constexpr auto is_resolvable_coordinate = ::riot::isResolvableCoordinate;
// NOLINTNEXTLINE(readability-identifier-naming)
constexpr auto editor_grid_m = ::riot::editorGridM;
// NOLINTNEXTLINE(readability-identifier-naming)
constexpr auto minimum_point_spacing_m = ::riot::minimumPointSpacingM;
} // namespace riot
// NOLINTNEXTLINE(readability-identifier-naming)
constexpr auto seed_case = seedCase;
// NOLINTNEXTLINE(readability-identifier-naming)
constexpr auto sample_case = sampleCase;
// NOLINTNEXTLINE(readability-identifier-naming)
constexpr auto line_case = lineCase;
// NOLINTNEXTLINE(readability-identifier-naming)
constexpr auto bay_case = bayCase;
// NOLINTNEXTLINE(readability-identifier-naming)
constexpr auto mount_case = mountCase;
void run() {
#include "fixtures/world-scale.inc"
}
} // namespace referenceFixture

void cameraCases() {
    for (const riot::Viewport view : {riot::Viewport{800, 600, 800, 600},
                                      {800, 600, 1600, 1200},
                                      {601, 302, 751, 378},
                                      {430, 900, 860, 1800}}) {
        riot::Camera camera{{2.5, -3}, 1.4};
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
// A vertical probe finds the top of the first solid below a point, also across holes.
void groundBelowCases() {
    using riot::geometry::groundBelow;
    const auto slab =
        riot::solidRegion({{-5, 4}, {5, 4}, {5, 9}, {-5, 9}}, {{{-1, 6}, {1, 6}, {1, 7}, {-1, 7}}});
    optionalNear(groundBelow(slab, 0, 1), 4., "top of the solid");
    optionalNear(groundBelow(slab, 0, 4), 4., "a point on the top stands on it");
    optionalNear(groundBelow(slab, 0, 5), std::nullopt, "a point inside the solid");
    optionalNear(groundBelow(slab, 0, 6.5), 7., "the floor of a hole");
    optionalNear(groundBelow(slab, 0, 10), std::nullopt, "nothing below the solid");
    optionalNear(groundBelow(slab, 6, 1), std::nullopt, "beside the solid");
    optionalNear(groundBelow(slab, -5, 1), 4., "on the edge of the solid");
    const auto slope = riot::solidRegion({{0, 0}, {10, 5}, {10, 9}, {0, 9}});
    optionalNear(groundBelow(slope, 4, -2), 2., "an inclined top");
}
} // namespace
int main() {
    try {
        referenceFixture::run();
        cameraCases();
        groundBelowCases();
        std::puts("Metric reference, camera and ground probe checks passed.");
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "Metric test failed: %s\n", error.what());
        return 1;
    }
}
