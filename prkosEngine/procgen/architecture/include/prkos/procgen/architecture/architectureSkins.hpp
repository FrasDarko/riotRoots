#pragma once
/// @file
/// @brief Authored architectural appearance, independent of structural and gameplay dependencies.
#include "prkos/procgen/architecture/architecture.hpp"

namespace prkos {
/// @brief Stored assignment scopes, from the broadest default to a single physical or optical piece.
enum class SkinScope { Document, Building, Room, Element };
/// @brief Sparse skin names on stable owners. An absent assignment inherits its parent's setting.
struct ArchitectureSkins {
    std::string document;
    using Overrides = std::map<organic::Id, std::string>;
    Overrides buildings, rooms, elements;
    /// @brief Assign a name, or clear this one override with an empty name.
    void assign(SkinScope scope, const organic::Id& owner, const std::string& name);
    /// @return A borrowed explicit assignment, or an empty string when inherited.
    std::string_view local(SkinScope scope, const organic::Id& owner) const;
    /// @return Effective name. Unassigned documents use the registered Foundry steel finish.
    std::string resolve(const organic::Id& building, const organic::Id& room,
                        const organic::Id& element) const;
    bool operator==(const ArchitectureSkins&) const = default;
};
/// @brief Group rooms with recorded shared pieces, passages, shafts or containment using stable IDs.
/// @details The earliest authored member represents each connected building, regardless of solver order.
/// A generated room joined to no authored one (a passage dug through rock) represents itself.
std::map<organic::Id, organic::Id> buildingOwners(const architecture::Plan& site,
                                                  std::span<const architecture::Region> authored);
} // namespace prkos
