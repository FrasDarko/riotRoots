/// @file
/// @brief Disposable metric draw data for the registered C material set. No SDL or editor dependency.
#pragma once
#include "prkos/geometry/perspective.hpp"
#include "prkos/procgen/architecture/architecture.hpp"
#include <array>
#include <filesystem>
#include <map>

namespace prkos::paint {
/// @brief Registered casting and architectural material slots shared by CPU preparation and GPU shading.
enum class Material {
    Steel,
    Brass,
    Deck,
    Band,
    Foot,
    Saddle,
    Rivet,
    Spring,
    Glass,
    Wall,
    Reveal,
    Plinth,
    Splice,     ///< A bolted plate over a structural joint.
    Cap,        ///< A shoe or cap closing the end of a member.
    SpliceLong, ///< A long plate across a wide member.
    SpliceTall, ///< A tall plate along a slender upright member.
    Count
};
/// @brief Both/Along tile the source in metres. EndsFixed preserves caps and repeats the centre; None clamps.
enum class Repeat { Both, Along, EndsFixed, None };
/// @brief Pivot and bolt coordinates are fractions of the original image, with positive V down.
struct Registration {
    std::string id;
    WorldPoint sizeM{}, pivot{}; ///< Physical image extent in metres and normalized mounting pivot.
    std::array<int, 2> pixels{};
    double capM{}, reliefM{}; ///< Fixed end length and height-map amplitude in metres.
    Repeat repeat{};
    organic::Ring bolts; ///< Registered rivet sockets in normalized top-left image coordinates.
    std::map<std::string, std::string> maps;
};
/// @brief Registered C tables indexed by Material.
using Catalog = std::array<Registration, static_cast<size_t>(Material::Count)>;
/// @brief Read the staged UTF-8 JSON and check its version, slot identities and dimensions.
/// @throws std::exception on missing or malformed registration data.
Catalog loadCatalog(const std::filesystem::path& file);
/// @brief Graphics diagnostics. The first mode is the normal editor material pass.
enum class View {
    Lit,
    Silhouette,
    Coverage,
    Albedo,
    MetricUv,
    Normal,
    Height,
    Roughness,
    BrassMask,
    Grayscale,
    Count
};
/// @return English inspection label suitable for an editor or a capture caption.
const char* viewName(View view);
/// @brief One GPU vertex. Position is relative to the island origin in meters. U/V are source meters.
struct Vertex {
    float x, y, u, v;             ///< Island-relative position and material coordinates, both in metres.
    float tx, ty;                 ///< World unit tangent for increasing longitudinal U, with +Y down.
    float slope, weight;          ///< Surface slope and opacity.
    float capShift{}, capBlend{}; ///< Fixed end-cap offset and blend.
    /// How far behind the room's front it lies, metres: a face running back from an upper edge goes from
    /// zero to the room's depth, the rear wall stands at it. It casts and receives the sun's shadows there.
    float depth{};
};
/// @brief Independent visual responsibilities. Each draw uses one role and one registered map set.
enum class SkinRole {
    Structural,
    Wall,
    Rear,
    Floor,
    Ceiling,
    Edge,
    Trim,
    Frame,
    Glass,
    Seam,
    Detail,
    Deck,       ///< Upper face of a floor, landing or ramp, running back from the walking line.
    Roof,       ///< Upper face of a roof or a wall's cap, open to the sky.
    Recess,     ///< Shaded wall behind an open doorway, where the wall goes on past the doorway's width.
    Wainscot,   ///< Lower band of a rear wall, below its sill.
    Splice,     ///< Plates bolted over the joints of the structure.
    Cap,        ///< Shoes and caps at the ends of members.
    SpliceLong, ///< Long plates across wide walls.
    SpliceTall, ///< Tall plates along slender ribs.
    Count
};
/// @brief Contiguous triangle list using one registered surface.
struct Batch {
    Material material;
    std::uint32_t first, count;
    std::uint32_t element{}; ///< One-based room shell index; zero identifies the complete instance.
    SkinRole role = SkinRole::Structural;
    /// @return Whether ranges can share source material and an independently editable finish.
    bool sameFinish(const Batch& other) const {
        return material == other.material && element == other.element && role == other.role;
    }
};
/// @brief Source geometry and mask are immutable. The first maskCount vertices invert stencil parity.
/// @details Remaining triangles are clipped to this stencil, including all fixtures and rim lands.
struct Mesh {
    WorldPoint origin{};
    organic::Bounds bounds{};
    std::vector<Vertex> vertices;
    std::vector<Batch> batches;
    std::uint32_t maskCount{};
    double maskMs{}, uvMs{};
};
/// @brief Measure exact world bounds once for an immutable set of nonempty generated rings.
organic::Bounds contourBounds(std::span<const organic::Ring> contours);
/// @brief Prepare disposable metric triangles without changing the world, its graph or gameplay.
/// @pre The input is validated generator output with implicitly closed contour rings and finite guides.
/// @param world Borrowed approved structural output in metres, +Y down.
/// @param catalog Registered material dimensions and sockets.
/// @param measured Optional previously measured contour bounds for this exact world.
/// @param landings Measured overlaps owned by this casting, painted inside its existing stencil.
/// @return An owned, camera-independent mesh. An unbuilt structure returns an empty mesh.
Mesh prepareMesh(const organic::Structure& world, const Catalog& catalog,
                 std::optional<organic::Bounds> measured = std::nullopt,
                 std::span<const architecture::Entrance> landings = {});
/// @brief Prepare a supported secondary envelope in projected world metres, including true through openings.
/// @param building Immutable functional assembly. Its geometry, attachment evidence and IDs remain owned by
/// the caller.
/// @param rearEnvelope Emit the nonphysical rear plane of a space-first room. Historical envelopes use one
/// mesh.
/// @param view The level's perspective: how high the faces running back from the pieces rise. A room
/// is drawn walkFrontM lower than its gameplay outline, as the rock's walkable plates are.
/// @return Disposable, camera-independent triangles and registered material ranges.
Mesh prepareFacade(const architecture::Building& building, const Catalog& catalog, bool rearEnvelope = false,
                   const Perspective& view = {});
/// @return The building's bounds as drawn: the faces running back from its pieces rise above them.
organic::Bounds facadeBounds(const architecture::Building& building, const Perspective& view = {});
} // namespace prkos::paint
