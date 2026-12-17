/// @file
/// @brief Stable object identity shared by every engine layer.
/// @details An Id is an exact UTF-16 string. Its code units are never normalized, because spelling and
/// code-unit order feed deterministic seeds (see localSeed.hpp) and ordered containers. Level files
/// store identifiers as UTF-8; convert at the file boundary with idFromText() and idText().
///
/// @code
///   prkos::Id deck = prkos::idFromText("upper-deck");   // decode once when reading a file
///   std::string label = prkos::idText(deck);            // encode for JSON, logs or UI
///   std::map<prkos::Id, int> owners{{deck, 1}};         // ordered by UTF-16 code unit
/// @endcode
#pragma once
#include <string>

namespace prkos {
/// Exact UTF-16 identifier. Code-unit order and spelling participate in seeds and graph keys.
using Id = std::u16string;

/// @brief Decode a UTF-8 authored owner name without normalization.
/// @throws std::range_error on an invalid UTF-8 sequence.
Id idFromText(const std::string& text);

/// @brief Convert a stable UTF-16 Id to UTF-8 for serialization or inspection.
/// @throws std::range_error on an unpaired surrogate.
std::string idText(const Id& id);
} // namespace prkos
