/// @file
/// @brief Stable UTF-16 identity and deterministic local variation compatible with Foundry.
#pragma once
#include <cstdint>
#include <initializer_list>
#include <span>
#include <string>
#include <string_view>
#include <variant>
namespace prkos {
/// @brief A borrowed UTF-16 key or a signed integer exactly representable in JavaScript.
/// @note Unpaired UTF-16 surrogates are valid historic keys. Strings are never normalized.
using SeedKey = std::variant<std::u16string_view, std::int64_t>;
/// @brief Hash the ordered JSON array of keys with the reference's wrapping uint32 recurrence.
/// @param seed Starting 32-bit state.
/// @param keys Strings must be live during the call. Integers outside ±(2^53−1) throw std::invalid_argument.
/// @return Repeatable local state independent of process locale, camera, time and other calls.
std::uint32_t localSeed(std::uint32_t seed, std::span<const SeedKey> keys);
/// @overload
std::uint32_t localSeed(std::uint32_t seed, std::initializer_list<SeedKey> keys);
/// @brief Return an owned JS-compatible JSON array string in the original key order.
/// @see SeedKey
std::u16string compositeId(std::initializer_list<SeedKey> keys);
/// @brief Construct a stable socket identity from two borrowed component identifiers.
/// @see compositeId
std::u16string mountId(std::u16string_view module, std::u16string_view socket);
} // namespace prkos
