/// @file
/// @brief Reusable dependency tracking for independently generated organic assemblies.
#pragma once
#include "riot/levelDocument.hpp"

namespace riot {
/// @brief Exclusive monotonic measurements in milliseconds for the latest successful update.
struct UpdateStats {
    size_t generated{}, reused{};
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
        std::shared_ptr<const organic::Structure> world;
    };
    /// @brief Derive connected components and regenerate exactly those with changed dependencies.
    /// @param document Valid metric v3 authored data, borrowed for this call.
    /// @return Counts and exclusive timings. A failed update leaves the previous cache intact.
    UpdateStats update(const LevelDocument& document);
    /// @return Borrowed active assemblies keyed by a stable member ID.
    const auto& assemblies() const {
        return entries;
    }

private:
    std::map<organic::Id, Assembly> entries;
};
} // namespace riot
