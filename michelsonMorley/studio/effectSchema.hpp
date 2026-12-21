/// @file
/// @brief Aether's JSON Schema of effects (`prkosEngine/aether/schema/effect.schema.json`), compiled in.
/// @details The schema is the runtime's public description of the effect format: the Advanced inspector
/// takes field types, ranges and enumerations from it, so MichelsonMorley keeps no second table of them.
/// The loader (`prkos::aether::parseEffect`) checks more than the schema can and stays the one validator.
///
/// @code
///   auto schema = nlohmann::json::parse(michelsonMorley::effectSchemaText());
///   const auto& particle = schema["$defs"]["particle"]["properties"];
/// @endcode
#pragma once
#include <string_view>

namespace michelsonMorley {
/// @return The schema's text, as the build read it.
std::string_view effectSchemaText();
} // namespace michelsonMorley
