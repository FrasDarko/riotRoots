#pragma once
/// @file
/// @brief Reference-driven geological studies. All geometry is visual and uses metres, +Y down.
#include "riot/procgen/legacyTerrain/rockStem.hpp"
#include "riot/procgen/legacyTerrain/terrainMorphology.hpp"

namespace riot::legacyTerrain {
/// @brief An open underside between two receiver stations. Bias shifts the highest point horizontally.
struct ArchMouth {
    double leftX{}, rightX{}, crownY{}; ///< Spring X coordinates and roof elevation in metres.
    double bias{};                      ///< Signed lateral bias in [-0.65, 0.65].
    double spurDepth{}; ///< Surviving spur depth / arch rise in [0, 0.85). Zero gives one roof.
    bool operator==(const ArchMouth&) const = default;
};
/// @brief An enclosed erosion cell in its local bedding frame. Positive angle rotates clockwise.
struct ErosionCell {
    WorldPoint center{};
    double widthM{}, heightM{}, angleRad{}; ///< Nominal cell axes in metres and their rotation in radians.
    double skew{}; ///< Horizontal shear per unit normalized height, within [-0.65, 0.65].
    bool operator==(const ErosionCell&) const = default;
};
/// @brief One connected visual mass and the authored walks it carries, ordered left to right.
struct RockPart {
    organic::Id id, receiver; ///< Stable mass ID and the supporting route or bedrock ID.
    std::vector<organic::Id> walks;
    std::vector<double> saddleDepthsM; ///< Depth below each gap's lower lip. Zero joins two coincident ends.
    bool bank{}; ///< A laterally extending geological bed. Other parts use the independent G2 contour.
    double leftRootX{}, rightRootX{}; ///< Required contact interval on the named receiver, in metres.
    double neckRatio{},
        waistDepth{};              ///< G2 width and depth fractions for stems. Zero derives from the input.
    std::vector<ArchMouth> mouths; ///< Ordered openings cut upward from the seat, leaving load-bearing webs.
    std::vector<ErosionCell> cells;
    std::optional<std::uint32_t> seed; ///< Explicit local variant, otherwise inherit the world seed.
    bool onWorldBedrock{}; ///< Automatic plan evidence, distinguishes the world stratum from a named walk.
    bool weathered{};      ///< Apply centimetre-scale relief only to exposed spline flanks and arch roofs.
    TerrainMorphology morphology{}; ///< Effective construction preferences of this connected mass.
    bool spatialVariation{}; ///< The contour seed is spatially anchored and independent of editor-assigned
                             ///< IDs.
    bool operator==(const RockPart&) const = default;
};
/// @brief Declarative study. Bedrock is a support datum independent of gameplay routes and the visible frame.
struct CompositionInput {
    organic::Path bedrock;
    std::vector<organic::Path> walks;
    std::vector<organic::Reservation> reservations;
    std::vector<RockPart> parts;
    std::vector<organic::Path> unresolvedWalks; ///< Uncarried gameplay lines must also stay clear of rock.
    std::uint32_t seed{};
    /// @brief Read a composition v1 extension of terrain v1 JSON from one snapshot.
    /// @param path Input study. The caller owns the returned data.
    /// @param reviewView Optional independent presentation output (centre X/Y and width in metres).
    static CompositionInput load(const std::filesystem::path& path,
                                 std::array<double, 3>* reviewView = nullptr);
    bool operator==(const CompositionInput&) const = default;
};
/// @brief Owned simple outer ring, strictly interior disjoint erosion cells and positive-area metric mesh.
struct RockSurface {
    organic::Ring exterior;
    std::vector<organic::Ring> holes;
    std::vector<std::array<WorldPoint, 3>> triangles;
    organic::Bounds bounds{};
};
/// @brief Owner-thread local mesh cache. All receiver chains must end at the study's bedrock.
/// @details A failed edit throws and preserves the prior published study. Unrelated owners retain mesh
/// identity.
class RockComposition {
public:
    using Surfaces = std::map<organic::Id, std::shared_ptr<const RockSurface>>;
    /// @brief Resolve support, generate changed owners and validate contacts before publication.
    /// @param input Complete snapshot in world metres. Parts can occur in any order.
    /// @throws std::invalid_argument on an invalid boundary, obstruction or support chain.
    /// @return Number of regenerated owners. Editing protected space alone rechecks the existing surfaces.
    size_t update(const CompositionInput& input);
    /// @return Current stable owner map. Copy a shared pointer to retain a mesh across subsequent edits.
    const Surfaces& surfaces() const {
        return published;
    }

private:
    std::optional<CompositionInput> previous;
    Surfaces published;
};
} // namespace riot::legacyTerrain
