#include "prkos/motion/layers/animation.hpp"

#include <nlohmann/json.hpp>

#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>

namespace prkos::layers {
namespace {
using Json = nlohmann::ordered_json;
constexpr std::string_view formatName = "prkos.layered-animation";

/// Reads a file's parts and says which one is wrong.
class Reader {
public:
    explicit Reader(std::string_view origin) : origin_(origin) {}
    [[noreturn]] void fail(const std::string& what) const {
        throw std::runtime_error(origin_ + ": " + what);
    }
    void number(const Json& value, const std::string& at, double& to) const {
        if (!value.is_number()) {
            fail(at + ": a number is expected");
        }
        to = value.get<double>();
    }
    void truth(const Json& value, const std::string& at, bool& to) const {
        if (!value.is_boolean()) {
            fail(at + ": true or false is expected");
        }
        to = value.get<bool>();
    }
    /// Every name and value of an object.
    template <typename Each> void each(const Json& object, const std::string& at, const Each& one) const {
        if (!object.is_object()) {
            fail(at + ": names and values are expected");
        }
        for (const auto& [key, value] : object.items()) {
            one(key, value, at + "." + key);
        }
    }

private:
    std::string origin_;
};

Json layersToJson(const LayerSettings& layers) {
    Json out = Json::object();
    const LayerSetting plain;
    for (std::size_t i = 0; i < layerCount; ++i) {
        const Layer layer = static_cast<Layer>(i);
        const LayerSetting& s = layers[layer];
        if (s == plain) {
            continue;
        }
        Json& one = out[std::string(nameOf(layer))] = Json::object();
        if (s.mute) {
            one["mute"] = true;
        }
        if (s.solo) {
            one["solo"] = true;
        }
        if (s.weight != plain.weight) {
            one["weight"] = s.weight;
        }
    }
    return out;
}

void layersFrom(const Reader& read, const Json& value, LayerSettings& layers) {
    read.each(value, "layers", [&](const std::string& key, const Json& one, const std::string& at) {
        const auto layer = layerNamed(key);
        if (!layer) {
            read.fail(at + ": no layer has this name");
        }
        read.each(one, at, [&](const std::string& what, const Json& v, const std::string& where) {
            LayerSetting& s = layers[*layer];
            if (what == "mute") {
                read.truth(v, where, s.mute);
            } else if (what == "solo") {
                read.truth(v, where, s.solo);
            } else if (what == "weight") {
                read.number(v, where, s.weight);
            } else {
                read.fail(where + " is not known");
            }
        });
    });
}

/// A number's place in the file, as errors name it.
std::string pathOf(const Number& n) {
    std::string path(n.section);
    for (const std::string_view part : {n.group, n.key}) {
        if (!part.empty()) {
            path += '.';
            path += part;
        }
    }
    return path;
}
} // namespace

std::string toJson(const Animation& animation) {
    Json doc;
    doc["format"] = formatName;
    doc["version"] = animationFileVersion;
    if (Json layers = layersToJson(animation.layers); !layers.empty()) {
        doc["layers"] = std::move(layers);
    }
    Animation own = animation, plain;
    const std::vector<Number> numbers = numbersOf(own), builtIn = numbersOf(plain);
    for (std::size_t i = 0; i < numbers.size(); ++i) {
        const Number& n = numbers[i];
        if (*n.value != *builtIn[i].value) {
            Json& section = doc[std::string(n.section)];
            (n.group.empty() ? section : section[std::string(n.group)])[std::string(n.key)] = *n.value;
        }
    }
    return doc.dump(2) + "\n";
}

Animation animationFromJson(std::string_view text, std::string_view origin) {
    const Reader read(origin);
    Json doc;
    try {
        doc = Json::parse(text);
    } catch (const Json::parse_error& error) {
        read.fail(error.what());
    }
    if (!doc.is_object() || !doc.contains("format") || doc["format"] != formatName) {
        read.fail("this is no file of a layered animation");
    }
    if (!doc.contains("version") || !doc["version"].is_number_integer() || doc["version"] < 1) {
        read.fail("version: a whole number is expected");
    }
    if (doc["version"] > animationFileVersion) {
        read.fail("it is of a later version than this build knows");
    }
    Animation animation;
    std::map<std::string, double*> numbers;
    std::set<std::string_view> sections;
    for (const Number& n : numbersOf(animation)) {
        numbers[pathOf(n)] = n.value;
        sections.insert(n.section);
    }
    const auto number = [&](const Json& value, const std::string& at) {
        const auto found = numbers.find(at);
        if (found == numbers.end()) {
            read.fail(at + " is not known");
        }
        read.number(value, at, *found->second);
    };
    for (const auto& [key, value] : doc.items()) {
        if (key == "layers") {
            layersFrom(read, value, animation.layers);
        } else if (key != "format" && key != "version") {
            if (!sections.contains(key)) {
                read.fail(key + " is not known");
            }
            read.each(value, key, [&](const std::string&, const Json& one, const std::string& at) {
                if (!one.is_object()) {
                    number(one, at);
                    return;
                }
                read.each(one, at, [&](const std::string&, const Json& v, const std::string& where) {
                    number(v, where);
                });
            });
        }
    }
    return animation;
}

void save(const Animation& animation, const std::filesystem::path& path) {
    std::filesystem::path part = path;
    part += ".part";
    {
        std::ofstream file(part, std::ios::binary);
        file << toJson(animation);
        if (!file.flush()) {
            throw std::runtime_error(part.string() + ": cannot be written");
        }
    }
    std::error_code error;
    std::filesystem::rename(part, path, error);
    if (error) {
        throw std::runtime_error(path.string() + ": cannot be written: " + error.message());
    }
}

Animation load(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        throw std::runtime_error(path.string() + ": cannot be read");
    }
    std::ostringstream text;
    text << file.rdbuf();
    return animationFromJson(text.str(), path.string());
}
} // namespace prkos::layers
