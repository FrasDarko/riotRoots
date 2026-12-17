#pragma once
/// @file
/// @brief Survey of independently grounded wall and solid-ground cross-sections in world metres.
#include "prkos/level/constructionIslands.hpp"

namespace prkos::architecture {
/// @brief Measure solid intervals near both endpoints. Holes and physical cuts interrupt a socket.
/// @details Results are ordered by proximity and stable owner. Rear layers never carry front decks.
void surveyFaces(ConstructionIslands::Assembly& entry, const std::map<organic::Id, Assembly>& rooms,
                 const GroundSurvey& ground);
/// @brief Verify a committed wall socket against the final, passage-cut room envelope.
bool containsSocket(const organic::FaceSocket& socket, const std::map<organic::Id, Assembly>& rooms);
} // namespace prkos::architecture
