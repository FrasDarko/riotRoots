/// @file
/// @brief Assembly workbench. Call start(species) or open(path), then draw inside an ImGui window.
#pragma once
#include "prkos/procgen/vegetation/assembly.hpp"
#include "prkos/render/plant.hpp"
#include "studio/motion.hpp"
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
    Motion motion;
    std::array<BladePose, 67> bladePoses{};
    struct PickVertex {
        std::array<float, 3> position;
        float station;
    };
    std::optional<veg::Vec2> selectedTip{};
    struct Shape {
        std::vector<PickVertex> outline{};
        std::array<float, 3> tip{};
        build::Recipe recipe;
        prkos::paint::ModelHandle full{}, coarse{};
        std::vector<build::FlatVertex> projected;
        size_t fineCount{}, coarseCount{};
        double extent = 0, overhang = 0;
        int tier = 0;
        bool used = false;
    };
    std::vector<Shape> models;
    bool reverseOpaque = false;
    struct MapGroup {
        build::Recipe key;
        double largest = 0;
    };
    struct SurfaceUse {
        size_t organ, group, instance = 0;
        double pixels = 0;
        std::optional<size_t> neighbour{};
    };
    std::vector<MapGroup> mapGroups;
    std::vector<SurfaceUse> surfaceUses;
    prkos::paint::ModelHandle stem{}, core{}, grain{};
    struct CentreKey {
        veg::FlowerCentre shape;
        std::uint32_t seed;
        veg::Rgb pigment;
        bool operator==(const CentreKey&) const = default;
    };
    std::optional<CentreKey> centreKey;
    struct CentreMesh {
        prkos::paint::ModelHandle handle{};
        size_t triangles = 0;
    };
    std::array<CentreMesh, 2> centreMeshes{};
    std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> target{nullptr, SDL_DestroyTexture};
    size_t triangles = 0;
    size_t stemCount = 0, coreCount = 0, grainCount = 0;
    bool picking = false, centreOverlay = false;
    float sun = .8f;
    prkos::sokrat::ScaleSteps surfaceSteps;
    Shape& surface(const build::Recipe& r, int tier);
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
