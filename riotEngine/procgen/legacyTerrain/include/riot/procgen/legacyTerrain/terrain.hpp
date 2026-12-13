#pragma once
/// @file
/// @brief Metric, grounded land inspection grammar, independent of display and collision engines.
#include "riot/geometry/shapes.hpp"
#include <filesystem>
#include <map>
#include <memory>

namespace riot::legacyTerrain {
class RockBake;
/// Explicit ground is surveyed land. Auto infers an elevated line where it overlaps a lower route.
enum class Role { Auto, Ground, Elevated };
/// Geometric settings of the same stratified cross-section grammar.
enum class Style { Compact, NaturalBridges, Branched, Cavernous, Mixed };
/// Controlled geological study. Baseline keeps the N7A geometry and remains the API default.
enum class Variation {
    Baseline,
    DoubleDepth,
    Deep,
    Adaptive,
    Refined,
    OpenBeds,
    WindCut,
    RockNetwork,
    WindCarved
};
/// @return English study label suitable for diagnostics and capture captions.
std::string_view name(Variation variation);
/// @return English presentation name with stable ordering compatible with the inspection controls.
std::string_view name(Style style);
/// @brief Open authored walking line in metres, +Y down. Original order belongs to the designer.
struct Route {
    organic::Id id;
    Role role{};
    std::vector<WorldPoint> points;
};
/// @brief Declarative input. Only the route segments can supply neutral walk collision.
struct Document {
    std::vector<Route> routes;
    std::vector<organic::Reservation> reservations;
    /// @brief Read version 1 metric inspection JSON, preserving route IDs and authored order.
    static Document load(const std::filesystem::path& file);
};
/// Front rock, visible inner wall, through opening, and generated supporting rock respectively.
/// Through and Recess describe visual cross sections. Neither authorizes a playable passage.
enum class Layer { Rock, Recess, Through, Support };
/// @brief Convex metric strip, in perimeter order. A collapsed end represents a triangle.
struct Strip {
    WorldPoint a, b, c, d;
    Layer layer;
    bool operator==(const Strip&) const = default;
};
/// Orthographic depth treatments. The same cached metric envelope supports every setting.
enum class Depth { None, Minimal, Moderate, Adaptive };
/// @brief Decorative cross section at one authored horizontal station. Distances are metres, +Y down.
struct SurfaceDepth {
    WorldPoint contact;
    double rearM{}, frontM{}; ///< Available thickness behind and in front of the contact, already clipped.
    double soilCover{1.};     ///< Local sediment retention from zero (bare) to one, independent of contact.
    bool operator==(const SurfaceDepth&) const = default;
};
/// @brief Scale the enclosed metric depth without crossing a protected boundary.
inline double depthScale(Depth treatment) {
    return treatment == Depth::None       ? 0.
           : treatment == Depth::Minimal  ? .23
           : treatment == Depth::Moderate ? .61
                                          : 1.;
}
/// @brief Apply a visual preset to a copy of one station. Contact remains in world metres.
inline SurfaceDepth treatedDepth(SurfaceDepth station, Depth treatment) {
    const double scale = depthScale(treatment);
    station.rearM *= scale;
    station.frontM *= scale;
    return station;
}
/// @brief Immutable part of a rock body or supporting column. Sections meet at exact shared stations.
struct Mesh {
    std::vector<Strip> strips;
    organic::Bounds bounds{};
    std::vector<SurfaceDepth> surface{}; ///< Visual stations only; bounds include their rear extent.
    bool windCarved{}; ///< Select the erosion-relative paint coordinates for this immutable mesh.
    /// Depth in metres from bounds.top to the highest underlying receiver in this owner's X interval.
    /// Painted contour chips fade out above this level. Zero protects the entire face.
    double contourFloorM{};
    std::shared_ptr<const RockBake>
        field{}; ///< Owner-local plate geometry and baked material maps. Walking bands have no recipe.
};
/// @brief A verified geological connection. A junction foot lies inside the receiver's support mesh.
struct Bearing {
    organic::Id receiver, root;
    WorldPoint crown, foot;
    bool junction{};
    bool operator==(const Bearing&) const = default;
};
/// @brief Proof of grounding. A root names itself, an elevated route names its direct bearing
/// and ultimate land owner. Unresolved routes have a reason and no generated mass.
struct Decision {
    organic::Id parent, root;
    WorldPoint crown{}, foot{};
    std::string reason;
    std::vector<Bearing> bearings{}; ///< Actual adaptive contacts; each lists its own ultimate root.
};
/// @brief Neutral collision description. Consecutive positions are the exact authored segments.
/// A provisional route remains inspectable when its support is unresolved.
struct NeutralSurface {
    std::vector<WorldPoint> vertices;
    bool grounded;
};
/// @brief Exclusive CPU milliseconds and cache traffic per update, independent of camera and GPU.
struct Metrics {
    double validationMs{}, planningMs{}, supportMs{}, constructionMs{}, meshMs{}, junctionMs{}, depthMs{};
    double erosionMs{}; ///< Exclusive time intersecting bounded wind cuts with permitted rock envelopes.
    size_t built{}, reused{}, supportBuilt{}, supportReused{}, bearingPlansReused{};
};
namespace geology {
/// @brief Exact dependencies of a geological cross section. Extents and sampled profiles use metres, Y down.
struct SectionInput {
    std::vector<WorldPoint> profile;
    std::vector<organic::Bounds> spaces;
    std::vector<organic::Ring> lowerProfiles;
    double left, right, start, end, crownX;
    bool elevated;
    Style style;
    std::uint32_t seed;
    Variation variation = Variation::Baseline;
    std::vector<organic::Ring> overhead{}; ///< Nearby profiles that can constrain decorative rear relief.
    /// Metric crown stations of a long two-bearing shelf. Both determine its inner arch.
    std::optional<std::pair<double, double>> arch{};
    bool operator==(const SectionInput&) const = default;
};
/// @brief Contact footprints and shape of an already seated buttress, in metres.
struct ColumnInput {
    WorldPoint crown, foot;
    double radius, footRadius, lean;
    bool fork;
    organic::Ring upper, lower; ///< Local receiving slopes for the curved crown and root contact rows.
    bool adaptive{};            ///< Broader taper and asymmetric curved trunk in the adaptive study.
    bool refined{}, junction{}; ///< Refine the swept trunk and inset its terminal contact at a shared joint.
    Variation study = Variation::Baseline; ///< Selects the eroded stem profile between resolved contacts.
    bool operator==(const ColumnInput&) const = default;
};
/// @brief Tessellate a bounded metric rock section after planning. Adds construction and mesh timings.
Mesh buildSection(const SectionInput& section, Metrics& stats);
/// @brief Mesh a validated buttress between two receiving slopes, without deciding whether either bears load.
Mesh buildButtress(const ColumnInput& input);
} // namespace geology
namespace detail {
struct BearingContext;
}
/// @brief Reusable deterministic land geometry. Mutable on one owning thread.
/// @details Each body section retains only its local profile halo, extent, constraints and seed.
/// Support dependencies follow actual receiving routes. The output owns all geometry.
/// Failed input validation leaves previous results accessible.
class Land {
public:
    /// Owner ID and fixed metric section number. Support meshes have a separate owner-indexed table.
    using Key = std::pair<organic::Id, std::int64_t>;
    /// @brief Validate input, resolve roots and publish changed metric geometry.
    /// @param document Borrowed for this call only. Duplicate IDs or invalid metric data throw.
    /// @param style Common grammar settings.
    /// @param seed Unsigned deterministic world seed.
    /// @param variation Controlled trial; existing callers retain the N7A geometry.
    Metrics update(const Document& document, Style style, std::uint32_t seed,
                   Variation variation = Variation::Baseline);
    /// @brief Replace one authored height in metres without visiting unrelated horizontal components.
    /// @details X extents stay fixed. The active study bounds the set of possible receivers.
    /// Profile topology, reservations and world settings use update(). Invalid edits preserve the world.
    /// @param owner Exact authored identity.
    /// @param vertex Zero-based index in original authored order.
    /// @param heightM New world Y, positive down.
    /// @return Timings and rebuilt or reused members of the affected component only.
    Metrics editHeight(const organic::Id& owner, size_t vertex, double heightM);
    /// @return Current metric body sections in deterministic order. Borrow until next update.
    const auto& sections() const {
        return bodies;
    }
    /// @return Actual generated elevated supports keyed by the supported authored line.
    const auto& supports() const {
        return columns;
    }
    /// @return Additional independent bearings of adaptive shelves, keyed by owner and local ordinal.
    const auto& branches() const {
        return secondary;
    }
    /// @return Neutral route geometry in original vertex order. No decorative strip contributes collision.
    const auto& collision() const {
        return walking;
    }
    /// @return Connectivity and unresolved reasons including authored routes without rock.
    const auto& decisions() const {
        return evidence;
    }

private:
    std::map<Key, std::shared_ptr<const Mesh>> bodies;
    std::map<Key, geology::SectionInput> signatures;
    std::map<organic::Id, std::shared_ptr<const Mesh>> columns;
    std::map<organic::Id, geology::ColumnInput> columnInputs;
    std::map<Key, std::shared_ptr<const Mesh>> secondary;
    std::map<Key, geology::ColumnInput> secondaryInputs;
    // Own one bounded planning snapshot per accepted elevated owner. Shared snapshots allow
    // local edits to stage inputs without copying their profile samples.
    std::map<organic::Id, std::shared_ptr<const detail::BearingContext>> bearingContexts;
    std::map<organic::Id, Decision> evidence;
    std::map<organic::Id, NeutralSurface> walking;
    struct Component {
        std::vector<organic::Id> owners;
        std::vector<organic::Reservation> reservations;
    };
    std::map<organic::Id, std::shared_ptr<const Component>> components;
    std::map<organic::Id, Role> roles;
    Style currentStyle{};
    Variation currentVariation{};
    std::uint32_t currentSeed{};
};
} // namespace riot::legacyTerrain
