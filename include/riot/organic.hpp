/// @file
/// @brief Authoritative metric input, evidence and output of the protected 4.2 structural generator.
/// @details Coordinates are binary64 meters with +X right and +Y down. Results own their data.
/// Calls may run concurrently with immutable inputs and separate output/timing objects.
#pragma once
#include "riot/worldScale.hpp"
#include <cstdint>
namespace riot::organic {
/// Exact UTF-16 identifier. Code-unit order and spelling participate in seeds and graph keys.
using Id = std::u16string;
/// Ordered metric vertices. Contour and aperture rings close implicitly from last to first.
/// The same storage holds open polylines where specified.
using Ring = std::vector<WorldPoint>;
/// @brief An authored, open gameplay surface with strictly increasing X coordinates.
struct Path {
    Id id;
    Ring points;
    bool operator==(const Path&) const = default;
};
/// @brief Axis-aligned metric bounds. Left precedes right and top precedes bottom.
struct Bounds {
    double left, right, top, bottom;
    bool operator==(const Bounds&) const = default;
};
/// @brief Authored space that both the casting and its blend clearance must leave open.
struct Reservation {
    Id id;
    Bounds bounds;
    bool operator==(const Reservation&) const = default;
};
/// @brief Verified lateral bearing inside a grounded solid, in metres (+Y down).
/// The inward direction points from the socket towards the supported deck.
/// The root position is the exact graph contact. Depth selects a direct seat or a cast shoulder.
struct FaceSocket {
    Id path, owner;
    Mount root;
    int inward{};
    double dropM{};
    bool operator==(const FaceSocket&) const = default;
};
/// @brief Version 4.2 generation request. All three item groups share a unique, nonempty ID namespace.
struct Input {
    std::uint32_t seed{};
    std::vector<Path> paths;
    std::vector<Mount> anchors; ///< Explicit world mounts with the serialized kind "mount".
    std::vector<Reservation> reservations;
    std::vector<FaceSocket> sockets{}; ///< Optional independently rooted side faces for these paths.
    bool operator==(const Input&) const = default;
};
/// @brief A world point on the longitudinal guide of a casting.
struct GuidePoint : WorldPoint {
    double s; ///< Cumulative arc length in meters from the first guide point.
    bool operator==(const GuidePoint&) const = default;
};
/// @brief Geometry of one casting before the final material union.
struct Part {
    Id id;
    std::string kind; ///< Stable 4.2 role (girder, trunk, branch or arch).
    Ring outline;
    std::vector<Ring> holes; ///< Openings subtract from this casting before it joins its neighbors.
    std::vector<GuidePoint> guide;
    std::optional<double> neckY;             ///< World-space shoulder/column joint height, when applicable.
    static constexpr bool collision = false; ///< Gameplay uses the authored surfaces.
    bool operator==(const Part&) const = default;
};
/// @brief Root, junction, seat or supported platform in the directed load graph.
struct Node {
    Id id;
    std::string kind;
    WorldPoint position;
    int required{}; ///< Number of necessary incoming supports.
    Id anchorId;    ///< Authored physical mount for a root node.
    bool operator==(const Node&) const = default;
};
/// @brief A directed support relation. Its open polyline starts at from and ends at to.
struct Edge {
    Id id;
    std::string kind;
    Id from, to;
    Ring points;
    bool operator==(const Edge&) const = default;
};
/// @brief Owned nodes and edges in deterministic construction order.
struct Graph {
    std::vector<Node> nodes;
    std::vector<Edge> edges;
    bool operator==(const Graph&) const = default;
};
/// @brief Outcome for an authored path, including the evidence used by the lab.
struct Decision {
    Id pathId;
    std::string rejection;   ///< Empty on success. A draft retains the original rejection code.
    std::vector<Id> anchors; ///< Ordered physical bearings committed for this path.
    int arches{};            ///< Number of paired arches in the accepted plan.
    int branches{};          ///< Number of committed arms, including each leg of a paired arch.
    int contacts{};          ///< Number of deck bearings. Both legs at a shared crown count as one bearing.
    bool operator==(const Decision&) const = default;
};
/// @brief Complete derivation in reference traversal order, including unresolved authored intentions.
struct Structure {
    std::uint32_t seed{};
    Graph graph;
    std::vector<Part> parts;
    std::vector<Ring> contours;      ///< Final material boundary including holes. Fill using even-odd parity.
    std::vector<Id> built;           ///< IDs of paths with validated support chains.
    std::vector<Decision> decisions; ///< One decision per entry in gameplay, in matching order.
    std::vector<Path> gameplay;      ///< Original point coordinates, including those of unsupported paths.
    bool operator==(const Structure&) const = default;
};
/// @brief Optional monotonic elapsed milliseconds. Planning excludes measured section and graph work.
struct Timings {
    double planningMs{}; ///< Validation, candidate selection and clearance checks outside timed stages.
    double sectionsMs{}; ///< Section construction, including speculative castings discarded by the planner.
    double graphMs{};    ///< Publishing accepted supports, connecting joints and validating root chains.
    double unionMs{};    ///< Rasterizing castings and stitching their final boundary rings.
    double totalMs{};    ///< Elapsed time from generator entry through the completed contour union.
};
/// @brief Validate metric geometry and shared identities. Document adapters enforce the budget per island.
void validateGeometry(const Input& input, bool enforceGroupBudget = true);
/// @brief Generate the approved castings, support graph and final union from authored metric input.
/// @param input Up to 80 items per group. Treads have 2–256 points, ≥0.025 m X spacing and ≤100 m
/// horizontal and vertical spans. Each coordinate must be finite with magnitude below 1,000,000 m.
/// @param timings Optional exclusively borrowed destination, reset for each generation.
/// @return Owned, reproducible structure. An unsupported tread remains in gameplay with a draft reason.
/// @throws std::invalid_argument if the metric data, IDs or confirmed mounts violate the input contract.
Structure generate(const Input& input, Timings* timings = nullptr);
/// @brief Verify all required incoming limbs terminate at the named joints and reach an authored mount.
/// @return IDs of invalid edges and nodes. Endpoint distance must be strictly below 1e-6 m.
std::vector<Id> invalidSupports(const Graph& graph, std::span<const Mount> anchors);
/// @brief Fuse approved casting outlines and their own holes on the 0.065 m sparse grid.
/// @pre Parts use finite geometry within the 4.2 generation bounds and ordered rings of valid vertices.
/// @return Owned closed boundary rings in tile insertion and lattice traversal order.
/// @warning Reordering parts or changing Float32 storage boundaries can change the protected fingerprint.
std::vector<Ring> unite(std::span<const Part> parts);
} // namespace riot::organic
