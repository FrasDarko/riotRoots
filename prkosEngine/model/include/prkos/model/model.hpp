/// @file
/// @brief A 3D model as plain data: one mesh of skinned triangles, its materials, images and joints.
/// @details This is what a character skin, a held item or any other modelled thing is once loaded or
/// generated, and what the renderer draws. It has no GPU objects and no file format: `loadGlb` reads
/// one from a file (gltf.hpp), a generator builds one in code, and the renderer takes either.
///
/// **Space.** glTF's: metres, +Y up, right-handed. A character faces +Z with its left at +X.
///
/// **Joints.** Every vertex follows up to four joints by weight. A model that was not skinned gets
/// one joint, `root`, at the origin, so everything is drawn the same way: with a `Palette`, one
/// matrix per joint, taking the model as modelled to where it is now.
///
/// @code
///   using namespace prkos::model;
///   Model crate = loadGlb("assets/items/crate/model.glb");
///   Palette palette = restPalette(crate);                           // as modelled
///   palette[0] = toJointMatrix(prkos::math::Affine::translation({2, 0, 0}));   // moved 2 m along X
///   prkos::math::Vec3 corner = skinned(crate, palette, 0);          // where vertex 0 is now
/// @endcode
#pragma once
#include "prkos/math/affine.hpp"
#include "prkos/math/vector.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace prkos::model {

/// @brief One vertex. The layout is what the renderer uploads as it is.
struct Vertex {
    std::array<float, 3> position{};
    std::array<float, 3> normal{0, 0, 1};
    std::array<float, 4> tangent{1, 0, 0, 1}; ///< xyz along +U of the texture; w the bitangent's sign.
    std::array<float, 2> uv{};
    std::array<std::uint8_t, 4> joints{};     ///< Indices into `Model::joints`.
    std::array<float, 4> weights{1, 0, 0, 0}; ///< Add up to 1.
};

/// @brief A PNG file, or ready-to-upload RGBA bytes from a procedural material.
struct Image {
    std::string name;
    std::vector<std::uint8_t> encoded;
    int width = 0; ///< Read from the PNG header; 0 when the data is not a PNG.
    int height = 0;
    bool rgba8 = false; ///< When true, encoded contains width * height tightly packed RGBA8 pixels.
};

enum class AlphaMode { Opaque, Mask, Blend };

/// @brief A surface, in glTF's metallic-roughness terms. Image indices are into `Model::images`, -1
/// for none.
struct Material {
    std::string name;
    std::array<float, 4> baseColour{1, 1, 1, 1}; ///< Linear; multiplies the base colour image.
    float metallic = 1;
    float roughness = 1;
    std::array<float, 3> emissive{};
    int baseColourImage = -1;        ///< sRGB colour, alpha.
    int normalImage = -1;            ///< Tangent-space normal.
    int metallicRoughnessImage = -1; ///< G roughness, B metallic.
    int occlusionImage = -1;         ///< R ambient occlusion; often the same image as above.
    int emissiveImage = -1;          ///< sRGB.
    float normalScale = 1;
    float occlusionStrength = 1;
    AlphaMode alphaMode = AlphaMode::Opaque;
    float alphaCutoff = 0.5f;
    bool doubleSided = false;
};

/// @brief A run of triangles with one material.
struct Part {
    std::string name;
    std::uint32_t firstIndex = 0;
    std::uint32_t indexCount = 0;
    int material = -1; ///< Index into `Model::materials`; -1 draws a plain grey surface.
};

/// @brief A joint rotation relative to its bind orientation, timed in fractions of the chosen clip range.
struct RotationKey {
    double phase;
    math::Quat rotation;
};

/// @brief A joint: something part of the mesh follows.
struct Joint {
    std::string name;
    int parent = -1;   ///< Index of the joint it hangs from, or -1.
    math::Affine bind; ///< Its frame in model space as modelled.
    math::Affine inverseBind;
    std::vector<RotationKey> rotations{}; ///< Empty unless the caller selected an animation on load.

    /// @brief Interpolate in local axes. Holds the end poses outside the keys and returns identity without
    /// keys.
    math::Quat rotationAt(double phase) const;
};

/// @brief One matrix per joint as the renderer takes it: three rows of four, row-major.
using JointMatrix = std::array<float, 12>;
using Palette = std::vector<JointMatrix>;

/// @brief A model.
struct Model {
    std::string name;
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices; ///< Triangles, three per face, counter-clockwise from outside.
    std::vector<Part> parts;
    std::vector<Material> materials;
    std::vector<Image> images;
    std::vector<Joint> joints;
    math::Vec3 lowest; ///< Corner of the bounding box as modelled.
    math::Vec3 highest;

    std::size_t triangleCount() const {
        return indices.size() / 3;
    }
    /// @return The index of the joint with this name, or -1.
    int findJoint(std::string_view name) const;
};

/// @brief A transform as a `JointMatrix`.
JointMatrix toJointMatrix(const math::Affine& transform);
/// @brief The palette that leaves the model as modelled: identity for every joint.
Palette restPalette(const Model& model);
/// @brief The palette for joints placed at `world`: `world[i] * joints[i].inverseBind`.
/// @pre `world.size() == model.joints.size()`.
Palette paletteFor(const Model& model, const std::vector<math::Affine>& world);
/// @brief Where a vertex is under a palette. The renderer does the same on the GPU; this is for tests
/// and tools.
math::Vec3 skinned(const Model& model, const Palette& palette, std::size_t vertex);

/// @brief Recompute `lowest` and `highest` from the vertices.
void measure(Model& model);
/// @brief Give every vertex a tangent from its triangles' texture coordinates (for normal maps), where
/// the file had none. Vertices without usable texture coordinates get a tangent across their normal.
void computeTangents(Model& model);
/// @brief Give every vertex the area-weighted normal of its triangles.
void computeNormals(Model& model);

} // namespace prkos::model
