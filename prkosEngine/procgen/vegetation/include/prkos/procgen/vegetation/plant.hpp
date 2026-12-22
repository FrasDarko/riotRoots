/// @file
/// @brief Flower descriptions, local habitat queries and the mesh shared by preview and play.
/// @details All points are local metres, +Y up, the root is (0,0). Angles in radians except *Deg.
/// @code
///   auto species = prkos::vegetation::load("flower.plant.json");
///   auto result = prkos::vegetation::resolve(species, {});
///   if (auto form = result.best()) { auto triangles = prkos::vegetation::bake(species, *form); }
/// @endcode
#pragma once
#include "prkos/math/vector.hpp"
#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace prkos::vegetation {
using math::Vec2;
using Rgb = std::array<float, 3>;
inline constexpr int generatorVersion = 1;
inline constexpr double degree = 0.017453292519943295;
enum class Shape { Upright, Left, Right, Low };
const char* name(Shape shape);

/// @brief Editable v4 traits for the alternating-leaf flower generator.
struct Species {
    std::string id = "nursery.test.flower";
    int traitsVersion = 1;
    std::uint32_t seed = 241;
    double height = 1.20, maxArc = 1.45, radius = .02, minScale = .70;
    int nodes = 6, petals = 9;
    std::uint32_t optional = 63;
    std::vector<Shape> variants{Shape::Upright, Shape::Left, Shape::Right, Shape::Low};
    std::vector<double> scales{1, .85, .7}, branchScales{1, .75, .50, 0};
    double maxWindDeg = 30, margin = .02, lightOpt = .75, moistureOpt = .60;
    double leafLength = .36, flowerRadius = .17, curvature = 1;
    Rgb leaf{.38f, .76f, .37f}, petal{1.f, .43f, .19f};
};
/// @throws std::runtime_error for an invalid field, including unsupported generator settings.
void validate(const Species& species);
Species load(const std::filesystem::path& path);
void save(const Species& species, const std::filesystem::path& path);
/// @brief Genotype independent of the site, pigment and number of optional organs.
std::uint32_t genotype(const Species& species);

enum class Status {
    Accepted,
    PendingData,
    NoSupport,
    InvalidSubstrate,
    TooLong,
    StemBlocked,
    RequiredOrganBlocked,
    GrowthBlocked,
    ReservedPath,
    Occupied,
    NoValidForm
};
const char* name(Status status);
/// @brief Axis-aligned solid, reserved passage or neighbouring plant in the root frame.
struct Obstacle {
    double left, right, bottom, top;
    double z = 0, halfDepth = .08;
    Status reason = Status::StemBlocked;
};
/// @brief One local snapshot. Support heights correspond to x = -3 cm, 0 and +3 cm.
struct Habitat {
    std::vector<Obstacle> obstacles;
    bool pending = false, substrate = true;
    double supportHalfWidth = .5;
    std::array<double, 3> supportHeights{};
    std::optional<double> light = .75, moisture = .60;
    double lightGradient = 0;
    std::vector<Obstacle> softCrowns;
};
struct Branch {
    int node{};
    double arc{}, scale{}, turn{}, phase{};
    Vec2 reach{};
    bool operator==(const Branch&) const = default;
};
/// @brief Four articulated segments and their cumulative distances. Branches keep their source IDs.
struct Form {
    Shape shape{};
    double scale{}, radius{}, flowerRadius{};
    std::array<Vec2, 5> axis{};
    std::array<double, 5> arc{};
    std::vector<Branch> branches;
    double left{}, right{}, clearance{}, leafArea{};
    std::uint32_t meshId{};
    bool operator==(const Form&) const = default;
};
struct Candidate {
    Form form;
    Status status = Status::Accepted;
    std::array<double, 5> scores{}; ///< Weighted size, clearance, light, crown and motion.
    double score{};
};
struct Selection {
    std::vector<Candidate> candidates;
    int chosen = -1;
    Status status = Status::NoValidForm;
    double density = 1;
    const Form* best() const {
        return chosen < 0 ? nullptr : &candidates[chosen].form;
    }
};
/// @brief Evaluate every legal combination. No clock, camera or world position enters the decision.
Selection resolve(const Species& species, const Habitat& habitat);
/// @brief Signed-distance limit applied to the sum of contact and wind.
double limitedAngle(double raw, double left, double right);
/// @brief Distance from the segment to the XY rectangle, zero on intersection.
double clearance(Vec2 a, Vec2 b, const Obstacle& box);
/// @brief Axes at the given signed bend and the position along a bent axis.
std::array<Vec2, 5> bent(const Form& form, double angle);
Vec2 point(const Form& form, const std::array<Vec2, 5>& axis, double arc);

/// @brief Static vertex. The segment locates the pivot, the local offset grows from it.
/// phase is negative for a rigid organ. Group 0 is the stem and 33 the flower.
struct Vertex {
    float arc{}, segment{}, x{}, y{};
    float start{}, end{}, phase{}, group{};
    Rgb colour{};
    std::array<float, 3> normal{};
    std::array<float, 2> uv{};
};
using Mesh = std::vector<Vertex>;
Mesh bake(const Species& species, const Form& form);
/// @brief The same resolved form at the field's reduced resolution.
Mesh bakeReduced(const Species& species, const Form& form);
/// @brief Write derived geometry and bindings separately from the editable species.
void exportForm(const Species& species, const Form& form, const Mesh& mesh,
                const std::filesystem::path& path);
struct Frame {
    double growth = 1, seconds = 0, wind = .5, contact = 0;
};
/// @brief The four joint transforms, shared by GPU and CPU reference.
struct Pose {
    std::array<std::array<float, 4>, 4> joints{}, spans{};
    std::array<float, 4> clock{};
};
Pose animate(const Form& form, Frame frame);
Vec2 deform(const Vertex& vertex, const Pose& pose);
} // namespace prkos::vegetation
