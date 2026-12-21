#include "studio/readFields.hpp"

#include <charconv>
#include <cmath>
#include <limits>

namespace michelsonMorley {
std::string ReadProblem::text() const {
    return (path.empty() ? std::string("(document)") : path) + ": got " + received + ", expected " + expected;
}

namespace fields {
std::string escapePointer(std::string_view key) {
    std::string out;
    for (const char c : key) {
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

std::string shortText(const nlohmann::ordered_json& value) {
    if (value.is_object()) {
        return "{...}";
    }
    std::string s = value.dump();
    // Long arrays and strings are cut: a problem names the field, it does not repeat the document.
    constexpr std::size_t longest = 60;
    if (s.size() > longest) {
        s = s.substr(0, longest) + "...";
    }
    return s;
}

Reader::Reader(const nlohmann::ordered_json& object, std::string pointer, std::vector<ReadProblem>& problems)
    : json(object), at(std::move(pointer)), out(problems), isObject(object.is_object()) {
    if (!isObject) {
        out.push_back({at, shortText(object), "a JSON object"});
    }
}

std::string Reader::pointerOf(std::string_view key) const {
    return at + "/" + escapePointer(key);
}

bool Reader::has(std::string_view key) {
    return member(key) != nullptr;
}

const nlohmann::ordered_json* Reader::member(std::string_view key, bool required) {
    read.insert(std::string(key));
    if (isObject) {
        const auto it = json.find(std::string(key));
        if (it != json.end()) {
            return &*it;
        }
    }
    if (required && isObject) {
        out.push_back({pointerOf(key), "missing", "a value (required)"});
    }
    return nullptr;
}

void Reader::problem(std::string_view key, std::string received, std::string expected) {
    out.push_back({pointerOf(key), std::move(received), std::move(expected)});
}

double Reader::number(std::string_view key, double fallback, double minimum, double maximum, bool required) {
    const nlohmann::ordered_json* v = member(key, required);
    if (!v) {
        return fallback;
    }
    if (!v->is_number()) {
        problem(key, shortText(*v), "a number");
        return fallback;
    }
    const double d = v->get<double>();
    if (!std::isfinite(d) || d < minimum || d > maximum) {
        std::string range = "a number";
        if (minimum > -std::numeric_limits<double>::max()) {
            range += " from " + nlohmann::ordered_json(minimum).dump();
        }
        if (maximum < std::numeric_limits<double>::max()) {
            range += " to " + nlohmann::ordered_json(maximum).dump();
        }
        problem(key, shortText(*v), range);
        return fallback;
    }
    return d;
}

int Reader::integer(std::string_view key, int fallback, int minimum, int maximum, bool required) {
    const nlohmann::ordered_json* v = member(key, required);
    if (!v) {
        return fallback;
    }
    if (!v->is_number_integer()) {
        problem(key, shortText(*v), "a whole number");
        return fallback;
    }
    const auto i = v->get<std::int64_t>();
    if (i < minimum || i > maximum) {
        problem(key, shortText(*v),
                "a whole number from " + std::to_string(minimum) + " to " + std::to_string(maximum));
        return fallback;
    }
    return int(i);
}

std::uint32_t Reader::unsigned32(std::string_view key, std::uint32_t fallback, bool required) {
    const nlohmann::ordered_json* v = member(key, required);
    if (!v) {
        return fallback;
    }
    if (!v->is_number_integer() || v->get<std::int64_t>() < 0 ||
        v->get<std::uint64_t>() > std::numeric_limits<std::uint32_t>::max()) {
        problem(key, shortText(*v), "a whole number from 0 to 4294967295");
        return fallback;
    }
    return std::uint32_t(v->get<std::uint64_t>());
}

bool Reader::boolean(std::string_view key, bool fallback) {
    const nlohmann::ordered_json* v = member(key);
    if (!v) {
        return fallback;
    }
    if (!v->is_boolean()) {
        problem(key, shortText(*v), "true or false");
        return fallback;
    }
    return v->get<bool>();
}

std::string Reader::text(std::string_view key, std::string fallback, bool required) {
    const nlohmann::ordered_json* v = member(key, required);
    if (!v) {
        return fallback;
    }
    if (!v->is_string()) {
        problem(key, shortText(*v), "a text");
        return fallback;
    }
    return v->get<std::string>();
}

prkos::WorldPoint Reader::point(std::string_view key, prkos::WorldPoint fallback, bool required) {
    const nlohmann::ordered_json* v = member(key, required);
    if (!v) {
        return fallback;
    }
    if (!v->is_array() || v->size() != 2 || !(*v)[0].is_number() || !(*v)[1].is_number() ||
        !std::isfinite((*v)[0].get<double>()) || !std::isfinite((*v)[1].get<double>())) {
        problem(key, shortText(*v), "[x, y] in metres");
        return fallback;
    }
    return {(*v)[0].get<double>(), (*v)[1].get<double>()};
}

prkos::aether::Rgb Reader::colour(std::string_view key, prkos::aether::Rgb fallback) {
    const nlohmann::ordered_json* v = member(key);
    if (!v) {
        return fallback;
    }
    bool ok = v->is_array() && v->size() == 3;
    for (std::size_t k = 0; ok && k < 3; ++k) {
        ok = (*v)[k].is_number() && std::isfinite((*v)[k].get<double>()) && (*v)[k].get<double>() >= 0;
    }
    if (!ok) {
        problem(key, shortText(*v), "[r, g, b], linear, each 0 or more");
        return fallback;
    }
    return {(*v)[0].get<float>(), (*v)[1].get<float>(), (*v)[2].get<float>()};
}

nlohmann::ordered_json Reader::unknown() const {
    nlohmann::ordered_json kept = nlohmann::ordered_json::object();
    if (!isObject) {
        return kept;
    }
    for (auto it = json.begin(); it != json.end(); ++it) {
        if (read.find(it.key()) == read.end()) {
            kept[it.key()] = it.value();
        }
    }
    return kept;
}

std::vector<std::string> Reader::unknownPaths() const {
    std::vector<std::string> paths;
    if (!isObject) {
        return paths;
    }
    for (auto it = json.begin(); it != json.end(); ++it) {
        if (read.find(it.key()) == read.end()) {
            paths.push_back(pointerOf(it.key()));
        }
    }
    return paths;
}

void appendExtras(nlohmann::ordered_json& object, const nlohmann::ordered_json& extras) {
    if (!extras.is_object()) {
        return;
    }
    for (auto it = extras.begin(); it != extras.end(); ++it) {
        const auto there = object.find(it.key());
        if (there == object.end()) {
            object[it.key()] = it.value();
        } else if (there->is_object() && it.value().is_object()) {
            appendExtras(*there, it.value());
        }
    }
}

nlohmann::ordered_json pointJson(prkos::WorldPoint p) {
    return nlohmann::ordered_json::array({p.x, p.y});
}

double floatAsDouble(float value) {
    // The float's shortest decimal form, read as a double: 0.3f is written "0.3" rather than
    // "0.30000001192092896", and reads back as the same float.
    char text[32];
    const auto end = std::to_chars(text, text + sizeof text, value).ptr;
    double d = 0;
    std::from_chars(text, end, d);
    return d;
}

nlohmann::ordered_json colourJson(prkos::aether::Rgb c) {
    return nlohmann::ordered_json::array({floatAsDouble(c.r), floatAsDouble(c.g), floatAsDouble(c.b)});
}
} // namespace fields
} // namespace michelsonMorley
