/// @file
/// @brief Baked plant prototypes and static, spatially indexed vegetation in world metres (+Y down).
/// @code
///   auto library = prkos::vegetation::loadLibrary("meadow.library.json");
///   auto field = prkos::vegetation::plantField(library, surfaces);
///   prkos::vegetation::View view;
///   auto visible = prkos::vegetation::select(field, view);
/// @endcode
#pragma once
#include "prkos/procgen/vegetation/assembly.hpp"
#include "prkos/procgen/vegetation/meadow.hpp"
#include <map>
#include <span>

namespace prkos::vegetation {
/// @brief One open-ground form with full and simplified meshes sharing the same joints.
struct Model {
    Species species;
    Form form;
    Mesh near, far;
    double radius{}; ///< Conservative reach from the root, including wind.
};
/// @brief Portable model set and procedural grass profile.
struct Library {
    std::vector<Model> flowers;
    double grassHeight = .30, flexibility = .48;
};
/// Prepared rigs are indexed like the projected models in the field library.
struct Garden {
    struct Flower {
        Blueprint recipe;
        Assembly rig; ///< Both meshes are owned by the matching library entry.
    };
    Library library;
    std::vector<Flower> assemblies;
    std::vector<MeadowZone> meadow{};
};
/// Prepare one assembly or a bounded manifest of sibling assemblies, once per level edit.
Garden loadGarden(const std::filesystem::path& path, std::span<const construction::Material> materials);
/// @brief Resolve each species once. Throws if no open-ground form fits.
Library makeLibrary(std::span<const Species> species);
/// @brief Write the versioned model set and both triangle lists.
void exportLibrary(const Library& library, const std::filesystem::path& path);
/// @brief Read the meshes without running the generator. Rejects incompatible formats.
Library loadLibrary(const std::filesystem::path& path);

/// @brief Independently projected planes, ordered back to front.
enum class Plane { Back, Ground, Front };
/// @brief Automatic selects by projected adult height with per-view hysteresis.
enum class FlowerDetail { Automatic, Full, Reduced, Coverage };
enum class Grass { Automatic, Blades, Tufts, Strip };
inline constexpr int cellMetres = 8, maskSide = 128;
/// @brief A point on a support in world metres.
/// Clearance is measured from the surface to the nearest obstruction above it.
struct Knot {
    Vec2 position;
    double clearance = 20;
    double depth = .22;    ///< Thickness available for moss on existing rock.
    bool plantNext = true; ///< False keeps the following arc interval bare without renumbering roots.
};
/// @brief One preselected flower. The projected offset is relative to the walk in metres.
struct FlowerSite {
    double arc, offset, scale, warmth;
    std::size_t model;
};
/// @brief One uninterrupted left-to-right polyline. Give separated spans distinct surface IDs.
struct Surface {
    std::uint64_t owner{}, id{};
    Plane plane = Plane::Ground;
    std::vector<Knot> knots;
    double moisture = .75;
    bool flowers = true;
    double density = 1;              ///< Proportion of the surface to plant, in seeded half-metre patches.
    double flowerChance = .65;       ///< Probability per half-metre flower site.
    double grassDensity = 1;         ///< Proportion of half-metre intervals carrying grass.
    bool mossAcross = false;         ///< Grow patches throughout the atlas, without a vertical falloff.
    std::vector<FlowerSite> sites{}; ///< Sorted meadow sites in place of random half-metre samples.
};
/// @brief A solid boundary or the corners of a rectangular clearing, in metres.
struct Segment {
    Vec2 a, b;
};
/// @brief Refine terrain supports against nearby rock and building edges. Keep the original arc through gaps.
void fitTerrain(std::span<Surface> supports, std::span<const Segment> edges,
                std::span<const Segment> clearings);
/// @brief Fixed GPU layout shared by instances and strip vertices.
struct Root {
    float x{}, y{}, height{}, phase{};
    float dx{}, dy{}, arc{}, activation{};
    bool operator==(const Root&) const = default;
};
/// @brief Row 0 is shared with the soil, row -1 closes the soil below the strip.
struct SectionVertex {
    Root root;
    float row{}, firstPage{}, depth{};
};
/// @brief Contiguous range of static indices or instances.
struct Range {
    std::uint32_t first{}, count{};
};
/// @brief Surface binding and arc interval with one spatial cell as owner.
struct Patch {
    std::uint64_t owner{}, surface{};
    Plane plane{};
    double begin{}, end{};
    float activation{};
    Range blades, tufts, grass, soil, cover;
    std::vector<Range> flowers;
    int column{}, row{};
};
/// @brief One segment of a patch's band. Mean petal colour weighted by projected bloom diameter.
struct BloomBand {
    float x0{}, y0{}, x1{}, y1{};
    Rgb pigment{};
    float activation{};
};
/// @brief Resident buffers shared by all cameras. Source count counts blades before grouping.
struct Field {
    std::vector<Root> roots;
    std::vector<BloomBand> bands;
    std::size_t flowerCount{};
    double maxDiameter{};
    std::vector<SectionVertex> sections;
    std::vector<std::uint32_t> indices;
    std::vector<std::uint8_t> moss;
    int atlasSide{};
    std::map<std::pair<int, int>, std::vector<Patch>> cells;
    double reach{}, grassHeight{}, flexibility{};
    std::vector<double> flowerHeights;
    std::size_t sourceCount{};
};
/// @brief Bake a static field from immutable inputs. Safe to run on a worker thread.
Field plantField(const Library& library, std::span<const Surface> surfaces, std::uint32_t seed = 241);
/// @brief Repeatable 100 m reference ground. Rolling includes three independent supports.
/// Room limits the vertical clearance in the ground plane. The flat benchmark has no flowers.
std::vector<Surface> meadow(bool flat = false, double room = 20, double moisture = .75);
/// @brief Flat 3 km support with flowers, 300,000 grass sources at full headroom.
std::vector<Surface> longMeadow(double room = 20, double moisture = .75);
/// @brief Signed local bend with smooth radial falloff. Zero radius disables the contact.
struct Contact {
    Vec2 position{};
    double radius{}, strength{};
    Plane plane = Plane::Ground;
};
/// @brief Per-camera controls and LOD history. Growth sweeps over each support from left to right.
struct View {
    Vec2 centre{50, 0};
    int width = 1280, height = 720;
    double scale = 128; ///< Pixels per metre on the ground plane.
    Frame frame;
    std::array<Contact, 4> contacts{};
    Grass grass = Grass::Automatic;
    FlowerDetail flowerDetail = FlowerDetail::Automatic;
    bool economical = false; ///< SOKRAT may lower automatic detail, never a manual selection.
    std::array<bool, 3> coverage{};
    bool flowers = true, moss = true, soil = true, layers = true, grassEnabled = true;
    bool mossOverlay = false; ///< Blend just the moss into an existing terrain instead of painting soil.
    double walkSpan = 0;      ///< Projected width of a shared walk. Both rows then track the terrain at 1:1.
    std::array<Grass, 3> previous{};
    std::array<std::vector<bool>, 3> detailed;
    bool meadow = false; ///< Flower phase also encodes local palette warmth on planted beds.
};
/// @brief Camera for one plane in metres and pixels per metre.
struct Projection {
    Vec2 centre;
    double scale;
};
/// @brief Apply the depth factor to this camera.
Projection project(const View& view, Plane plane);
/// @brief Frame-local references to the patches in the expanded view.
struct Visible {
    std::array<std::vector<const Patch*>, 3> patches;
    std::size_t visited{}, sources{};
};
/// @brief Updates only view-local LOD history. Returned pointers borrow the immutable field.
Visible select(const Field& field, View& view);
/// @brief Reference for the shared field vertex shader.
double growthAt(const Root& root, double growth);
/// @brief World wind and contacts, before the species bend limit.
double bendAt(const Root& root, Plane plane, const View& view, double flexibility);
/// @brief Deform one strip row with its fixed radial distance from the root.
Vec2 grassPoint(const Root& root, double row, double growth, double bend);
} // namespace prkos::vegetation
