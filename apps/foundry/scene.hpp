#pragma once

#include "graphics.hpp"
#include "riot/camera.hpp"

namespace foundry {
// Built once from authored metric data. Navigation only projects these results.
struct Scene {
    Scene();
    std::vector<riot::WorldPoint> profile;
    std::vector<riot::WorldPoint> samples;
    std::vector<riot::Mount> mounts;
};

void draw_scene(Graphics& graphics, const Scene& scene, const riot::Camera& camera,
                const riot::Viewport& viewport, bool show_help, float display_scale);
} // namespace foundry
