/// @file
/// @brief Named compiled surface generators, their inputs and portable references to shared materials.
/// @code
///   using namespace prkos::construction;
///   Library shapes;
///   auto materials=loadMaterials(assets/"materials/surfaces.json");
///   auto prepared=shapes.prepare(Recipe{},materials);
/// @endcode
#pragma once
#include "prkos/procgen/construction/spline.hpp"
#include <filesystem>

namespace prkos::construction {
using Colour = std::array<float, 3>;
struct Material {
    std::string id;
    Colour base{}, tip{};
    float roughness{}, metallic{};
};
enum class Modifier { Depth, Twist, Bend, Ruffle, Lobes };
struct Lobes {
    int count = 5;
    float depth = .62f, offset = .18f;
    bool operator==(const Lobes&) const = default;
};
struct Ruffle {
    float folds = .32f, edge = .35f, asymmetry = 0, phase = 0;
    bool operator==(const Ruffle&) const = default;
};
struct PigmentLayers {
    float spot = 0, reach = .36f, veins = 0;
    Colour colour{.06f, .05f, .09f};
    float opacity = 1;
    bool operator==(const PigmentLayers&) const = default;
};
enum class Venation { None, Pinnate, Parallel };
struct Anatomy {
    Venation type = Venation::None;
    int branches = 6;
    float sweep = .55f, curvature = .3f, fold = 0;
    bool operator==(const Anatomy&) const = default;
};
enum class Channel { Pigment, Height, Roughness, Thickness, Occlusion };
enum class Mask { All, Edge, Base, Tip, Center, Veins, Noise, Folds, Fibres };
enum class Blend { Replace, Multiply, Screen, Overlay };
struct Layer {
    Channel channel = Channel::Pigment;
    Mask mask = Mask::All;
    Blend blend = Blend::Replace;
    float strength = .5f, reach = .5f;
    Colour value{1, 1, 1}; ///< Scalar channels use red.
    bool operator==(const Layer&) const = default;
};
struct Recipe {
    std::string geometry = "profile", material = "orchid";
    double length = .82, radius = .27, depth = .42, bend = .13, twist = 38, crease = 135;
    std::array<double, 3> widths{.40, 1., .86};
    float gradient = 1, grain = 0;
    std::vector<Modifier> order{Modifier::Depth, Modifier::Twist, Modifier::Bend};
    PigmentLayers layers{};
    Ruffle ruffle{};
    Lobes lobes{};
    Anatomy anatomy{};
    std::vector<Layer> stack{};
    SplineSurface spline{};
    bool operator==(const Recipe&) const = default;
};
/// Grey detail map shared with a material pack. Empty means an untextured surface.
struct Tone {
    unsigned width{}, height{};
    std::vector<std::uint8_t> pixels;
};
struct FlatVertex {
    Vec2 point;
    Colour colour;
};
struct Prepared {
    model::Model full, reduced;
    std::vector<FlatVertex> projected; ///< Side view, triangles in drawing order, Y up.
};
/// Sample a validated recipe in local UV coordinates for the baked side projection.
Colour surfaceColour(const Material& material, const Recipe& recipe, const Tone& tone, float u, float v);
/// Size along the part in screen pixels determines which maps are needed.
int mapSize(double pixels);
/// Return just the inputs that affect the baked maps, independent of geometry and pose.
Recipe mapRecipe(const Recipe& recipe);
/// Bake one material into a model with no geometry. Images are RGBA8 in colour, normal, properties order.
model::Model bake(const Recipe& r, std::span<const Material> materials, const Tone& tone, int size);
/// Phase shared by the edge and the secondary veins. Integer values are lobe tips.
double lobePhase(const Lobes& lobes, double t, bool right);
using Generator = Patch (*)(const Recipe&, int);
struct Entry {
    std::string id;
    Generator build;
};
/// Register generators at setup, then share a const library across workers.
class Library {
public:
    Library();
    void registerShape(std::string name, Generator build);
    std::span<const Entry> entries() const {
        return shapes;
    }
    void validate(const Recipe& recipe, std::span<const Material> materials) const;
    Prepared prepare(const Recipe& recipe, std::span<const Material> materials, const Tone& tone = {},
                     int resolution = 80, bool includeMaps = true) const;

private:
    std::vector<Entry> shapes;
};
/// Position of the editable width handle at the given section, in local metres.
Vec2 handle(const Recipe& recipe, int index);
/// Validate parameter ranges and modifier order independently of an asset registry.
void validateParameters(const Recipe& recipe);
/// Embedded recipe codec. Resolve material IDs against the host library before rendering.
std::string encodeRecipe(const Recipe& recipe);
Recipe decodeRecipe(const std::string& data);
std::vector<Material> loadMaterials(const std::filesystem::path& path);
Recipe loadRecipe(const std::filesystem::path& path, const Library& library,
                  std::span<const Material> materials);
void saveRecipe(const Recipe& recipe, const std::filesystem::path& path, const Library& library,
                std::span<const Material> materials);
} // namespace prkos::construction
