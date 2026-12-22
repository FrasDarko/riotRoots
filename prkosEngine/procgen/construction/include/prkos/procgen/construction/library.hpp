/// @file
/// @brief Named compiled surface generators, their inputs and portable references to shared materials.
/// @code
///   using namespace prkos::construction;
///   Library shapes;
///   auto materials=loadMaterials(assets/"materials/surfaces.json");
///   auto prepared=shapes.prepare(Recipe{},materials);
/// @endcode
#pragma once
#include "prkos/procgen/construction/mesh.hpp"
#include <filesystem>

namespace prkos::construction {
using Colour = std::array<float, 3>;
struct Material {
    std::string id;
    Colour base{}, tip{};
    float roughness{}, metallic{};
};
enum class Modifier { Depth, Twist, Bend };
struct Recipe {
    std::string geometry = "profile", material = "orchid";
    double length = .82, radius = .27, depth = .42, bend = .13, twist = 38, crease = 135;
    std::array<double, 3> widths{.40, 1., .86};
    float gradient = 1, grain = 0;
    std::vector<Modifier> order{Modifier::Depth, Modifier::Twist, Modifier::Bend};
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
                     int resolution = 80) const;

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
