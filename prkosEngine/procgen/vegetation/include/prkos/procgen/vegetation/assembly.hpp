/// @file
/// @brief Editable open-ground assembly. auto a = assemble(loadAssembly("aster.assembly.json"));
#pragma once
#include "prkos/procgen/construction/library.hpp"
#include "prkos/procgen/vegetation/plant.hpp"
#include <map>

namespace prkos::vegetation {
enum class OrganKind { Stem, Leaf, Head, Petal, Centre };
struct Adjustment {
    double length = 1, width = 1, angle = 0;
    bool visible = true;
    std::optional<Rgb> pigment;
    std::optional<construction::Recipe> surface;
    bool operator==(const Adjustment&) const = default;
};
/// Optional alternative to the original disc of florets. Sizes are relative to the centre.
struct FlowerCentre {
    int stamens = 36;
    double pistil = .42;
    Rgb colour{.64f, .74f, .31f};
    bool operator==(const FlowerCentre&) const = default;
};
struct Stamen {
    Vec2 base, tip;
};
/// Positions in the centre's unit disc, shared by the side projection and 3D model.
std::vector<Stamen> stamenLayout(const FlowerCentre& centre, std::uint32_t seed);
/// Concentric whorls share a radial, vertical and depth envelope, outer to inner.
struct Whorl {
    int count = 1;
    double angle = 0, length = 1, overlap = 1, tilt = 0, height = 0;
    bool operator==(const Whorl&) const = default;
};
struct Bloom {
    bool spiral = false;
    double openness = 1, variation = .06;
    std::vector<Whorl> layers;
    std::array<math::Vec3, 3> envelope{{{1, 0, 0}, {.75, 0, .1}, {.45, 0, .2}}};
    bool operator==(const Bloom&) const = default;
};
struct Placement {
    Vec2 direction;
    double width = 1, depth = 0, phase = 0;
};
std::vector<Placement> petalLayout(const Bloom& bloom, int count, std::uint32_t seed);
/// Sparse overrides keyed by source node or petal slot, independent of resolution.
struct Blueprint {
    Species species;
    std::map<std::string, Adjustment> edits;
    construction::Recipe petals{"profile", "petal",          1,    .14,  .24, .028, 24,
                                150,       {.21, .86, 1.35}, .93f, .055f};
    construction::Recipe leaves{"profile", "leaf", 1, .19, .16, .065, 36, 140, {.56, 1.45, .14}, .84f, .07f};
    std::optional<FlowerCentre> centre{};
    std::optional<Bloom> bloom{};
};
struct Organ {
    std::string id, parent;
    OrganKind kind;
    int slot;
    size_t first, count;
    Vertex anchor, tip;
    Rgb pigment;
    bool visible;
    double widthScale = 1, depth = 0;
};
struct Assembly {
    struct Floret {
        Vertex centre, edge;
    };
    std::vector<Floret> florets;
    Form form;
    Mesh mesh;
    std::vector<Organ> organs;
    const Organ* find(const std::string& id) const;
    /// Return the topmost visible organ in world metres (+Y up).
    const Organ* pick(Vec2 point, const Pose& pose) const;
};
/// Supply the shared materials to bake authored surface colours into the 2D vertices.
Assembly assemble(const Blueprint& input, bool reduced = false,
                  std::span<const construction::Material> materials = {});
Blueprint loadAssembly(const std::filesystem::path& path);
void saveAssembly(const Blueprint& input, const std::filesystem::path& path);
} // namespace prkos::vegetation
