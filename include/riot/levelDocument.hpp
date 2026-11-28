/// @file
/// @brief Authored Foundry v3 data, independent of editor history and generated structures.
#pragma once

#include "riot/architecture.hpp"
#include <filesystem>
#include <map>
#include <memory>
#include <set>

namespace riot {
/// @brief Confirmed horizontal bearing surface. All dimensions are meters, positive Y down.
struct FoundationBed {
    organic::Id id;
    double left, right, top, depth;
};
/// @brief Per-surface settings that influence the structural adapter before generation.
struct SurfaceSettings {
    bool rear{}; ///< Rear structural plane is grouped independently of the front plane.
    double roundingM{};
    std::optional<std::uint32_t> seed;
    std::optional<std::uint32_t> variant; ///< Explicit local reroll takes precedence over a path seed.
    organic::Id requiredAnchor;           ///< Nonempty pins the path to a particular bearing owner.
};
/// @brief Version tags for the supported metric document and its independently versioned assets.
struct GeneratorVersions {
    static constexpr int document = 3;
    static constexpr std::string_view structure = "4.2";
    std::string space = "3.2", assets = "slikarski-c-1", architecture = "industrija-1.3";
};
/// @brief A v3 metric document using structure 4.2. Authored inputs are value-owned.
/// @details Original JSON is retained immutably to round-trip extension fields and local edits.
/// No selection, camera, derived contours or command history are needed to reconstruct a level.
struct LevelDocument {
    GeneratorVersions versions;
    organic::Input authored{37, {}, {}, {}};
    std::vector<FoundationBed> beds;
    std::vector<architecture::Region> regions; ///< Authored intent. Architectural output is always derived.
    std::map<organic::Id, std::string>
        fieldCorrections; ///< Stable field keys, including unresolved overrides.
    /// @return Whether this document explicitly selects the supported spatial and architectural generators.
    bool hasArchitecture() const {
        return versions.space == "3.2" && versions.architecture == "industrija-1.3";
    }
    std::map<organic::Id, SurfaceSettings> settings; ///< Missing entries use front-plane defaults.
    std::map<organic::Id, std::string>
        reservationLayers; ///< An absent layer reserves gameplay space on both planes.
    /// @return Read-only metric mounts derived from preserved external module placements.
    const std::vector<Mount>& moduleMounts() const {
        return placedMounts;
    }
    /// @return Names of preserved fields or features that the current structural view does not interpret
    /// fully.
    const std::vector<std::string>& retainedFields() const {
        return preservedFields;
    }

    /// @brief Allocate a stable ID unique across the authored groups and preserved source owners.
    organic::Id allocateId(std::string_view prefix);
    /// @brief Validate metric inputs and identity before publication. Throws on invalid data.
    void validate() const;
    /// @brief Parse v3 JSON. Unsupported document or structure versions raise an explicit diagnostic.
    static LevelDocument parse(std::string_view json);
    /// @brief Serialize authored geometry while retaining unimplemented fields on their original owners.
    std::string serialize() const;
    /// @brief Read a UTF-8 JSON file and return an independently owned, validated document.
    static LevelDocument load(const std::filesystem::path& path);
    /// @brief Write and close a temporary sibling file, then atomically replace the destination.
    void save(const std::filesystem::path& path) const;

private:
    std::vector<Mount> placedMounts;
    std::set<organic::Id> retainedIds; ///< Includes owners currently outside native editing coverage.
    std::vector<std::string> preservedFields;
    std::uint64_t nextId{1}; ///< Persisted allocation cursor. Never derive identity from array position.
    std::shared_ptr<const std::string> source; ///< Immutable source shared across authored history snapshots.
};
/// @brief Convert a stable UTF-16 ID to UTF-8 for serialization or inspection.
std::string idText(const organic::Id& id);
} // namespace riot
