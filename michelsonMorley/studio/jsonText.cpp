#include "studio/jsonText.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <utility>

namespace michelsonMorley {
namespace {
/// Values written on one line when their one-line text is shorter than this (characters).
constexpr std::size_t inlineLimit = 90;
/// The repository's line length: a new member that would push a wrapped object's line past it goes on
/// a new line instead.
constexpr std::size_t lineLimit = 110;
/// Deeper nesting than this is refused rather than risking the stack (effects nest five levels).
constexpr int maxDepth = 256;

struct ParseFailure {
    std::size_t offset;
    std::string message;
};

std::string jsonString(std::string_view text) {
    return Json(std::string(text)).dump(-1, ' ', false, Json::error_handler_t::replace);
}

void appendUtf8(std::string& out, std::uint32_t code) {
    if (code < 0x80) {
        out += char(code);
    } else if (code < 0x800) {
        out += char(0xC0 | (code >> 6));
        out += char(0x80 | (code & 0x3F));
    } else if (code < 0x10000) {
        out += char(0xE0 | (code >> 12));
        out += char(0x80 | ((code >> 6) & 0x3F));
        out += char(0x80 | (code & 0x3F));
    } else {
        out += char(0xF0 | (code >> 18));
        out += char(0x80 | ((code >> 12) & 0x3F));
        out += char(0x80 | ((code >> 6) & 0x3F));
        out += char(0x80 | (code & 0x3F));
    }
}

/// A strict recursive-descent reader that records the span of every value under its JSON pointer.
class Parser {
public:
    Parser(const std::string& text, std::map<std::string, JsonSpan, std::less<>>& out)
        : s(text), spans(out) {}

    Json document() {
        if (s.compare(0, 3, "\xEF\xBB\xBF") == 0) {
            i = 3; // a UTF-8 byte order mark is kept in the text and skipped by the reader
        }
        skipSpace();
        Json root = value("", {}, false);
        skipSpace();
        if (i != s.size()) {
            fail("text after the end of the document");
        }
        return root;
    }

private:
    [[noreturn]] void fail(std::string message) const {
        throw ParseFailure{i, std::move(message)};
    }
    void skipSpace() {
        while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) {
            ++i;
        }
    }
    char peek() const {
        return i < s.size() ? s[i] : '\0';
    }
    void expect(char c, const char* what) {
        if (peek() != c) {
            fail(std::string("expected ") + what);
        }
        ++i;
    }

    Json value(const std::string& pointer, TextSpan key, bool member) {
        if (i >= s.size()) {
            fail("unexpected end of the text, expected a value");
        }
        const std::size_t begin = i;
        Json result;
        const char c = s[i];
        if (c == '{') {
            result = object(pointer);
        } else if (c == '[') {
            result = array(pointer);
        } else if (c == '"') {
            result = string();
        } else if (c == '-' || (c >= '0' && c <= '9')) {
            result = number();
        } else if (s.compare(i, 4, "true") == 0) {
            i += 4;
            result = true;
        } else if (s.compare(i, 5, "false") == 0) {
            i += 5;
            result = false;
        } else if (s.compare(i, 4, "null") == 0) {
            i += 4;
            result = nullptr;
        } else {
            fail("expected a value (object, array, string, number, true, false or null)");
        }
        spans[pointer] = JsonSpan{{begin, i}, key, member};
        return result;
    }

    Json object(const std::string& pointer) {
        if (++depth > maxDepth) {
            fail("nesting deeper than " + std::to_string(maxDepth) + " levels");
        }
        ++i;
        Json result = Json::object();
        skipSpace();
        if (peek() == '}') {
            ++i;
            --depth;
            return result;
        }
        for (;;) {
            skipSpace();
            if (peek() != '"') {
                fail("expected a key in double quotes");
            }
            const std::size_t keyBegin = i;
            std::string key = string();
            const TextSpan keySpan{keyBegin, i};
            if (result.contains(key)) {
                i = keyBegin;
                fail("the key \"" + key + "\" appears twice in one object");
            }
            skipSpace();
            expect(':', "':' after the key");
            skipSpace();
            const std::string child = pointerAppend(pointer, key);
            result[key] = value(child, keySpan, true);
            skipSpace();
            if (peek() == ',') {
                ++i;
                continue;
            }
            expect('}', "',' or '}' after a member");
            break;
        }
        --depth;
        return result;
    }

    Json array(const std::string& pointer) {
        if (++depth > maxDepth) {
            fail("nesting deeper than " + std::to_string(maxDepth) + " levels");
        }
        ++i;
        Json result = Json::array();
        skipSpace();
        if (peek() == ']') {
            ++i;
            --depth;
            return result;
        }
        for (;;) {
            skipSpace();
            result.push_back(value(pointerAppend(pointer, result.size()), {}, false));
            skipSpace();
            if (peek() == ',') {
                ++i;
                continue;
            }
            expect(']', "',' or ']' after an element");
            break;
        }
        --depth;
        return result;
    }

    std::uint32_t hex4() {
        if (i + 4 > s.size()) {
            fail("unfinished \\u escape");
        }
        std::uint32_t code = 0;
        for (int k = 0; k < 4; ++k) {
            const char h = s[i++];
            code <<= 4;
            if (h >= '0' && h <= '9') {
                code |= std::uint32_t(h - '0');
            } else if (h >= 'a' && h <= 'f') {
                code |= std::uint32_t(h - 'a' + 10);
            } else if (h >= 'A' && h <= 'F') {
                code |= std::uint32_t(h - 'A' + 10);
            } else {
                --i;
                fail("expected four hex digits after \\u");
            }
        }
        return code;
    }

    std::string string() {
        ++i; // the opening quote
        std::string out;
        for (;;) {
            if (i >= s.size()) {
                fail("unfinished string");
            }
            const char c = s[i];
            if (c == '"') {
                ++i;
                return out;
            }
            if (static_cast<unsigned char>(c) < 0x20) {
                fail("a control character inside a string (write it as an escape)");
            }
            if (c != '\\') {
                out += c;
                ++i;
                continue;
            }
            ++i;
            const char e = peek();
            ++i;
            switch (e) {
            case '"':
                out += '"';
                break;
            case '\\':
                out += '\\';
                break;
            case '/':
                out += '/';
                break;
            case 'b':
                out += '\b';
                break;
            case 'f':
                out += '\f';
                break;
            case 'n':
                out += '\n';
                break;
            case 'r':
                out += '\r';
                break;
            case 't':
                out += '\t';
                break;
            case 'u': {
                std::uint32_t code = hex4();
                if (code >= 0xD800 && code <= 0xDBFF) {
                    if (s.compare(i, 2, "\\u") != 0) {
                        fail("a lone high surrogate in a \\u escape");
                    }
                    i += 2;
                    const std::uint32_t low = hex4();
                    if (low < 0xDC00 || low > 0xDFFF) {
                        fail("a high surrogate without its low half");
                    }
                    code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
                } else if (code >= 0xDC00 && code <= 0xDFFF) {
                    fail("a lone low surrogate in a \\u escape");
                }
                appendUtf8(out, code);
                break;
            }
            default:
                --i;
                fail("an unknown escape in a string");
            }
        }
    }

    Json number() {
        const std::size_t begin = i;
        bool integral = true;
        if (peek() == '-') {
            ++i;
        }
        if (peek() == '0') {
            ++i;
        } else if (peek() >= '1' && peek() <= '9') {
            while (peek() >= '0' && peek() <= '9') {
                ++i;
            }
        } else {
            fail("expected a digit");
        }
        if (peek() == '.') {
            integral = false;
            ++i;
            if (!(peek() >= '0' && peek() <= '9')) {
                fail("expected a digit after the decimal point");
            }
            while (peek() >= '0' && peek() <= '9') {
                ++i;
            }
        }
        if (peek() == 'e' || peek() == 'E') {
            integral = false;
            ++i;
            if (peek() == '+' || peek() == '-') {
                ++i;
            }
            if (!(peek() >= '0' && peek() <= '9')) {
                fail("expected a digit in the exponent");
            }
            while (peek() >= '0' && peek() <= '9') {
                ++i;
            }
        }
        const char* first = s.data() + begin;
        const char* last = s.data() + i;
        if (integral) {
            std::int64_t signedValue = 0;
            if (auto r = std::from_chars(first, last, signedValue); r.ec == std::errc{} && r.ptr == last) {
                return Json(signedValue);
            }
            std::uint64_t unsignedValue = 0;
            if (auto r = std::from_chars(first, last, unsignedValue); r.ec == std::errc{} && r.ptr == last) {
                return Json(unsignedValue);
            }
        }
        double real = 0;
        const auto r = std::from_chars(first, last, real);
        if (r.ec != std::errc{} || r.ptr != last || !std::isfinite(real)) {
            i = begin;
            fail("a number too large to read");
        }
        return Json(real);
    }

    const std::string& s;
    std::map<std::string, JsonSpan, std::less<>>& spans;
    std::size_t i = 0;
    int depth = 0;
};

void compactInto(const Json& v, std::string& out) {
    switch (v.type()) {
    case Json::value_t::object: {
        out += '{';
        bool first = true;
        for (const auto& [key, child] : v.items()) {
            if (!first) {
                out += ", ";
            }
            first = false;
            out += jsonString(key);
            out += ": ";
            compactInto(child, out);
        }
        out += '}';
        break;
    }
    case Json::value_t::array: {
        out += '[';
        bool first = true;
        for (const Json& child : v) {
            if (!first) {
                out += ", ";
            }
            first = false;
            compactInto(child, out);
        }
        out += ']';
        break;
    }
    case Json::value_t::string:
        out += jsonString(v.get_ref<const std::string&>());
        break;
    case Json::value_t::boolean:
        out += v.get<bool>() ? "true" : "false";
        break;
    case Json::value_t::number_integer:
        out += std::to_string(v.get<std::int64_t>());
        break;
    case Json::value_t::number_unsigned:
        out += std::to_string(v.get<std::uint64_t>());
        break;
    case Json::value_t::number_float:
        out += formatNumber(v.get<double>());
        break;
    default:
        out += "null";
        break;
    }
}

bool finiteEverywhere(const Json& v) {
    if (v.is_number_float()) {
        return std::isfinite(v.get<double>());
    }
    if (v.is_structured()) {
        for (const Json& child : v) {
            if (!finiteEverywhere(child)) {
                return false;
            }
        }
    }
    return true;
}

std::string formatted(const Json& v, const std::string& indent, const std::string& unit) {
    std::string one = compactJson(v);
    if (one.size() < inlineLimit || !v.is_structured() || v.empty()) {
        return one;
    }
    const std::string inner = indent + unit;
    std::string out = v.is_object() ? "{\n" : "[\n";
    bool first = true;
    if (v.is_object()) {
        for (const auto& [key, child] : v.items()) {
            out += first ? "" : ",\n";
            first = false;
            out += inner + jsonString(key) + ": " + formatted(child, inner, unit);
        }
    } else {
        for (const Json& child : v) {
            out += first ? "" : ",\n";
            first = false;
            out += inner + formatted(child, inner, unit);
        }
    }
    out += "\n" + indent + (v.is_object() ? "}" : "]");
    return out;
}

JsonEdit refused(std::string why) {
    JsonEdit edit;
    edit.error = std::move(why);
    return edit;
}

std::string escapeToken(std::string_view token) {
    std::string out;
    for (char c : token) {
        if (c == '~') {
            out += "~0";
        } else if (c == '/') {
            out += "~1";
        } else {
            out += c;
        }
    }
    return out;
}

std::optional<std::size_t> indexToken(std::string_view token) {
    if (token.empty() || (token.size() > 1 && token[0] == '0')) {
        return std::nullopt;
    }
    std::size_t index = 0;
    const auto r = std::from_chars(token.data(), token.data() + token.size(), index);
    if (r.ec != std::errc{} || r.ptr != token.data() + token.size()) {
        return std::nullopt;
    }
    return index;
}
} // namespace

std::string JsonError::text() const {
    return "line " + std::to_string(position.line) + ", column " + std::to_string(position.column) + ": " +
           message;
}

std::optional<JsonText> JsonText::parse(std::string text, JsonError* error) {
    JsonText doc;
    doc.source = std::move(text);
    doc.lineStarts.push_back(0);
    for (std::size_t k = 0; k < doc.source.size(); ++k) {
        if (doc.source[k] == '\n') {
            doc.lineStarts.push_back(k + 1);
        }
    }
    try {
        Parser parser(doc.source, doc.spans);
        doc.root = parser.document();
    } catch (const ParseFailure& failure) {
        if (error) {
            error->offset = failure.offset;
            error->position = doc.position(failure.offset);
            error->message = failure.message;
        }
        return std::nullopt;
    }
    // The indentation step: the smallest positive indentation of a line (tabs win when a line uses them).
    std::size_t smallest = 0;
    for (std::size_t start : doc.lineStarts) {
        std::size_t k = start;
        while (k < doc.source.size() && doc.source[k] == ' ') {
            ++k;
        }
        if (k < doc.source.size() && doc.source[k] == '\t' && k == start) {
            doc.indentUnit = "\t";
            smallest = 0;
            break;
        }
        const std::size_t width = k - start;
        if (width > 0 && k < doc.source.size() && doc.source[k] != '\n' &&
            (smallest == 0 || width < smallest)) {
            smallest = width;
        }
    }
    if (smallest > 0) {
        doc.indentUnit.assign(smallest, ' ');
    }
    return doc;
}

const Json* JsonText::find(std::string_view pointer) const {
    if (!spans.contains(pointer)) {
        return nullptr;
    }
    try {
        return &root.at(Json::json_pointer(std::string(pointer)));
    } catch (const Json::exception&) {
        return nullptr;
    }
}

const JsonSpan* JsonText::span(std::string_view pointer) const {
    const auto found = spans.find(pointer);
    return found == spans.end() ? nullptr : &found->second;
}

TextPosition JsonText::position(std::size_t offset) const {
    offset = std::min(offset, source.size());
    const auto after = std::upper_bound(lineStarts.begin(), lineStarts.end(), offset);
    const std::size_t line =
        std::size_t(after - lineStarts.begin()); // 1-based: the count of starts <= offset
    const std::size_t start = lineStarts[line - 1];
    int column = 1;
    for (std::size_t k = start; k < offset; ++k) {
        if ((static_cast<unsigned char>(source[k]) & 0xC0) != 0x80) {
            ++column;
        }
    }
    return {int(line), column};
}

TextPosition JsonText::positionOf(std::string_view pointer) const {
    std::string at(pointer);
    while (!at.empty() && !spans.contains(at)) {
        at = pointerParent(at);
    }
    const JsonSpan* found = span(at);
    return found ? position(found->member ? found->key.begin : found->value.begin) : TextPosition{};
}

std::string JsonText::lineIndent(std::size_t offset) const {
    const auto after = std::upper_bound(lineStarts.begin(), lineStarts.end(), offset);
    const std::size_t start = *(after - 1);
    std::size_t k = start;
    while (k < source.size() && (source[k] == ' ' || source[k] == '\t')) {
        ++k;
    }
    return source.substr(start, k - start);
}

std::string JsonText::format(const Json& value, std::string_view indent) const {
    return formatted(value, std::string(indent), indentUnit);
}

JsonEdit JsonText::splice(TextSpan where, std::string_view replacement) const {
    JsonEdit edit;
    edit.ok = true;
    edit.text.reserve(source.size() - where.size() + replacement.size());
    edit.text.append(source, 0, where.begin);
    if (source.find("\r\n") == std::string::npos) {
        edit.text.append(replacement);
    } else {
        // A file with CRLF line ends keeps them: the new text's line breaks (raw ones are only ever line
        // breaks; JSON strings escape theirs) follow the file's.
        for (std::size_t k = 0; k < replacement.size(); ++k) {
            if (replacement[k] == '\n' && (k == 0 || replacement[k - 1] != '\r')) {
                edit.text += '\r';
            }
            edit.text += replacement[k];
        }
    }
    edit.text.append(source, where.end, std::string::npos);
    return edit;
}

JsonEdit JsonText::replace(std::string_view pointer, const Json& value) const {
    if (!finiteEverywhere(value)) {
        return refused("a number that is not finite cannot be written to JSON");
    }
    const JsonSpan* at = span(pointer);
    if (!at) {
        return refused("nothing at " + std::string(pointer));
    }
    return splice(at->value, format(value, lineIndent(at->value.begin)));
}

JsonEdit JsonText::set(std::string_view pointer, const Json& value) const {
    if (span(pointer)) {
        return replace(pointer, value);
    }
    if (!finiteEverywhere(value)) {
        return refused("a number that is not finite cannot be written to JSON");
    }
    // Walk up to the nearest existing ancestor; wrap the value in objects for the missing ones.
    std::vector<std::string> missing;
    std::string at(pointer);
    while (!at.empty() && !span(at)) {
        const std::vector<std::string> tokens = pointerTokens(at);
        missing.push_back(tokens.back());
        at = pointerParent(at);
    }
    const Json* ancestor = find(at);
    if (ancestor && ancestor->is_array() && missing.size() == 1 && missing.back() == "-") {
        return insert(at, ancestor->size(), value);
    }
    if (!ancestor || !ancestor->is_object()) {
        return refused("no object at " + (at.empty() ? std::string("the root") : at) + " to hold " +
                       std::string(pointer));
    }
    // A token inside a parent that does not exist yet names a member of a new object; an index there
    // ("/textures/0/path" without textures) means an array element that is missing, which is an error.
    for (std::size_t k = 0; k + 1 < missing.size(); ++k) {
        const std::string& token = missing[k];
        if (token == "-" || (!token.empty() && std::all_of(token.begin(), token.end(),
                                                           [](char c) { return c >= '0' && c <= '9'; }))) {
            return refused("an array element that is missing is not created (" + std::string(pointer) + ")");
        }
    }
    Json nested = value;
    for (std::size_t k = 0; k + 1 < missing.size(); ++k) {
        Json wrapper = Json::object();
        wrapper[missing[k]] = std::move(nested);
        nested = std::move(wrapper);
    }
    return addMember(at, missing.back(), nested);
}

JsonEdit JsonText::addMember(std::string_view objectPointer, const std::string& key,
                             const Json& value) const {
    const JsonSpan* objectSpan = span(objectPointer);
    const Json* object = find(objectPointer);
    if (!objectSpan || !object || !object->is_object()) {
        return refused("no object at " + std::string(objectPointer));
    }
    const std::string keyText = jsonString(key);
    const std::string indent = lineIndent(objectSpan->value.begin);
    if (object->empty()) {
        const std::string one = compactJson(value);
        if (keyText.size() + 2 + one.size() < inlineLimit) {
            return splice(objectSpan->value, "{" + keyText + ": " + one + "}");
        }
        const std::string inner = indent + indentUnit;
        return splice(objectSpan->value,
                      "{\n" + inner + keyText + ": " + format(value, inner) + "\n" + indent + "}");
    }
    std::vector<std::string> keys;
    for (const auto& [k, child] : object->items()) {
        keys.push_back(k);
    }
    const JsonSpan& last = *span(pointerAppend(objectPointer, keys.back()));
    const JsonSpan& first = *span(pointerAppend(objectPointer, keys.front()));
    const std::string keyValue = source.substr(last.key.end, last.value.begin - last.key.end);
    std::string gap;
    if (keys.size() >= 2) {
        const JsonSpan& previous = *span(pointerAppend(objectPointer, keys[keys.size() - 2]));
        const std::string between = source.substr(previous.value.end, last.key.begin - previous.value.end);
        gap = between.substr(between.find(',') + 1);
    } else {
        const std::string lead =
            source.substr(objectSpan->value.begin + 1, first.key.begin - objectSpan->value.begin - 1);
        gap = lead.find('\n') != std::string::npos ? lead.substr(lead.rfind('\n')) : " ";
    }
    const bool multiLine = gap.find('\n') != std::string::npos;
    const std::string memberIndent = multiLine ? gap.substr(gap.rfind('\n') + 1) : lineIndent(last.key.begin);
    std::string member = keyText + keyValue + format(value, memberIndent);
    if (!multiLine) {
        // A wrapped one-line style object (several members per line): start a new line rather than run
        // past the line length.
        const std::size_t column = last.value.end - (source.rfind('\n', last.value.end) + 1);
        const bool wrapped = slice(objectSpan->value).find('\n') != std::string_view::npos;
        const std::size_t firstLine =
            member.find('\n') == std::string::npos ? member.size() : member.find('\n');
        if (wrapped && column + 1 + gap.size() + firstLine > lineLimit) {
            gap = "\n" + memberIndent;
        }
    }
    return splice({last.value.end, last.value.end}, "," + gap + member);
}

JsonEdit JsonText::insert(std::string_view arrayPointer, std::size_t index, const Json& value) const {
    if (!finiteEverywhere(value)) {
        return refused("a number that is not finite cannot be written to JSON");
    }
    const JsonSpan* arraySpan = span(arrayPointer);
    const Json* array = find(arrayPointer);
    if (!arraySpan || !array || !array->is_array()) {
        return refused("no array at " + std::string(arrayPointer));
    }
    const std::size_t n = array->size();
    if (index > n) {
        return refused("index " + std::to_string(index) + " is past the end of " + std::string(arrayPointer));
    }
    const std::string indent = lineIndent(arraySpan->value.begin);
    if (n == 0) {
        const std::string one = compactJson(value);
        if (one.size() < inlineLimit) {
            return splice(arraySpan->value, "[" + one + "]");
        }
        const std::string inner = indent + indentUnit;
        return splice(arraySpan->value, "[\n" + inner + format(value, inner) + "\n" + indent + "]");
    }
    const auto element = [&](std::size_t k) -> const JsonSpan& {
        return *span(pointerAppend(arrayPointer, k));
    };
    std::string gap;
    std::size_t reference = 0;
    if (n >= 2) {
        const std::size_t a = index == 0 ? 0 : (index >= n ? n - 2 : index - 1);
        const std::string between =
            source.substr(element(a).value.end, element(a + 1).value.begin - element(a).value.end);
        gap = between.substr(between.find(',') + 1);
        reference = a + 1;
    } else {
        const std::string lead =
            source.substr(arraySpan->value.begin + 1, element(0).value.begin - arraySpan->value.begin - 1);
        gap = lead.find('\n') != std::string::npos ? lead.substr(lead.rfind('\n')) : " ";
    }
    const bool multiLine = gap.find('\n') != std::string::npos;
    const std::string memberIndent =
        multiLine ? gap.substr(gap.rfind('\n') + 1) : lineIndent(element(reference).value.begin);
    const std::string text = format(value, memberIndent);
    if (index < n) {
        const std::size_t at = element(index).value.begin;
        return splice({at, at}, text + "," + gap);
    }
    const std::size_t at = element(n - 1).value.end;
    return splice({at, at}, "," + gap + text);
}

JsonEdit JsonText::append(std::string_view arrayPointer, const Json& value) const {
    const Json* array = find(arrayPointer);
    if (!array) {
        return set(arrayPointer, Json::array({value}));
    }
    if (!array->is_array()) {
        return refused("no array at " + std::string(arrayPointer));
    }
    return insert(arrayPointer, array->size(), value);
}

JsonEdit JsonText::remove(std::string_view pointer) const {
    if (pointer.empty()) {
        return refused("the whole document cannot be removed");
    }
    const JsonSpan* self = span(pointer);
    if (!self) {
        return refused("nothing at " + std::string(pointer));
    }
    const std::string parentPointer = pointerParent(pointer);
    const Json* parent = find(parentPointer);
    const JsonSpan* parentSpan = span(parentPointer);
    std::vector<const JsonSpan*> children;
    std::size_t index = 0;
    if (parent->is_object()) {
        for (const auto& [key, child] : parent->items()) {
            const JsonSpan* s = span(pointerAppend(parentPointer, key));
            index = s == self ? children.size() : index;
            children.push_back(s);
        }
    } else {
        for (std::size_t k = 0; k < parent->size(); ++k) {
            const JsonSpan* s = span(pointerAppend(parentPointer, k));
            index = s == self ? k : index;
            children.push_back(s);
        }
    }
    const auto start = [&](std::size_t k) {
        return children[k]->member ? children[k]->key.begin : children[k]->value.begin;
    };
    const std::size_t n = children.size();
    if (n == 1) {
        return splice({parentSpan->value.begin + 1, parentSpan->value.end - 1}, "");
    }
    if (index + 1 < n) {
        return splice({start(index), start(index + 1)}, "");
    }
    return splice({children[index - 1]->value.end, children[index]->value.end}, "");
}

JsonEdit JsonText::move(std::string_view arrayPointer, std::size_t from, std::size_t to) const {
    const Json* array = find(arrayPointer);
    if (!array || !array->is_array()) {
        return refused("no array at " + std::string(arrayPointer));
    }
    const std::size_t n = array->size();
    if (from >= n || to >= n) {
        return refused("index out of range in " + std::string(arrayPointer));
    }
    if (from == to) {
        JsonEdit same;
        same.ok = true;
        same.text = source;
        return same;
    }
    std::vector<TextSpan> slots;
    std::vector<std::string> texts;
    for (std::size_t k = 0; k < n; ++k) {
        slots.push_back(span(pointerAppend(arrayPointer, k))->value);
        texts.emplace_back(slice(slots.back()));
    }
    std::string moved = std::move(texts[from]);
    texts.erase(texts.begin() + std::ptrdiff_t(from));
    texts.insert(texts.begin() + std::ptrdiff_t(to), std::move(moved));
    JsonEdit edit;
    edit.ok = true;
    edit.text.append(source, 0, slots.front().begin);
    for (std::size_t k = 0; k < n; ++k) {
        edit.text += texts[k];
        if (k + 1 < n) {
            edit.text.append(source, slots[k].end, slots[k + 1].begin - slots[k].end);
        }
    }
    edit.text.append(source, slots.back().end, std::string::npos);
    return edit;
}

JsonEditor::JsonEditor(std::string text) {
    JsonError error;
    current = JsonText::parse(std::move(text), &error);
    if (!current) {
        failure = "the text is not JSON: " + error.text();
    }
}

JsonEditor& JsonEditor::apply(const JsonEdit& edit) {
    if (!edit) {
        failure = edit.error;
        return *this;
    }
    JsonError error;
    std::optional<JsonText> next = JsonText::parse(edit.text, &error);
    if (!next) {
        failure = "an edit produced text that is not JSON (" + error.text() + ")";
        return *this;
    }
    current = std::move(next);
    return *this;
}

JsonEditor& JsonEditor::replace(std::string_view pointer, const Json& value) {
    return ok() ? apply(current->replace(pointer, value)) : *this;
}
JsonEditor& JsonEditor::set(std::string_view pointer, const Json& value) {
    return ok() ? apply(current->set(pointer, value)) : *this;
}
JsonEditor& JsonEditor::remove(std::string_view pointer) {
    return ok() ? apply(current->remove(pointer)) : *this;
}
JsonEditor& JsonEditor::insert(std::string_view arrayPointer, std::size_t index, const Json& value) {
    return ok() ? apply(current->insert(arrayPointer, index, value)) : *this;
}
JsonEditor& JsonEditor::append(std::string_view arrayPointer, const Json& value) {
    return ok() ? apply(current->append(arrayPointer, value)) : *this;
}
JsonEditor& JsonEditor::move(std::string_view arrayPointer, std::size_t from, std::size_t to) {
    return ok() ? apply(current->move(arrayPointer, from, to)) : *this;
}

std::string JsonEditor::text() const {
    return current ? current->text() : std::string();
}

std::string formatNumber(double value) {
    char text[64];
    const auto r = std::to_chars(text, text + sizeof text, value);
    return std::string(text, r.ptr);
}

std::string compactJson(const Json& value) {
    std::string out;
    compactInto(value, out);
    return out;
}

std::string pointerAppend(std::string_view parent, std::string_view key) {
    return std::string(parent) + "/" + escapeToken(key);
}

std::string pointerAppend(std::string_view parent, std::size_t index) {
    return std::string(parent) + "/" + std::to_string(index);
}

std::vector<std::string> pointerTokens(std::string_view pointer) {
    std::vector<std::string> tokens;
    if (pointer.empty()) {
        return tokens;
    }
    std::size_t k = 1; // past the leading '/'
    std::string token;
    for (; k <= pointer.size(); ++k) {
        if (k == pointer.size() || pointer[k] == '/') {
            tokens.push_back(token);
            token.clear();
            continue;
        }
        if (pointer[k] == '~' && k + 1 < pointer.size()) {
            token += pointer[k + 1] == '1' ? '/' : '~';
            ++k;
        } else {
            token += pointer[k];
        }
    }
    return tokens;
}

std::string pointerParent(std::string_view pointer) {
    const std::size_t slash = pointer.rfind('/');
    return slash == std::string_view::npos ? std::string() : std::string(pointer.substr(0, slash));
}

std::string elementIdentity(const Json& element) {
    if (!element.is_object()) {
        return {};
    }
    for (const char* key : {"id", "name"}) {
        const auto found = element.find(key);
        if (found != element.end() && found->is_string()) {
            return found->get<std::string>();
        }
    }
    return {};
}

std::string stablePathOf(const Json& root, std::string_view pointer) {
    std::string out;
    const Json* at = &root;
    for (const std::string& token : pointerTokens(pointer)) {
        if (at && at->is_array()) {
            const std::optional<std::size_t> index = indexToken(token);
            if (index && *index < at->size()) {
                const std::string id = elementIdentity((*at)[*index]);
                out += "[" + (id.empty() ? token : id) + "]";
                at = &(*at)[*index];
                continue;
            }
            out += "[" + token + "]";
            at = nullptr;
            continue;
        }
        if (at && at->is_object()) {
            out += (out.empty() ? "" : "/") + token;
            const auto found = at->find(token);
            at = found == at->end() ? nullptr : &*found;
            continue;
        }
        out += indexToken(token) ? "[" + token + "]" : (out.empty() ? "" : "/") + token;
        at = nullptr;
    }
    return out;
}

std::optional<std::string> pointerOf(const Json& root, std::string_view stablePath) {
    std::string pointer;
    const Json* at = &root;
    std::size_t k = 0;
    while (k < stablePath.size()) {
        if (stablePath[k] == '/') {
            ++k;
            continue;
        }
        if (stablePath[k] == '[') {
            const std::size_t close = stablePath.find(']', k);
            if (close == std::string_view::npos || !at->is_array()) {
                return std::nullopt;
            }
            const std::string_view identity = stablePath.substr(k + 1, close - k - 1);
            std::optional<std::size_t> found;
            for (std::size_t e = 0; e < at->size() && !found; ++e) {
                if (elementIdentity((*at)[e]) == identity) {
                    found = e;
                }
            }
            if (!found) {
                const std::optional<std::size_t> index = indexToken(identity);
                if (!index || *index >= at->size()) {
                    return std::nullopt;
                }
                found = index;
            }
            pointer = pointerAppend(pointer, *found);
            at = &(*at)[*found];
            k = close + 1;
            continue;
        }
        std::size_t end = k;
        while (end < stablePath.size() && stablePath[end] != '/' && stablePath[end] != '[') {
            ++end;
        }
        const std::string key(stablePath.substr(k, end - k));
        if (!at->is_object() || !at->contains(key)) {
            return std::nullopt;
        }
        pointer = pointerAppend(pointer, key);
        at = &(*at)[key];
        k = end;
    }
    return pointer;
}
} // namespace michelsonMorley
