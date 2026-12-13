/// @file
/// @brief Write JSON text exactly as JavaScript's `JSON.stringify` does.
/// @details The reference implementation fingerprints its output by hashing `JSON.stringify(value)`.
/// To compare a port hash for hash, numbers must be printed in ECMAScript's shortest round-trip
/// form (`100000`, not `1e+05`; `0.1`, not `0.10000000000000001`) and fields in the same order.
///
/// @code
///   using namespace riot::terrain;
///   JsonWriter json;
///   json.beginObject();
///   json.key("z").number(-30);
///   json.key("ring").beginArray();
///   for (double v : ring) json.number(v);
///   json.endArray();
///   json.endObject();
///   std::string hash = fnv1aHex(json.text());     // e.g. "a767189f"
/// @endcode
#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace riot::terrain {
/// @brief Append `value` as ECMAScript `Number::toString` prints it. NaN and infinities become `null`.
void appendJsNumber(std::string& out, double value);
/// @return `value` formatted by appendJsNumber.
std::string jsNumber(double value);
/// @brief 32-bit FNV-1a over the UTF-16 code units of ASCII text, as eight lowercase hex digits.
std::string fnv1aHex(std::string_view text);

/// @brief Minimal streaming writer for compact JSON (no whitespace), matching `JSON.stringify(value)`.
/// @details The caller is responsible for the nesting being balanced. Commas are inserted automatically.
class JsonWriter {
public:
    JsonWriter& beginObject();
    JsonWriter& endObject();
    JsonWriter& beginArray();
    JsonWriter& endArray();
    /// @brief Start a member of the current object. Follow with exactly one value.
    JsonWriter& key(std::string_view name);
    JsonWriter& number(double value);
    JsonWriter& boolean(bool value);
    JsonWriter& string(std::string_view value);
    JsonWriter& null();
    /// @brief A flat array of numbers, e.g. a ring `[x0,y0,x1,y1,...]`.
    JsonWriter& numbers(const std::vector<double>& values);
    /// @brief Insert already serialised JSON as one value.
    JsonWriter& raw(std::string_view json);
    /// @return The text written so far.
    const std::string& text() const {
        return out;
    }

private:
    void separate();
    std::string out;
    std::vector<bool> first; ///< Per open container: no element written yet.
    bool afterKey{};
};
} // namespace riot::terrain
