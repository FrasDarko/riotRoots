/// @file
/// @brief Reusable dependency tracking for independently generated organic assemblies.
#pragma once
#include "prkos/level/excavation.hpp"
#include "prkos/level/groundSurvey.hpp"
#include "prkos/level/levelDocument.hpp"

namespace prkos {
/// @brief Construct the shared quadratic tread used by the planner and editing preview.
/// @param authored Control vertices in metres, increasing in X, positive Y down.
/// @param radius Horizontal corner trim in metres, from zero to six.
/// @return Owned polyline with at most 8 mm vertical chord error. Collinear spans stay straight.
/// @note Profiles outside the planner budget retain their authored silhouette.
organic::Ring roundedSurface(const organic::Ring& authored, double radius);

/// @brief Resolve explicit foundation beds and physically seated surveyed solids in stable owner order.
/// @return Owned metric faces eligible for both bearing generation and structural diagnostics.
std::vector<FoundationBed> confirmedBeds(const LevelDocument& document);
/// @brief Exclusive monotonic measurements in milliseconds for the latest successful update.
struct UpdateStats {
    size_t generated{}, reused{};
    std::vector<organic::Id> changedStructures, changedSites; ///< Rebuilt or removed component keys.
    architecture::Timings architecture; ///< Separate facade generation and reuse counters.
    double dependencyMs{}, generationMs{}, unionMs{};
};
/// @brief Cache of current 4.2 assembly results. References remain valid until the next update.
/// @details Shared immutable results let an update reuse islands and publish all changes atomically.
/// Exclusive mutation belongs to the caller. Camera and other display state are absent from the input.
class ConstructionIslands {
public:
    /// @brief Immutable result and the exact inputs that justify its reuse at the next edit.
    struct Assembly {
        organic::Input input; ///< Complete geometry dependency signature for this island.
        std::map<organic::Id, organic::Id> required; ///< Explicit per-surface support requirements.
        std::vector<std::shared_ptr<const SolidRegion>>
            nearbyGround; ///< Nearby solid boundaries checked before accepting castings.
        std::vector<std::shared_ptr<const int>> faceOwners{}; ///< Physical wall revisions inside reach.
        std::vector<organic::Bounds> faceClearance{}; ///< Local gameplay-region exclusions for side castings.
        std::set<organic::Id> columnsOnly{};          ///< Per-route local requests to bypass lateral sockets.
        /// Otherwise eligible sockets cut away by the final room plan; only their owners can restore them.
        std::set<organic::Id> withdrawn{};
        /// Negative survey evidence keyed by authored deck, for the inspector only.
        std::map<organic::Id, std::vector<std::string>> faceEvidence{};
        std::shared_ptr<const organic::Structure> world;
        /// Verified overlaps on this island's built routes. Identity changes with the world or its overlap
        /// samples. The renderer uses them for surface fittings inside the original casting stencil.
        std::shared_ptr<const std::vector<architecture::Entrance>> landingFinishes{};
    };
    /// @brief Derive connected components and regenerate exactly those with changed dependencies.
    /// @param document Valid metric v3 authored data, borrowed for this call.
    /// @param ground Solid ground and its walkable tops, borrowed for this call. Rooms drawn into it are
    /// dug in first (prkos/level/excavation.hpp). It takes part in every dependency signature: a changed
    /// solid or walk regenerates the structures and sites it reaches.
    /// @return Counts and exclusive timings. A failed update leaves the previous cache intact.
    UpdateStats update(const LevelDocument& document, const GroundSurvey& ground = {});
    /// @return The ground of the latest successful update with its rooms dug in, in the same snapshot
    /// as the assemblies. Use it for collision.
    const GroundSurvey& ground() const {
        return surveyedGround;
    }
    /// @return Borrowed active assemblies keyed by a stable member ID.
    const auto& assemblies() const {
        return entries;
    }

    /// @return Functional architectural components, independently cached from primary geometry.
    const auto& architectureSites() const {
        return sites;
    }
    /// @return Recorded exposure of supported routes outside all enclosing spaces.
    const auto& openRoutes() const {
        return open;
    }

private:
    Excavator excavator;
    GroundSurvey surveyedGround;
    std::vector<architecture::Decision> open;
    std::map<organic::Id, architecture::Assembly> sites;
    /// Room plans rooted independently of decks. Shared results keep socket surveys local to edits.
    std::map<organic::Id, architecture::Assembly> bearingSites;
    std::map<organic::Id, Assembly> entries;
};
} // namespace prkos
