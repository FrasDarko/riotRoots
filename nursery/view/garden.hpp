/// @file
/// @brief Shared-scale plant plots. Call garden.draw(studio, width, height) inside an ImGui window.
#pragma once
#include "prkos/render/plant.hpp"
#include "prkos/sokrat/quality.hpp"
#include "prkos/sokrat/samples.hpp"
#include "studio/navigation.hpp"
#include "studio/studio.hpp"
#include "view/assembly.hpp"
#include "view/meadow.hpp"
#include "view/parts.hpp"

namespace nursery {
class Garden {
public:
    Garden(SDL_GPUDevice* device, SDL_Renderer* renderer, const std::filesystem::path& assets);
    void draw(Studio& studio, float width, float height);
    bool axes = false, capsules = false, sectors = false, shadow = true, grid = true, focus = false,
         reference = false;
    Navigation camera;
    bool bloom = false;
    int detail = 0;
    Meadow meadow;
    Parts parts;
    AssemblyEditor assembly;
    bool adaptive = true;
    double median = 0, p95 = 0;
    void record(double workMs, double seconds);

private:
    std::array<std::unique_ptr<prkos::paint::PlantPreview>, 4> previews, distant;
    std::array<bool, 4> simple{};
    std::uint64_t uploaded = 0;
    prkos::sokrat::Samples samples{60};
    prkos::sokrat::QualityGovernor governor{{}, {{"Vegetation", prkos::sokrat::Strain::Picture, 0, 1}}};
};
} // namespace nursery
