// Private render-only surface charts. A chart belongs to one extruded plate, never to a camera tile.
#pragma once
#include "painterScene.hpp"
#include "prkos/procgen/terrain/jsMath.hpp"

namespace prkos::terrain::paint {
struct RimPoint {
    double top{}, bottom{}, s{}, inset{}, fracture{}, tilt{}, fold{}, facet{}, overlap{};
};
// Signed coordinate in the unfolded plate, continuous at both the original and new folds.
struct PlateUV {
    double v, rise;
};
inline PlateUV unfold(const RimPoint& r, double depth, double y, double rise) {
    const double v = y - r.fold;
    const double slope = std::max(.06, rise) + r.fold / depth;
    return v < 0 ? PlateUV{v / slope, slope} : PlateUV{v, 1};
}
struct Stroke {
    double x{}, y{}, dx{}, dy{}, width{}, endWidth{};
};
struct Drainage {
    struct Channel {
        float x, y, dx, dy, width, flow, flux;
        bool end;
    };
    std::vector<Channel> segments;
    int width{}, height{};
    std::vector<std::vector<unsigned>> bins;
};
struct Stone {
    double x{}, y{}, radius{}, tone{};
    std::array<double, 8> radii{};
};
struct PlateChart {
    double left{}, step{}, depth{}, slab{};
    std::uint32_t seed{};
    std::optional<scene::Shear> shear;
    std::vector<RimPoint> rim;
    std::vector<Stroke> cracks;
    std::vector<Stone> stones;
    struct Bin {
        std::vector<unsigned> fractures, fragments;
    };
    std::vector<Bin> bins;
    double hardness{.5};
    size_t bin(double s) const;
    RimPoint at(double x) const;
};
struct FinishPlan {
    visual::WorldFrame frame;
    double dip{};
    std::vector<PlateChart> plates;
};
struct FinishSample {
    double tone{}, dx{}, dy{}, retreat{}, occlusion{}, hardness{}, guard{}, crack{}, flow{};
    Colour tint{};
    double mix{};
};
struct Geology {
    double hard{}, boundary{}, tone{}, seam{}, inclusion{};
    int bed{};
};
void planRunoff(PreparedScene::Data& d, const scene::Scene& scene, const PreparedScene::Data* previous,
                std::stop_token stop);
void runoffAt(FinishSample& out, const Drainage& field, const Finish& f, double x, double y, double pixel);
void planPlate(PlateChart& c, const Finish& finish, FinishStats& stats);
/// Signed relief of a stone or a fracture on the original unfolded chart.
double plateCut(const PlateChart& c, const Finish& f, double s, double v, double pixel, double rise);
void plateMaterial(const PlateChart& c, const Finish& f, double s, double v, double height, double safe,
                   double pixel, double rise, FinishSample& out);
double bedWarp(const Finish& finish, double x);
Geology geologyAt(const Finish& finish, double dip, double x, double y);
void prepareFinish(PreparedScene::Data& d, const scene::Scene& scene, const PreparedScene::Data* previous,
                   std::stop_token stop);
FinishSample finishAt(const PreparedScene::Data& d, const FaceInfo& face, double x, double y, double z,
                      double edge, double up, double pixel, double exposure, double walkFade);
} // namespace prkos::terrain::paint
