/// @file
/// @brief Reading the preview's own JSON documents (scenes, quality profiles) field by field, with problems
/// by JSON pointer and unknown fields kept.
/// @details The scene (`previewScene.hpp`) and the quality profile (`qualityProfile.hpp`) are
/// MichelsonMorley's own documents. Reading one never throws for bad content: every field that is missing, of
/// the wrong type or out of range gives a `ReadProblem` at its JSON pointer and the default value takes its
/// place, so the rest of the document still reads. Members a reader does not know are not errors: they are
/// listed (for a read-only display) and handed back as JSON so that writing the document keeps them.
///
/// @code
///   using namespace michelsonMorley;
///   std::vector<ReadProblem> problems;
///   fields::Reader r(json, "", problems);
///   double margin = r.number("marginM", 2, 0, 50);            // problem at "/marginM" when out of range
///   std::string id = r.text("id", "", true);                   // true: required
///   nlohmann::ordered_json kept = r.unknown();                 // members nobody read, in their order
///   std::vector<std::string> unknownPaths = r.unknownPaths();  // "/futureField"
/// @endcode
#pragma once
#include "prkos/aether/types.hpp"
#include "prkos/geometry/worldScale.hpp"

#include <nlohmann/json.hpp>

#include <cstdint>
#include <initializer_list>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace michelsonMorley {
/// @brief One thing wrong in a preview document, precise enough to point at the field.
struct ReadProblem {
    std::string path{};     ///< JSON pointer, e.g. "/obstacles/2/shape/gapM"; "" for the whole document.
    std::string received{}; ///< What was there, shortened ("missing" when absent).
    std::string expected{}; ///< What would have been right.
    /// @return "<path>: got <received>, expected <expected>".
    std::string text() const;
};

namespace fields {
/// @return `key` escaped for a JSON pointer segment (`~` as `~0`, `/` as `~1`).
std::string escapePointer(std::string_view key);
/// @return A JSON value as short text for a problem ("[1, 2]", "\"abc\"", "{...}").
std::string shortText(const nlohmann::ordered_json& value);

/// @brief Reads the members of one JSON object; remembers which ones it read.
/// @details Borrowed: `object` and `problems` must outlive the reader. An object that is not a JSON object
/// gives one problem and reads as empty.
class Reader {
public:
    Reader(const nlohmann::ordered_json& object, std::string pointer, std::vector<ReadProblem>& problems);

    /// @return The pointer of a member of this object.
    std::string pointerOf(std::string_view key) const;
    /// @return Whether the member exists (marks it read).
    bool has(std::string_view key);
    /// @return The member, or null when missing (marks it read). `required` reports a missing member.
    const nlohmann::ordered_json* member(std::string_view key, bool required = false);

    double number(std::string_view key, double fallback, double minimum, double maximum,
                  bool required = false);
    int integer(std::string_view key, int fallback, int minimum, int maximum, bool required = false);
    std::uint32_t unsigned32(std::string_view key, std::uint32_t fallback, bool required = false);
    bool boolean(std::string_view key, bool fallback);
    std::string text(std::string_view key, std::string fallback, bool required = false);
    /// @brief A point written `[x, y]`.
    prkos::WorldPoint point(std::string_view key, prkos::WorldPoint fallback, bool required = false);
    /// @brief A linear colour written `[r, g, b]`, each 0 or more.
    prkos::aether::Rgb colour(std::string_view key, prkos::aether::Rgb fallback);
    /// @brief One of a list of names. @return The matching value, or `fallback` with a problem.
    template <class E>
    E choice(std::string_view key, std::initializer_list<std::pair<std::string_view, E>> names, E fallback) {
        const nlohmann::ordered_json* v = member(key);
        if (!v) {
            return fallback;
        }
        if (v->is_string()) {
            const std::string s = v->get<std::string>();
            for (const auto& [name, value] : names) {
                if (s == name) {
                    return value;
                }
            }
        }
        std::string expected = "one of";
        for (const auto& entry : names) {
            expected += std::string(" \"") + std::string(entry.first) + "\"";
        }
        problem(key, shortText(*v), expected);
        return fallback;
    }

    /// @brief Report a problem at a member of this object.
    void problem(std::string_view key, std::string received, std::string expected);
    /// @return Members not read so far, in document order (to keep when writing back).
    nlohmann::ordered_json unknown() const;
    /// @return Pointers of the members not read so far.
    std::vector<std::string> unknownPaths() const;
    const std::string& pointer() const {
        return at;
    }

private:
    const nlohmann::ordered_json& json;
    std::string at{};
    std::vector<ReadProblem>& out;
    std::set<std::string, std::less<>> read{};
    bool isObject = false;
};

/// @brief Append the members of `extras` (unknown fields kept from reading) to `object`. Where both have an
/// object under the same key, the extras' members are merged into it (unknown fields of nested objects);
/// members `object` already has are never replaced.
void appendExtras(nlohmann::ordered_json& object, const nlohmann::ordered_json& extras);
/// @return `[x, y]`.
nlohmann::ordered_json pointJson(prkos::WorldPoint p);
/// @return A float as the double of its shortest decimal form (for writing floats of Aether's structs).
double floatAsDouble(float value);
/// @return `[r, g, b]`.
nlohmann::ordered_json colourJson(prkos::aether::Rgb c);
} // namespace fields
} // namespace michelsonMorley
