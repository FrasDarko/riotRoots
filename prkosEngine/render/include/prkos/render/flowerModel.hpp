/// @file
/// @brief Side-view assembly surfaces shared by the workbench and level flowers.
/// @code
///   prkos::paint::FlowerModel model(surfaces);
///   model.prepare(recipe, rig);
///   model.begin(view.scale);
///   model.append(batch, recipe, rig, motion, pose, view);
///   model.finish();
/// @endcode
#pragma once
#include "prkos/procgen/vegetation/motion.hpp"
#include "prkos/render/flowerMaterials.hpp"
#include "prkos/sokrat/scaleSteps.hpp"
#include <deque>
namespace prkos::paint {
namespace veg = prkos::vegetation;
/// Palettes must keep stable addresses until drawModels has consumed the whole batch.
struct FlowerBatch {
    std::vector<ModelInstance> scene;
    std::deque<veg::BladePose> palettes;
};
struct FlowerView {
    int w, h;
    double scale;
    veg::Vec2 centre;
    WorldPoint root{};
    float height = 1;
    int lod = 0;
    bool low = false, picking = false;
    std::string_view selection{};
    veg::Vec2 mouse{};
};
/// One surface cache per species. Prepare after an edit, begin and finish once per batch.
/// The material owner and its renderer must outlive the cache.
class FlowerModel {
public:
    explicit FlowerModel(FlowerMaterials& owner) : library(owner) {}
    FlowerModel(const FlowerModel&) = delete;
    FlowerModel& operator=(const FlowerModel&) = delete;
    ~FlowerModel();
    void prepare(const veg::Blueprint& next, const veg::Assembly& full);
    void begin(double scale);
    const veg::Organ* append(FlowerBatch& batch, const veg::Blueprint& draft, const veg::Assembly& plant,
                             const veg::Motion& motion, const veg::Pose& pose, const FlowerView& view);
    void finish();
    size_t shapes() const {
        return models.size();
    }
    size_t triangles = 0;
    std::optional<veg::Vec2> selectedTip{};

private:
    FlowerMaterials& library;
    double detailScale = 0;
    struct PickVertex {
        std::array<float, 3> position;
        float station;
    };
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

    size_t stemCount = 0, coreCount = 0, grainCount = 0;
    bool centreOverlay = false;
    prkos::sokrat::ScaleSteps surfaceSteps;
    Shape& surface(const build::Recipe& r, int tier);
};
} // namespace prkos::paint
