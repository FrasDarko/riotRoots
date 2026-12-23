/// @file
/// @brief Versioned local edits embedded in vegetationV1. No generated mask or mesh is saved.
/// @code auto beds = grassBeds(record.at("patches")); @endcode
#pragma once
#include "prkos/core/grassEdits.hpp"
#include <nlohmann/json.hpp>
namespace prkos {
void validateGrass(const std::vector<grass::Bed>& beds);
std::vector<grass::Bed> grassBeds(const nlohmann::json& items);
nlohmann::json grassJson(const std::vector<grass::Bed>& beds);
} // namespace prkos
