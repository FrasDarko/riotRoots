#pragma once

#include <cstdint>
#include <initializer_list>
#include <span>
#include <string>
#include <string_view>
#include <variant>

namespace riot {
// Audited callers use strings and safe integer indices. String views are borrowed for one call.
// UTF-16 also represents unpaired surrogate code units allowed in legacy JSON documents.
using SeedKey = std::variant<std::u16string_view, std::int64_t>;
std::uint32_t localSeed(std::uint32_t seed, std::span<const SeedKey> keys);
std::uint32_t localSeed(std::uint32_t seed, std::initializer_list<SeedKey> keys);
std::u16string compositeId(std::initializer_list<SeedKey> keys);
std::u16string mountId(std::u16string_view module, std::u16string_view socket);
} // namespace riot
