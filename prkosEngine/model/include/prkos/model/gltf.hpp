/// @file
/// @brief Reads a model from a glTF 2.0 binary file (`.glb`).
/// @details Supported: triangle meshes with positions, normals, tangents, one set of texture
/// coordinates, up to four joint influences per vertex; one skin; metallic-roughness materials with
/// base colour, normal, metallic-roughness, occlusion and emissive images embedded as PNG. Everything
/// in the file's scene becomes one `Model`: meshes that are not skinned are placed by their nodes and
/// follow the joint they hang from, or a joint `root` when they hang from none.
///
/// Vertex colours are averaged into a copy of the primitive's material base colour (a vertex has none).
///
/// Not supported, and refused with a message that says so: files with external buffers or images,
/// sparse accessors, primitives that are not triangle lists, required extensions, more than 255
/// joints. Morph targets, cameras, lights and animations outside a requested rotation clip are ignored.
///
/// @code
///   prkos::model::Model skin = prkos::model::loadGlb(folder / "model.glb");
///   int hand = skin.findJoint("hand_R");
///   auto machine = prkos::model::loadGlb(folder / "crawler.glb", {"Look", 0.25, 1.75});
/// @endcode
#pragma once
#include "prkos/model/model.hpp"

#include <cstdint>
#include <filesystem>
#include <span>

namespace prkos::model {

/// @brief Select the LINEAR joint rotations of one glTF animation. Empty name skips all animations.
/// The interval in seconds maps to phases 0 and 1 of Joint::rotationAt.
struct RotationRange {
    std::string name;
    double fromSeconds = 0;
    double toSeconds = 0;
};

/// @brief Read a `.glb` file. @throws std::runtime_error naming the file and what is wrong with it.
Model loadGlb(const std::filesystem::path& file, const RotationRange& clip = {});
/// @brief Read a model from the bytes of a `.glb` file. @throws std::runtime_error
Model parseGlb(std::span<const std::uint8_t> bytes, std::string name = {}, const RotationRange& clip = {});

} // namespace prkos::model
