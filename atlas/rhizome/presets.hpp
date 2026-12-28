/// @file
/// @brief The kinds of growth ATLAS offers, from assets/rhizome/presets.json: numbers for one and the same
/// Growth, never code of their own.
/// @code
///   const auto kinds = atlas::rhizome::loadPresets(assets / "rhizome" / "presets.json");
///   growth.setRules(kinds.find("P03")->rules);
/// @endcode
#pragma once
#include "prkos/rhizome/growth.hpp"
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace atlas::rhizome {
struct Preset {
    std::string id, name;
    int version = 1;
    prkos::rhizome::GrowthRules rules; ///< Weights from 0 to 1.
};
struct Presets {
    std::vector<Preset> all;
    const Preset* find(std::string_view id) const;
};
/// @throws std::runtime_error naming the file and the field that is missing or out of its range.
Presets loadPresets(const std::filesystem::path& file);
} // namespace atlas::rhizome
