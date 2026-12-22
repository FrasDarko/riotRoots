/// @file
/// @brief Assembly workbench. Call start(species) or open(path), then draw inside an ImGui window.
#pragma once
#include "prkos/procgen/vegetation/assembly.hpp"
#include "prkos/render/plant.hpp"
#include "studio/navigation.hpp"
#include "studio/studio.hpp"
#include "view/parts.hpp"
namespace nursery {
class AssemblyEditor {
public:
    AssemblyEditor(SDL_GPUDevice* gpu, SDL_Renderer* screen, std::filesystem::path folder, Parts& parts)
        : device(gpu), renderer(screen), assets(std::move(folder)), library(parts) {}
    void start(const veg::Species& s);
    void open(const std::filesystem::path& file);
    void files(const veg::Species& s);
    void draw(float width, float height, veg::Frame frame);
    bool active = false, bloom = false, graph = false, guides = true;
    std::string selection = "petal.1", message;
    Navigation camera;
    bool surfaces = true, surfacePanel = false;

private:
    SDL_GPUDevice* device;
    SDL_Renderer* renderer;
    std::filesystem::path assets, path;
    Parts& library;
    struct Shape {
        build::Recipe recipe;
        prkos::paint::ModelHandle full{}, coarse{};
        std::vector<build::FlatVertex> projected;
        size_t fineCount{}, coarseCount{};
        double extent = 0;
        bool used = false;
    };
    std::vector<Shape> models;
    prkos::paint::ModelHandle stem{}, core{}, grain{};
    std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> target{nullptr, SDL_DestroyTexture};
    size_t triangles = 0;
    size_t stemCount = 0, coreCount = 0, grainCount = 0;
    bool picking = false;
    float sun = .8f;
    Shape& surface(const build::Recipe& r);
    const veg::Organ* render3D(int w, int h, double scale, const veg::Pose& pose, veg::Vec2 mouse);
    bool modifiers(const veg::Organ& n, veg::Blueprint& next, veg::Adjustment& e);
    std::unique_ptr<prkos::paint::PlantPreview> preview;
    veg::Blueprint draft;
    veg::Assembly plant, small;
    bool uploaded = false, low = false, scroll = true, dragging = false, save = false, overwrite = false;
    int lod = 0;
    char filename[1024]{};
    void replace(veg::Blueprint next);
    void hierarchy(float width, float height);
    void inspector(float width, float height);
    void canvas(float width, float height, veg::Frame frame);
};
} // namespace nursery
