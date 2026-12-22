/// @file
/// @brief Shared construction of a skinned `model::Model` built from closed surfaces ("patches") - the shapes
/// models are made of (lofts through rings, surfaces of revolution, convex hulls, prisms, tori), their
/// normals, their materials and the joints their points follow.
/// @details Every shape is made in model space (glTF's: metres, +Y up) and its points carry the joints they
/// follow. `ModelBuilder::add` gives a patch its normals - averaged across edges flatter than a crease
/// angle, split across sharper ones - and appends it under a material; `finish` makes one part per material.
/// @code
///   using namespace prkos::construction;
///   ModelBuilder builder("bud");
///   auto w = rigid(builder.joint("root", -1, {}));
///   builder.add(sphere({}, .1, {0,1,0}, 24, 12, w), builder.material("leaf",0x498c49,.6f,0));
///   auto bud = builder.finish();
/// @endcode
#pragma once
#include "prkos/math/vector.hpp"
#include "prkos/model/model.hpp"

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace prkos::construction {

using math::Vec2;
using math::Vec3;

/// @brief Up to four joints a point follows, with weights that add up to 1.
struct Influence {
    std::array<int, 4> joints{};
    std::array<double, 4> weights{1, 0, 0, 0};
};
/// @brief A point that follows one joint.
Influence rigid(int joint);
/// @brief A point between joints `a` and `b`, `toB` (0..1) of the way to `b`.
Influence blend(int a, int b, double toB);

/// @brief A surface under construction: points with their influences, and triangles of point indices,
/// counter-clockwise seen from outside.
struct Patch {
    std::vector<Vec3> points;
    std::vector<Influence> influences;
    std::vector<std::array<std::uint32_t, 3>> triangles;

    std::uint32_t point(Vec3 p, const Influence& w);
    void triangle(std::uint32_t a, std::uint32_t b, std::uint32_t c);
    /// Two triangles; `a b c d` counter-clockwise seen from outside.
    void quad(std::uint32_t a, std::uint32_t b, std::uint32_t c, std::uint32_t d);
    /// Turn every triangle the other way.
    void flip();
    /// Append another patch.
    void append(const Patch& other);
};

/// @brief Turn a closed patch's triangles outward if they face in (by the sign of its enclosed volume).
void orientOutward(Patch& patch);

/// @brief A ring of a loft: points around the tube, all rings with the same count and the same sense.
struct Ring {
    std::vector<Vec3> points;
    Influence influence;
};
/// @brief A ring of `count` points `centre + a cos f + b sin f`, f from 0 in equal steps.
std::vector<Vec3> ellipse(Vec3 centre, Vec3 a, Vec3 b, int count);

/// @brief A tube through rings, each end closed by a dome of the given height along the tube (0: flat; a
/// negative height leaves the end open). The dome's rings follow the end ring's joints. Oriented outward.
Patch loft(std::span<const Ring> rings, double startDome, double endDome, int domeRings = 3);

/// @brief A surface of revolution about the axis from `origin` along unit `axis`: `profile` holds (distance
/// along the axis, radius) from one end to the other; an end of radius 0 is a single point. `across` is a
/// unit vector at right angles to the axis where the angle starts; `squash` scales the radius along
/// `cross(axis, across)` (1: round). One influence for all of it. Oriented outward.
Patch revolve(Vec3 origin, Vec3 axis, Vec3 across, std::span<const Vec2> profile, int around,
              const Influence& w, double squash = 1);
/// @brief A sphere (or an ellipsoid of radii `r`, `r`, `r * squash` by `revolve`'s frame).
Patch sphere(Vec3 centre, double r, Vec3 axis, int around, int bands, const Influence& w);
/// @brief A rod from `a` (radius `ra`) to `b` (radius `rb`): a hemisphere on each end, the frustum
/// between their rims.
Patch capsule(Vec3 a, Vec3 b, double ra, double rb, int around, const Influence& w);
/// @brief A ring of radius `major` about `normal` through `centre`, its tube of radius `minor`.
Patch torus(Vec3 centre, Vec3 normal, double major, double minor, int around, int tube, const Influence& w);

/// @brief The convex hull of points, each with its own influence (points inside it are dropped). Needs
/// four points not in one plane; returns an empty patch otherwise.
Patch hull(std::span<const Vec3> points, std::span<const Influence> influences);

/// @brief A prism: the convex polygon `profile` (counter-clockwise in `u`, `v`) extruded along
/// `w = cross(u, v)` from `w0` to `w1`. `sides` gets the walls and the face at `w0`, `face` the face at `w1`.
void prism(std::span<const Vec2> profile, Vec3 origin, Vec3 u, Vec3 v, double w0, double w1,
           const Influence& w, Patch& sides, Patch& face);

/// @brief Builds the model: joints, materials, patches.
class ModelBuilder {
public:
    explicit ModelBuilder(std::string name);

    /// @return The joint's index. Its bind frame is a translation to `pivot` (model metres).
    int joint(std::string name, int parent, Vec3 pivot);
    /// @param srgb 0xRRGGBB. @param emission How much of the colour it gives off by itself (0..1).
    /// @param alpha Below 1 the surface is blended over what is behind it.
    /// @return The material's index.
    int material(std::string name, std::uint32_t srgb, float roughness, float metallic, float emission = 0,
                 float alpha = 1);
    /// @brief Append a patch under a material, its normals averaged across edges whose faces meet at less
    /// than `creaseDeg` and split across sharper ones.
    void add(const Patch& patch, int material, double creaseDeg = 180, std::span<const Vec2> uv = {});
    /// @brief The model: one part per material that has triangles, measured, with tangents.
    model::Model finish();

    const model::Model& model() const {
        return model_;
    }

private:
    model::Model model_;
    std::vector<std::vector<std::uint32_t>> indices_; ///< By material.
};

/// @brief Move a finished model, its joints with it, up or down until its lowest point is on Y = 0.
void setDown(model::Model& model);

/// @brief The linear value of an sRGB channel (0..1).
float linearOf(float srgb);
/// @brief `smoothstep` on 0..1, clamped.
double smooth01(double t);

} // namespace prkos::construction
