#include "riot/camera.hpp"
#include "riot/local_seed.hpp"
#include "riot/world_scale.hpp"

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

void optional_near(std::optional<double> actual, std::optional<double> expected, const char* context) {
    require(actual.has_value() == expected.has_value(), context);
    if (expected) {
        near(*actual, *expected, context);
    }
}

void seed_case(const char* label, std::uint32_t seed, std::initializer_list<riot::SeedKey> keys,
               std::uint32_t expected) {
    for (int repeat = 0; repeat < 2; ++repeat) {
        require(riot::local_seed(seed, keys) == expected, label);
    }
}
using Profile = std::vector<riot::WorldPoint>;
void sample_case(const char* label, const Profile& profile, double x, std::optional<double> expected) {
    optional_near(riot::sample_surface(profile, x), expected, label);
}

void line_case(const Profile& profile, const Profile& expected) {
    const auto actual = riot::merge_collinear(profile);
    require(actual.size() == expected.size(), "merged vertex count");
    for (std::size_t i = 0; i < actual.size(); ++i) {
        require(actual[i].x == expected[i].x && actual[i].y == expected[i].y, "retained vertex");
    }
}

void bay_case(const Profile& profile, double left, double right,
              const std::vector<riot::ProfileSample>& expected) {
    const auto actual = riot::bridge_bay(profile, left, right);
    require(actual.size() == expected.size(), "bay vertex count");
    for (std::size_t i = 0; i < actual.size(); ++i) {
        require(actual[i].x == expected[i].x, "bay X");
        optional_near(actual[i].y, expected[i].y, "bay height");
    }
}

void mount_case(const std::vector<riot::Mount>& input, const riot::ModulePlacement& module,
                const std::vector<riot::Mount>& expected) {
    const auto actual = riot::placed_anchors(input, std::span{&module, 1});
    require(actual.size() == expected.size(), "mount count");
    for (std::size_t i = 0; i < actual.size(); ++i) {
        require(actual[i].id == expected[i].id && actual[i].kind == expected[i].kind, "mount identity");
        near(actual[i].position.x, expected[i].position.x, "mount world X");
        near(actual[i].position.y, expected[i].position.y, "mount world Y");
    }
}

void reference_cases() {
#include "fixtures/world-scale.inc"
}

void camera_cases() {
    for (const riot::Viewport view : {riot::Viewport{800, 600, 800, 600},
                                      {800, 600, 1600, 1200},
                                      {601, 302, 751, 378},
                                      {430, 900, 860, 1800}}) {
        riot::Camera camera{{2.5, -3}, 1.4};
        const auto pixel = view.to_pixels(123.4, 90.6);
        near(pixel.x, 123.4 * view.pixel_width / view.window_width, "window X to drawable");
        near(pixel.y, 90.6 * view.pixel_height / view.window_height, "window Y to drawable");
        const auto original = camera.unproject(pixel, view);
        for (double steps : {-3., 1., 100., -100.}) {
            camera.zoom_at(pixel, steps, view);
            const auto under_cursor = camera.unproject(pixel, view);
            near(original.x, under_cursor.x, "zoom anchor X");
            near(original.y, under_cursor.y, "zoom anchor Y");
            const auto back = camera.project(under_cursor, view);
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
        reference_cases();
        camera_cases();
        std::puts("Metric reference and camera checks passed.");
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "Metric test failed: %s\n", error.what());
        return 1;
    }
}
