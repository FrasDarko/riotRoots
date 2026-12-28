#include "prkos/settings/settings.hpp"

#include <nlohmann/json.hpp>

#include <map>
#include <sstream>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>

namespace prkos::settings {
namespace {
using Json = nlohmann::ordered_json;

/// Finds a file's values among the fields and says what is wrong.
class Reader {
public:
    Reader(std::span<const Field> fields, std::string_view origin) : origin_(origin) {
        for (const Field& field : fields) {
            fields_[field.path] = &field;
        }
    }
    [[noreturn]] void fail(const std::string& what) const {
        throw std::runtime_error(origin_ + ": " + what);
    }
    /// All of an object, whose own place is `at`; `head`: its format and version are no values.
    void object(const Json& json, const std::string& at, bool head = false) {
        for (auto it = json.begin(); it != json.end(); ++it) {
            const std::string& key = it.key();
            const Json& value = *it;
            if (head && (key == "format" || key == "version")) {
                continue;
            }
            const std::string place = at.empty() ? key : at + "." + key;
            if (const auto found = fields_.find(place); found != fields_.end()) {
                take(*found->second, value);
            } else if (value.is_object() && isPart(place)) {
                object(value, place);
            } else {
                fail(place + (isPart(place) ? ": names and values are expected" : " is not known"));
            }
        }
    }
    /// The whole file is right: its values are the fields' now.
    void done() const {
        for (const auto& [field, value] : taken_) {
            std::visit([&]<typename T>(T* to) { *to = value->get<T>(); }, field->value);
        }
    }

private:
    bool isPart(const std::string& place) const {
        const auto next = fields_.lower_bound(place + ".");
        return next != fields_.end() && next->first.starts_with(place + ".");
    }
    void take(const Field& field, const Json& value) {
        std::visit(
            [&]<typename T>(T*) {
                if constexpr (std::is_same_v<T, bool>) {
                    if (!value.is_boolean()) {
                        fail(field.path + ": true or false is expected");
                    }
                } else {
                    if (std::is_same_v<T, int> ? !value.is_number_integer() : !value.is_number()) {
                        fail(field.path + ": a " + (std::is_same_v<T, int> ? "whole " : "") +
                             "number is expected");
                    }
                    if (const double number = value.get<double>();
                        number < field.least || number > field.most) {
                        std::ostringstream range;
                        range << field.path << ": a number from " << field.least << " to " << field.most
                              << " is expected";
                        fail(range.str());
                    }
                }
            },
            field.value);
        taken_.emplace_back(&field, &value);
    }
    std::string origin_;
    std::map<std::string, const Field*> fields_;
    std::vector<std::pair<const Field*, const Json*>> taken_;
};
} // namespace

void read(std::span<const Field> fields, std::string_view text, std::string_view origin, Format format) {
    Reader reader(fields, origin);
    Json doc;
    try {
        doc = Json::parse(text);
    } catch (const Json::parse_error& error) {
        reader.fail(error.what());
    }
    if (!doc.is_object()) {
        reader.fail("names and values are expected");
    }
    const bool head = !format.name.empty();
    if (head) {
        if (!doc.contains("format") || doc["format"] != format.name) {
            reader.fail("this is no file of the format " + std::string(format.name));
        }
        if (!doc.contains("version") || !doc["version"].is_number_integer() || doc["version"] < 1) {
            reader.fail("version: a whole number is expected");
        }
        if (doc["version"] > format.version) {
            reader.fail("it is of a later version than this build knows");
        }
    }
    reader.object(doc, "", head);
    reader.done();
}

std::string write(std::span<const Field> fields, std::span<const Field> plain, Format format) {
    Json doc = Json::object();
    if (!format.name.empty()) {
        doc["format"] = format.name;
        doc["version"] = format.version;
    }
    for (std::size_t i = 0; i < fields.size(); ++i) {
        std::visit(
            [&]<typename T>(const T* value) {
                if (*value == *std::get<T*>(plain[i].value)) {
                    return;
                }
                Json* at = &doc;
                std::istringstream parts(fields[i].path);
                for (std::string part; std::getline(parts, part, '.');) {
                    at = &(*at)[part];
                }
                *at = *value;
            },
            fields[i].value);
    }
    return doc.dump(2) + "\n";
}

void assign(std::span<const Field> to, std::span<const Field> from) {
    for (std::size_t i = 0; i < to.size(); ++i) {
        std::visit([&]<typename T>(T* value) { *value = *std::get<T*>(from[i].value); }, to[i].value);
    }
}

} // namespace prkos::settings
