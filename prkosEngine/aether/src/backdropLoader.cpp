// Reading a backdrop from JSON, field by field, as loader.cpp reads effects: every problem names its field,
// and an unknown field is one too. The format is described for authors in BACKDROPS.md; keep the two
// together.
#include "prkos/aether/backdrop.hpp"

#include <nlohmann/json.hpp>

#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <set>

namespace prkos::aether {
namespace {
using Json = nlohmann::json;
constexpr const char* backdropSchema = "prkos.aether.backdrop/1";
constexpr double anyNumber = 1e6;

std::string number(double value) {
    char text[32];
    std::snprintf(text, sizeof text, "%g", value);
    return text;
}

/// One JSON object being read. What it was not asked for by the end is a problem.
class Reader {
public:
    Reader(std::vector<Problem>& problems, const std::string& name, const Json& json, std::string path)
        : problems_(problems), name_(name), json_(json), path_(std::move(path)) {
        if (!json_.is_object()) {
            fail("", json_, "an object");
        }
    }
    const Json* find(const char* key) {
        known_.insert(key);
        const auto found = json_.is_object() ? json_.find(key) : json_.end();
        return json_.is_object() && found != json_.end() ? &*found : nullptr;
    }
    void fail(const std::string& key, const Json& received, const std::string& expected) {
        std::string text = received.dump();
        problems_.push_back({name_, key.empty() ? path_ : path_ + "/" + key,
                             text.size() > 60 ? text.substr(0, 57) + "..." : text, expected});
    }
    double value(const char* key, const Json& json, double usual, double least, double most) {
        if (json.is_number() && json.get<double>() >= least && json.get<double>() <= most) {
            return json.get<double>();
        }
        fail(key, json, "a number from " + number(least) + " to " + number(most));
        return usual;
    }
    void read(const char* key, double& into, double least, double most) {
        if (const Json* json = find(key)) {
            into = value(key, *json, into, least, most);
        }
    }
    Rgb value(const char* key, const Json& json, Rgb usual) {
        const std::string text = json.is_string() ? json.get<std::string>() : "";
        if (text.size() != 7 || text[0] != '#' ||
            text.find_first_not_of("0123456789abcdefABCDEF", 1) != text.npos) {
            fail(key, json, "a colour \"#rrggbb\"");
            return usual;
        }
        const unsigned long c = std::stoul(text.substr(1), nullptr, 16);
        return {float(c >> 16) / 255, float(c >> 8 & 255U) / 255, float(c & 255U) / 255};
    }
    /// One value for every hour, or {"day": ..., "twilight": ..., "night": ...} with all three.
    template <class T, class Read> void byHour(const char* key, ByHour<T>& into, Read one) {
        const Json* json = find(key);
        if (!json) {
            return;
        }
        if (!json->is_object()) {
            into.day = into.twilight = into.night = one(key, *json, into.day);
            return;
        }
        Reader hours(problems_, name_, *json, path_ + "/" + key);
        const auto hour = [&](const char* name, T& value) {
            if (const Json* found = hours.find(name)) {
                value = one((std::string(key) + "/" + name).c_str(), *found, value);
            } else {
                hours.fail(name, nullptr, "a value: day, twilight and night are given together");
            }
        };
        hour("day", into.day);
        hour("twilight", into.twilight);
        hour("night", into.night);
        hours.finish();
    }
    void read(const char* key, ByHour<double>& into, double least, double most) {
        byHour(key, into, [&](const char* at, const Json& json, double usual) {
            return value(at, json, usual, least, most);
        });
    }
    void read(const char* key, ByHour<Rgb>& into) {
        byHour(key, into,
               [&](const char* at, const Json& json, Rgb usual) { return value(at, json, usual); });
    }
    /// Two numbers, [across, down].
    void read(const char* key, double& first, double& second, double least, double most) {
        if (const Json* json = find(key)) {
            if (json->is_array() && json->size() == 2) {
                first = value(key, (*json)[0], first, least, most);
                second = value(key, (*json)[1], second, least, most);
            } else {
                fail(key, *json, "two numbers in brackets");
            }
        }
    }
    void finish() {
        if (!json_.is_object()) {
            return;
        }
        for (auto it = json_.begin(); it != json_.end(); ++it) {
            if (!known_.contains(it.key())) {
                std::string list;
                for (const std::string& name : known_) {
                    list += (list.empty() ? "" : ", ") + name;
                }
                fail(it.key(), it.value(), "no such field; known: " + list);
            }
        }
    }

private:
    std::vector<Problem>& problems_;
    const std::string& name_;
    const Json& json_;
    std::string path_;
    std::set<std::string> known_;
};

/// {"kind": ..., "seed": ..., "size": [w, h], and the kind's own numbers}
backdrops::Recipe readPicture(Reader& layer, const Json& json) {
    backdrops::Recipe recipe;
    bool readable = json.is_object();
    for (auto it = json.begin(); readable && it != json.end(); ++it) {
        const auto whole = [](const Json& value) { return value.is_number_unsigned() && value < 1000000000; };
        if (it.key() == "kind" && it->is_string()) {
            recipe.kind = it->get<std::string>();
        } else if (it.key() == "seed" && whole(*it)) {
            recipe.seed = it->get<std::uint32_t>();
        } else if (it.key() == "size" && it->is_array() && it->size() == 2 && whole((*it)[0]) &&
                   whole((*it)[1])) {
            recipe.width = (*it)[0].get<int>();
            recipe.height = (*it)[1].get<int>();
        } else if (it->is_number() && it.key() != "seed") {
            recipe.numbers[it.key()] = it->get<double>();
        } else {
            layer.fail("picture/" + it.key(), *it,
                       "\"kind\": a name, \"seed\": a whole number, \"size\": [w, h] or a number");
            return recipe;
        }
    }
    if (const std::string wrong = readable ? backdrops::problem(recipe) : "not an object"; !wrong.empty()) {
        layer.fail("picture", json, "a picture that can be painted (" + wrong + ")");
    }
    return recipe;
}
} // namespace

BackdropFile parseBackdrop(std::string_view text, const std::string& name) {
    BackdropFile file;
    const Json json = Json::parse(text, nullptr, false, true); // (comments are allowed)
    if (json.is_discarded()) {
        file.problems.push_back({name, "", "text that is not JSON", "a backdrop"});
        return file;
    }
    BackdropDefinition backdrop;
    Reader root(file.problems, name, json, "");
    if (const Json* schema = root.find("schema"); !schema || *schema != backdropSchema) {
        root.fail("schema", schema ? *schema : Json(nullptr), "\"" + std::string(backdropSchema) + "\"");
    }
    root.read("speed", backdrop.speed, 0, 10);
    root.read("viewHeight", backdrop.viewHeightM, 1, 1000);
    root.read("horizon", backdrop.horizon, .1, .95);
    root.read("verticalLimit", backdrop.verticalLimit, 0, 1);
    if (const Json* sky = root.find("sky")) {
        Reader reader(file.problems, name, *sky, "/sky");
        reader.read("zenith", backdrop.zenith);
        reader.read("middle", backdrop.middle);
        reader.read("horizon", backdrop.low);
        reader.read("ground", backdrop.ground);
        reader.read("air", backdrop.air);
        reader.finish();
    }
    const Json* layers = root.find("layers");
    if (layers && (!layers->is_array() || layers->size() > mostBackdropLayers)) {
        root.fail("layers", *layers, "a list of at most " + std::to_string(mostBackdropLayers) + " layers");
        layers = nullptr;
    }
    std::set<std::string> ids;
    for (std::size_t i = 0; layers && i < layers->size(); ++i) {
        Reader reader(file.problems, name, (*layers)[i], "/layers/" + std::to_string(i));
        BackdropLayer layer;
        const Json* id = reader.find("id");
        layer.id = id && id->is_string() ? id->get<std::string>() : "";
        if (layer.id.empty() || !ids.insert(layer.id).second) {
            reader.fail("id", id ? *id : Json(nullptr), "a name no other layer has");
        }
        const Json* picture = reader.find("picture");
        layer.sun = picture && *picture == "sun";
        if (!picture) {
            reader.fail("picture", nullptr, "a recipe, or \"sun\"");
        } else if (!layer.sun) {
            layer.picture = readPicture(reader, *picture);
        }
        reader.read("parallax", layer.parallax, layer.parallaxY, -2, 2);
        reader.read("drift", layer.drift, -10, 10);
        reader.read("height", layer.height, .001, 100);
        reader.read("at", layer.x, layer.y, -anyNumber, anyNumber);
        reader.read("opacity", layer.opacity, 0, 4);
        reader.read("colour", layer.colour);
        reader.read("lit", layer.lit);
        reader.read("haze", layer.haze, 0, 1);
        reader.read("mist", layer.mist, 0, 1);
        reader.read("snow", layer.snow, 0, 1);
        reader.read("twinkle", layer.twinkle, 0, 1);
        reader.read("glow", layer.glow, 0, 10);
        reader.finish();
        backdrop.layers.push_back(std::move(layer));
    }
    root.finish();
    if (file.problems.empty()) {
        file.backdrop = std::move(backdrop);
    }
    return file;
}
} // namespace prkos::aether
