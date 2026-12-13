#pragma once
/// @file
/// @brief Automatic geological planning on authored gameplay profiles in world metres (+Y down).
#include "riot/level/levelDocument.hpp"
#include "riot/procgen/legacyTerrain/rockComposition.hpp"

namespace riot::legacyTerrain {
/// @brief Owner-thread cache for one loaded geological region, independent of presentation and simulation.
/// @details Supply complete walks and protected spaces in the region's support neighbourhood, including
/// receiving walks across a chunk boundary. A fixed world stratum closes root chains. The returned rock
/// is visual only. Unsupported walks remain authored and expose a reason for the editor.
class GeologicalPlan {
public:
    /// @brief Reconcile local proposals against real contact geometry, then publish the accepted snapshot.
    /// @pre The document is a validated metric v3 snapshot. Empty regions are supported.
    /// @return Number of accepted owners whose mesh was rebuilt. Identical submissions return zero.
    size_t update(const LevelDocument& document);
    /// @return Borrowed effective gameplay line for an authored ID, including its exact rounding.
    /// The pointer is valid until the next update. Missing owners return null.
    const organic::Ring* walkProfile(const organic::Id& id) const;
    /// @return Accepted parts and their metric seats; each carried walk has exactly one such part.
    const auto& parts() const {
        return accepted;
    }
    /// @return Validated mesh ownership. Shared pointers survive later edits or unloading.
    const auto& surfaces() const {
        return excavated.empty() ? geometry.surfaces() : excavated;
    }
    /// @return Local reasons keyed by authored walk ID for every unresolved walk.
    const auto& rejections() const {
        return missing;
    }

    /// @brief Subtract compatible room cavities from grounded local rock. The original walks and masses
    /// remain owned by the base plan. Rejected or removed cuts leave their original source available.
    size_t excavateRooms(const LevelDocument& document);
    /// @return Accepted metric room excavations and unresolved owner IDs from the latest publication.
    const auto& roomCavities() const {
        return cavities;
    }
    /// @return Room IDs whose requested cuts would conflict with the preserved solid or walking geometry.
    const auto& rejectedCavities() const {
        return failedCuts;
    }

private:
    struct Cut {
        std::shared_ptr<const RockSurface> source;
        std::vector<std::pair<organic::Id, organic::Bounds>> orders;
        std::shared_ptr<const RockSurface> result;
        std::set<organic::Id> applied;
    };
    std::map<organic::Id, Cut> cuts;
    RockComposition::Surfaces excavated;
    std::map<organic::Id, organic::Bounds> cavities;
    std::set<organic::Id> failedCuts;
    RockComposition geometry;
    std::optional<CompositionInput> requested;
    std::vector<RockPart> accepted;
    std::map<organic::Id, std::string> missing;
};
} // namespace riot::legacyTerrain
