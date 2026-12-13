#include "riot/procgen/terrain/jsFormat.hpp"

#include <charconv>
#include <cmath>
#include <cstdio>

namespace riot::terrain {
void appendJsNumber(std::string& out, double value) {
    if (!std::isfinite(value)) {
        out += "null"; // JSON.stringify(NaN) and JSON.stringify(Infinity)
        return;
    }
    if (value == 0) {
        out += '0'; // also for -0
        return;
    }
    if (value < 0) {
        out += '-';
        value = -value;
    }
    // Shortest digits that round-trip, as "d.ddde[+-]xx".
    char buffer[40];
    const auto end = std::to_chars(buffer, buffer + sizeof buffer, value, std::chars_format::scientific).ptr;
    std::string digits;
    const char* p = buffer;
    for (; p != end && *p != 'e'; ++p) {
        if (*p != '.') {
            digits += *p;
        }
    }
    int exponent = 0;
    std::from_chars(p + 1 + (p[1] == '+' ? 1 : 0), end, exponent);
    const int k = static_cast<int>(digits.size()); // number of significant digits
    const int n = exponent + 1;                    // position of the decimal point
    // ECMAScript Number::toString, steps 6 to 10.
    if (k <= n && n <= 21) {
        out += digits;
        out.append(static_cast<size_t>(n - k), '0');
    } else if (0 < n && n <= 21) {
        out.append(digits, 0, static_cast<size_t>(n));
        out += '.';
        out.append(digits, static_cast<size_t>(n), std::string::npos);
    } else if (-6 < n && n <= 0) {
        out += "0.";
        out.append(static_cast<size_t>(-n), '0');
        out += digits;
    } else {
        out += digits[0];
        if (k > 1) {
            out += '.';
            out.append(digits, 1, std::string::npos);
        }
        out += 'e';
        out += (n - 1 < 0) ? '-' : '+';
        out += std::to_string(std::abs(n - 1));
    }
}
std::string jsNumber(double value) {
    std::string out;
    appendJsNumber(out, value);
    return out;
}
std::string fnv1aHex(std::string_view text) {
    std::uint32_t hash = 2166136261u;
    for (const char c : text) {
        hash ^= static_cast<unsigned char>(c);
        hash *= 16777619u;
    }
    char buffer[9];
    std::snprintf(buffer, sizeof buffer, "%08x", static_cast<unsigned>(hash));
    return buffer;
}

void JsonWriter::separate() {
    if (afterKey) {
        afterKey = false;
        return;
    }
    if (!first.empty()) {
        if (!first.back()) {
            out += ',';
        }
        first.back() = false;
    }
}
JsonWriter& JsonWriter::beginObject() {
    separate();
    out += '{';
    first.push_back(true);
    return *this;
}
JsonWriter& JsonWriter::endObject() {
    out += '}';
    first.pop_back();
    return *this;
}
JsonWriter& JsonWriter::beginArray() {
    separate();
    out += '[';
    first.push_back(true);
    return *this;
}
JsonWriter& JsonWriter::endArray() {
    out += ']';
    first.pop_back();
    return *this;
}
namespace {
// A string as JSON.stringify quotes it: `"` and `\` escaped, control characters as \n, \t, ... or \u00xx.
void appendJsString(std::string& out, std::string_view value) {
    out += '"';
    for (const char c : value) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (c == '"' || c == '\\') {
            out += '\\';
            out += c;
        } else if (u >= 0x20) {
            out += c;
        } else if (c == '\b') {
            out += "\\b";
        } else if (c == '\t') {
            out += "\\t";
        } else if (c == '\n') {
            out += "\\n";
        } else if (c == '\f') {
            out += "\\f";
        } else if (c == '\r') {
            out += "\\r";
        } else {
            char buffer[7];
            std::snprintf(buffer, sizeof buffer, "\\u%04x", static_cast<unsigned>(u));
            out += buffer;
        }
    }
    out += '"';
}
} // namespace
JsonWriter& JsonWriter::key(std::string_view name) {
    separate();
    appendJsString(out, name);
    out += ':';
    afterKey = true;
    return *this;
}
JsonWriter& JsonWriter::number(double value) {
    separate();
    appendJsNumber(out, value);
    return *this;
}
JsonWriter& JsonWriter::boolean(bool value) {
    separate();
    out += value ? "true" : "false";
    return *this;
}
JsonWriter& JsonWriter::string(std::string_view value) {
    separate();
    appendJsString(out, value);
    return *this;
}
JsonWriter& JsonWriter::null() {
    separate();
    out += "null";
    return *this;
}
JsonWriter& JsonWriter::numbers(const std::vector<double>& values) {
    beginArray();
    for (const double value : values) {
        number(value);
    }
    return endArray();
}
JsonWriter& JsonWriter::raw(std::string_view json) {
    separate();
    out += json;
    return *this;
}
} // namespace riot::terrain
