#include "prkos/core/localSeed.hpp"
#include "prkos/geometry/camera.hpp"
#include "prkos/geometry/polygonChecks.hpp"
#include "prkos/geometry/solidCuts.hpp"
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

void optionalNear(std::optional<double> actual, std::optional<double> expected, const char* context) {
    require(actual.has_value() == expected.has_value(), context);
    if (expected) {
        near(*actual, *expected, context);
    }
}

void seedCase(const char* label, std::uint32_t seed, std::initializer_list<prkos::SeedKey> keys,
              std::uint32_t expected) {
    for (int repeat = 0; repeat < 2; ++repeat) {
        require(prkos::localSeed(seed, keys) == expected, label);
    }
}
using Profile = std::vector<prkos::WorldPoint>;
void sampleCase(const char* label, const Profile& profile, double x, std::optional<double> expected) {
    optionalNear(prkos::sampleSurface(profile, x), expected, label);
}

void lineCase(const Profile& profile, const Profile& expected) {
    const auto actual = prkos::mergeCollinear(profile);
    require(actual.size() == expected.size(), "merged vertex count");
    for (std::size_t i = 0; i < actual.size(); ++i) {
        require(actual[i].x == expected[i].x && actual[i].y == expected[i].y, "retained vertex");
    }
}

void bayCase(const Profile& profile, double left, double right,
             const std::vector<prkos::ProfileSample>& expected) {
    const auto actual = prkos::bridgeBay(profile, left, right);
    require(actual.size() == expected.size(), "bay vertex count");
    for (std::size_t i = 0; i < actual.size(); ++i) {
        require(actual[i].x == expected[i].x, "bay X");
        optionalNear(actual[i].y, expected[i].y, "bay height");
    }
}

void mountCase(const std::vector<prkos::Mount>& input, const prkos::ModulePlacement& module,
               const std::vector<prkos::Mount>& expected) {
    const auto actual = prkos::placedAnchors(input, std::span{&module, 1});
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
namespace prkos {
using ::prkos::WorldPoint;
// NOLINTNEXTLINE(readability-identifier-naming)
constexpr auto clamp_value = ::prkos::clampValue;
// NOLINTNEXTLINE(readability-identifier-naming)
constexpr auto compare_ids = ::prkos::compareIds;
// NOLINTNEXTLINE(readability-identifier-naming)
constexpr auto is_heavy_profile = ::prkos::isHeavyProfile;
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
// A vertical probe finds the top of the first solid below a point, also across holes.
void groundBelowCases() {
    using prkos::geometry::groundBelow;
    const auto slab =
        prkos::solidRegion({{-5, 4}, {5, 4}, {5, 9}, {-5, 9}}, {{{-1, 6}, {1, 6}, {1, 7}, {-1, 7}}});
    optionalNear(groundBelow(slab, 0, 1), 4., "top of the solid");
    optionalNear(groundBelow(slab, 0, 4), 4., "a point on the top stands on it");
    optionalNear(groundBelow(slab, 0, 5), std::nullopt, "a point inside the solid");
    optionalNear(groundBelow(slab, 0, 6.5), 7., "the floor of a hole");
    optionalNear(groundBelow(slab, 0, 10), std::nullopt, "nothing below the solid");
    optionalNear(groundBelow(slab, 6, 1), std::nullopt, "beside the solid");
    optionalNear(groundBelow(slab, -5, 1), 4., "on the edge of the solid");
    const auto slope = prkos::solidRegion({{0, 0}, {10, 5}, {10, 9}, {0, 9}});
    optionalNear(groundBelow(slope, 4, -2), 2., "an inclined top");
}
double solidArea(const prkos::SolidRegion& region) {
    auto ring = [](const prkos::Ring& points) {
        double sum = 0.;
        auto a = points.back();
        for (auto b : points) {
            sum += a.x * b.y - b.x * a.y;
            a = b;
        }
        return std::abs(sum) * .5;
    };
    double total = ring(region.exterior);
    for (const auto& hole : region.holes) {
        total -= ring(hole);
    }
    return total;
}
// Cutting a room-sized box out of a solid: a notch, a cavity, a split, a cover and a merged hole.
void cutCases() {
    using namespace prkos::geometry;
    const auto bank = prkos::solidRegion({{-10, 3}, {10, 3}, {10, 9}, {-10, 9}});
    require(!overlaps(bank, {-2, 2, 0, 3}), "a box resting on the top does not overlap");
    require(!overlaps(bank, {12, 14, 0, 5}), "a box beside the solid does not overlap");
    require(overlaps(bank, {-2, 2, 0, 5}), "a box sunk into the top overlaps");
    require(overlaps(bank, {-2, 2, 4, 5}), "a box inside overlaps");

    const auto notch = cutBox(bank, {-2, 2, 0, 5});
    require(notch && notch->size() == 1 && notch->front().holes.empty(), "a notch keeps one region");
    near(solidArea(notch->front()), 120. - 8., "notch area");
    require(!notch->front().contains({0, 4}) && notch->front().contains({0, 6}) &&
                notch->front().contains({3, 4}),
            "the notch is open and the rock beside and below it stays");

    const auto cavity = cutBox(bank, {-2, 2, 4, 6});
    require(cavity && cavity->size() == 1 && cavity->front().holes.size() == 1, "a cavity becomes a hole");
    near(solidArea(cavity->front()), 120. - 8., "cavity area");

    const auto split = cutBox(bank, {-2, 2, 0, 12});
    require(split && split->size() == 2, "a cut through the whole bank splits it");
    near(solidArea(split->at(0)) + solidArea(split->at(1)), 120. - 24., "split area");

    const auto covered = cutBox(bank, {-20, 20, -5, 20});
    require(covered && covered->empty(), "a box over the whole solid removes it");

    // An arch hole reaching into the box opens into the cut: no hole remains.
    const auto arch =
        prkos::solidRegion({{-10, 3}, {10, 3}, {10, 9}, {-10, 9}}, {{{1, 5}, {4, 5}, {4, 7}, {1, 7}}});
    const auto opened = cutBox(arch, {-2, 2, 4, 6});
    require(opened && opened->size() == 1 && opened->front().holes.size() == 1, "the cut joins the arch");
    near(solidArea(opened->front()), 120. - 6. - 8. + 1., "joined cavity area");
}
} // namespace
int main() {
    try {
        referenceFixture::run();
        cameraCases();
        groundBelowCases();
        cutCases();
        std::puts("Metric reference, camera, ground probe and cut checks passed.");
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "Metric test failed: %s\n", error.what());
        return 1;
    }
}
