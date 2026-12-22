/// @file
/// @brief 3D models drawn in the painterly world: a handle to a model uploaded once, and the instances drawn
/// with it every frame.
/// @details Any `prkos::model::Model` can be drawn: a skinned character, a held item, a prop, a machine. It
/// is uploaded to the GPU once (PainterlyRenderer::uploadModel: its vertices and triangles, its images
/// decoded with their mipmaps) and drawn every frame as instances, which cost nothing but their uniforms.
///
/// **Space.** A model stands in the level's plane characters move in (the gameplay plane,
/// Perspective::gameplayDepthM behind the front of what they walk on). Its palette takes it, as modelled, to
/// metres from `ModelInstance::origin` in the level's axes: x right, y down, z away from the viewer (as
/// prkos::character::SkinPose gives it). A point d metres behind the gameplay plane is drawn rise x d higher,
/// as the rock and the buildings are, so a model stands in the same oblique view and lies in the same depths
/// for the shadows.
///
/// **Light.** Models are lit by the level's sun and ambient
/// light, its daylight and lamps; they receive the shadows of rock, buildings and other models and cast their
/// own on everything but themselves, from a few capsules that follow their joints (PainterlyRenderer::draw).
/// Without a level, PainterlyRenderer::drawModels lights them with a plain light and no shadows.
///
/// @code
///   using namespace prkos;
///   auto batter = model::loadGlb(info.modelFile());
///   paint::ModelHandle handle = painter.uploadModel(batter);          // once; throws on a bad model
///
///   // every frame
///   character::SkinPose placed;
///   skin.pose(body, solved, placed);
///   const paint::ModelInstance her{.model = handle,
///                                  .origin = {placed.originM.x, placed.originM.y},
///                                  .depthM = placed.originM.z,
///                                  .palette = placed.palette};
///   painter.draw(camera, viewport, look, false, level, {&her, 1});
///
///   painter.releaseModel(handle);                                     // frees its GPU memory
/// @endcode
#pragma once
#include "prkos/geometry/worldScale.hpp"
#include "prkos/model/model.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace prkos::paint {
/// The most joints a model may have: one draw takes its palette as one uniform block, under SDL's 4 KiB
/// (85 matrices of 48 bytes).
inline constexpr std::size_t maxModelJoints = 85;

/// @brief A model uploaded to a PainterlyRenderer (uploadModel). Zero is no model.
struct ModelHandle {
    std::uint32_t id{};
    explicit operator bool() const {
        return id != 0;
    }
    bool operator==(const ModelHandle&) const = default;
};

/// @brief One model drawn in one frame.
struct ModelInstance {
    ModelHandle model;
    /// Where the model's palette is measured from: level metres in the gameplay plane (x right, y down).
    WorldPoint origin{};
    /// How far behind the gameplay plane the origin lies, metres (negative: in front of it).
    double depthM = 0;
    /// One matrix per joint of the model (Model::joints): the model as modelled to metres from `origin`, in
    /// the level's axes (x right, y down, z away from the viewer). Borrowed for the call that draws it.
    std::span<const model::JointMatrix> palette;
    /// Multiplies the base colour (linear) and its alpha: 1 leaves the model as it is.
    std::array<float, 4> tint{1, 1, 1, 1};
    /// Intensity of directional glass emission. Zero keeps the material's ordinary glTF emission.
    float glassGlow = 0;
    /// Optional shared colour, normal and packed property images (uploadMaps).
    ModelHandle maps{};
    /// Fade mapped relief and thin-surface transmission independently of opacity.
    float mapDetail = 1, transmission = 0;
    /// Signed amount of close-range shading from a neighbouring surface, in UV space.
    float contactShade = 0;
    /// Opaque draws submitted in reverse order keep the first fragment at equal depth.
    bool firstAtDepth = false;
};
} // namespace prkos::paint
