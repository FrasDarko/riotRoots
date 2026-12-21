/// @file
/// @brief JSON as text: a parse that remembers where every value is, and edits that change only the edited
/// value and keep every other byte of the file (spacing, line breaks, key order, number spelling).
/// @details Aether has no writer of effect JSON, and a writer that re-serialised the whole file would turn
/// a one-number change into a rewrite of the file (and of every diff in the user's version control). So
/// MichelsonMorley edits the text itself:
///
/// - `JsonText::parse` reads strict JSON (RFC 8259; duplicate keys are refused because a JSON pointer could
///   not tell them apart) into an `nlohmann::ordered_json` and a map from JSON pointer to the byte span of
///   the value and of its key. Errors carry the byte offset, line and column (1-based; columns count
///   UTF-8 code points).
/// - The edit functions return a new full text. Bytes outside the edited span are copied unchanged. A new
///   member is placed after the last one of its object, with the separator, indentation and line style of
///   its siblings; a removed member or element takes its comma with it. New values are written on one line
///   (`{"a": 1, "b": [1, 2]}`) when that is shorter than 90 characters, else one member per line, indented
///   like the surrounding text.
/// - Numbers are written as the shortest text that reads back as the same double (`std::to_chars`);
///   integers stay integers.
/// - Stable paths name a value by identity instead of position: `emitters[fire]/particle/size`. Elements of
///   arrays are named by their `id`, else their `name`, else their index. History targets, diffs and the
///   session use them, so that an old command never applies to an unrelated element that took the index.
///
/// Values and texts are plain data; nothing here is shared between threads.
///
/// @code
///   using namespace michelsonMorley;
///   JsonError error;
///   std::optional<JsonText> doc = JsonText::parse(text, &error);
///   if (!doc) { show(error.text()); }                                   // "line 4, column 7: ..."
///   JsonEdit edit = doc->set("/emitters/1/particle/restitution", 0.55);  // only those bytes change
///   if (edit) { document.edit("Change restitution", "emitters[debris]/particle/restitution", edit.text); }
///   JsonEditor many(doc->text());                                        // several edits in a row
///   many.remove("/emitters/2").set("/cost/maxParticles", 80);
///   std::string path = stablePathOf(doc->value(), "/emitters/0/render");  // "emitters[fire]/render"
/// @endcode
#pragma once
#include <nlohmann/json.hpp>

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace michelsonMorley {
/// The JSON value type of every document: keys keep the order of the file.
using Json = nlohmann::ordered_json;

/// @brief `object[key]` when `object` is an object whose member `key` has T's JSON type, else `fallback`.
/// nlohmann's `value()` throws when the member has another type, and a file written by hand may hold
/// anything (`"loop": 1`), so everything that reads documents, drafts or the session reads through this.
/// Integral types take only JSON integers, floating types any number, `bool` only booleans, strings only
/// strings; `Json` takes any value.
template <class T> T valueOr(const Json& object, const std::string& key, T fallback) {
    if (!object.is_object()) {
        return fallback;
    }
    const auto found = object.find(key);
    if (found == object.end()) {
        return fallback;
    }
    const Json& v = *found;
    if constexpr (std::is_same_v<T, bool>) {
        return v.is_boolean() ? v.get<bool>() : fallback;
    } else if constexpr (std::is_integral_v<T>) {
        return v.is_number_integer() ? v.get<T>() : fallback;
    } else if constexpr (std::is_floating_point_v<T>) {
        return v.is_number() ? v.get<T>() : fallback;
    } else if constexpr (std::is_same_v<T, std::string>) {
        return v.is_string() ? v.get<std::string>() : fallback;
    } else {
        static_assert(std::is_same_v<T, Json>, "valueOr reads booleans, numbers, strings and Json");
        return v;
    }
}
/// @brief The same for a string member with a literal fallback.
inline std::string valueOr(const Json& object, const std::string& key, const char* fallback) {
    return valueOr(object, key, std::string(fallback));
}

/// @brief Bytes [begin, end) of a text.
struct TextSpan {
    std::size_t begin = 0, end = 0;
    std::size_t size() const {
        return end - begin;
    }
    bool operator==(const TextSpan&) const = default;
};

/// @brief A place in a text for people and editors: 1-based line and column (UTF-8 code points).
struct TextPosition {
    int line = 1, column = 1;
};

/// @brief Where one value of a document is.
struct JsonSpan {
    TextSpan value;      ///< The value, from its first to its last byte (brackets and quotes included).
    TextSpan key;        ///< An object member's key, quotes included; empty for elements and the root.
    bool member = false; ///< The value belongs to an object (it has a key).
};

/// @brief Why a text is not JSON.
struct JsonError {
    std::size_t offset = 0; ///< Byte where reading stopped.
    TextPosition position;
    std::string message;
    /// @return "line L, column C: message".
    std::string text() const;
};

/// @brief The result of an edit: a whole new text, or why the edit was refused.
struct JsonEdit {
    bool ok = false;
    std::string text;  ///< The new document text when ok.
    std::string error; ///< Why not, when not ok (a missing pointer, a non-finite number, ...).
    explicit operator bool() const {
        return ok;
    }
};

/// @brief A parsed document that knows the byte span of each of its values.
class JsonText {
public:
    /// @brief Parse a whole text. @return The document, or nothing with `error` filled (when given).
    static std::optional<JsonText> parse(std::string text, JsonError* error = nullptr);

    const std::string& text() const {
        return source;
    }
    const Json& value() const {
        return root;
    }
    /// @return The value at a JSON pointer ("" is the root), or null when there is none.
    const Json* find(std::string_view pointer) const;
    /// @return The spans of the value at a pointer, or null when there is none.
    const JsonSpan* span(std::string_view pointer) const;
    /// @return Line and column of a byte offset.
    TextPosition position(std::size_t offset) const;
    /// @return Line and column of the value at `pointer`; for a missing value, of its nearest existing
    /// ancestor (a missing member is reported where its object is).
    TextPosition positionOf(std::string_view pointer) const;
    /// @return The original text of a span.
    std::string_view slice(TextSpan span) const {
        return std::string_view(source).substr(span.begin, span.size());
    }

    /// @brief Replace the value at `pointer` (it must exist; the root may be replaced too).
    JsonEdit replace(std::string_view pointer, const Json& value) const;
    /// @brief Replace the value, or add it as a member of its object when missing. Missing parent objects
    /// are created on the way (`/emitters/0/particle/size` adds `"particle": {"size": ...}`); a missing
    /// array element is an error.
    JsonEdit set(std::string_view pointer, const Json& value) const;
    /// @brief Remove an object member or an array element together with its comma.
    JsonEdit remove(std::string_view pointer) const;
    /// @brief Insert an element into the array at `arrayPointer` before `index` (`index == size` appends).
    JsonEdit insert(std::string_view arrayPointer, std::size_t index, const Json& value) const;
    /// @brief Append an element; creates the array as a member when it is missing and its parent is an
    /// object.
    JsonEdit append(std::string_view arrayPointer, const Json& value) const;
    /// @brief Move the element at `from` so that it ends up at index `to`; the spacing between elements stays
    /// where it was and the elements' own texts move unchanged.
    JsonEdit move(std::string_view arrayPointer, std::size_t from, std::size_t to) const;

private:
    JsonText() = default;
    /// @return The text of a new value placed on a line indented by `indent`.
    std::string format(const Json& value, std::string_view indent) const;
    /// @return The whitespace a line starts with, for the line holding byte `offset`.
    std::string lineIndent(std::size_t offset) const;
    JsonEdit addMember(std::string_view objectPointer, const std::string& key, const Json& value) const;
    JsonEdit splice(TextSpan span, std::string_view replacement) const;

    std::string source;
    Json root;
    std::map<std::string, JsonSpan, std::less<>> spans;
    std::vector<std::size_t> lineStarts;
    std::string indentUnit = "  "; ///< The document's smallest indentation step (2 spaces when unknown).
};

/// @brief Several edits in a row: each is applied to the result of the one before. After the first failed
/// edit the rest are skipped and `error()` says what failed; `text()` is then the text before that edit.
class JsonEditor {
public:
    explicit JsonEditor(std::string text);
    explicit JsonEditor(const JsonText& text) : current(text) {}

    JsonEditor& replace(std::string_view pointer, const Json& value);
    JsonEditor& set(std::string_view pointer, const Json& value);
    JsonEditor& remove(std::string_view pointer);
    JsonEditor& insert(std::string_view arrayPointer, std::size_t index, const Json& value);
    JsonEditor& append(std::string_view arrayPointer, const Json& value);
    JsonEditor& move(std::string_view arrayPointer, std::size_t from, std::size_t to);

    bool ok() const {
        return failure.empty() && current.has_value();
    }
    const std::string& error() const {
        return failure;
    }
    /// @return The document after the edits so far, or null when the starting text was not JSON.
    const JsonText* document() const {
        return current ? &*current : nullptr;
    }
    /// @return The text after the successful edits.
    std::string text() const;

private:
    JsonEditor& apply(const JsonEdit& edit);
    std::optional<JsonText> current;
    std::string failure;
};

/// @return The shortest decimal text that reads back as `value` ("0.1", "1e-07", "40"). @pre finite.
std::string formatNumber(double value);
/// @return A value as one line in the style of the effect files: `{"a": 1, "b": [1, 2]}`.
std::string compactJson(const Json& value);

/// @return `parent` + "/" + the escaped key (`~` and `/` as `~0`, `~1`).
std::string pointerAppend(std::string_view parent, std::string_view key);
/// @return `parent` + "/" + index.
std::string pointerAppend(std::string_view parent, std::size_t index);
/// @return The unescaped reference tokens of a pointer ("" gives none).
std::vector<std::string> pointerTokens(std::string_view pointer);
/// @return The pointer without its last token ("" for the root and its direct members).
std::string pointerParent(std::string_view pointer);

/// @return The identity of an array element: its string `id`, else its string `name`, else empty.
std::string elementIdentity(const Json& element);
/// @return The stable path of a pointer: `emitters[fire]/particle/size`, `medium[1]/amount`; empty for the
/// root. Tokens that do not exist are kept as they are.
std::string stablePathOf(const Json& root, std::string_view pointer);
/// @return The JSON pointer of a stable path in this document, or nothing when an element it names is
/// gone. An identity is matched against `id` and `name` first and read as an index only when no element
/// carries it.
std::optional<std::string> pointerOf(const Json& root, std::string_view stablePath);
} // namespace michelsonMorley
