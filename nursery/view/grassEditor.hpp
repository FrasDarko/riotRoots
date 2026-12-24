/// @file
/// @brief Grass Patch inspector and paired game / plan views. The host owns the SDL context.
/// @code editor.open(assets/"vegetation/meadow.grass.json"); editor.draw(); @endcode
#pragma once
#include "prkos/render/grass.hpp"
#include "toolkit/grassPlan.hpp"
#include <future>

namespace nursery {
class GrassEditor {
public:
    bool active = false;
    void setup(SDL_GPUDevice* gpu, SDL_Renderer* renderer, const std::filesystem::path& assets);
    void open(const std::filesystem::path& path);
    void draw();

private:
    struct Document {
        prkos::grass::Style style;
        prkos::grass::Bed bed;
        bool operator==(const Document&) const = default;
    };
    Document current, reference, committed;
    std::vector<Document> past, future;
    prkos::paint::GrassObject preview;
    prkos::paint::GrassView view;
    std::future<prkos::grass::Atlas> baking;
    bool atlasReady = false, obsolete = false;
    std::unique_ptr<prkos::paint::GrassRenderer> renderer;
    std::filesystem::path assets, source;
    SDL_GPUDevice* device{};
    SDL_Renderer* screen{};
    std::string destination, notice;
    toolkit::GrassPlan plan;
    bool meshDirty = true, atlasDirty = true, locked = true, frozen = false, compare = false,
         showPlan = false;
    float zoom = 1;
    double lastBuild = 0;
    int cells = 0, serial = 0;
    std::optional<prkos::grass::Bed> legacyPreview;
    float section = 3.45f, sectionStart = 0, sectionEnd = 8.5f;
    int solo = -1;
    bool crawler = true;
    void meadowSettings();
    void refresh();
    void properties(bool ground);
    void sidebar();
    void scene(float width, float height);
    void history(bool redo);
};
} // namespace nursery
