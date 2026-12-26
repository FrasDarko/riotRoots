#include "play/tuningFile.hpp"

#include <nlohmann/json.hpp>

#include <array>
#include <cmath>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <utility>
#include <variant>
#include <vector>

namespace seedAndSprocket::play {
namespace {
using Json = nlohmann::ordered_json;
constexpr std::string_view formatName = "seed-and-sprocket.play-tuning";

namespace pl = prkos::platformer;

/// One number or switch of a tuning.
struct Field {
    std::string_view section, key;
    std::variant<double*, int*, bool*> value;
};

/// A tuning with the numbers its movement's curves are built from laid open.
struct Opened {
    SessionTuning tuning;
    pl::SpeedProfiles speed;
    pl::JumpProfiles jump;
    pl::ClimbRhythmParams climb;

    explicit Opened(const SessionTuning& of)
        : tuning(of), speed(of.batter.model.speedCurves.profiles()),
          jump(of.batter.model.jumpCurves.profiles()), climb(of.batter.model.climbRhythm.params()) {}
    /// @return The tuning, its curves built anew from the numbers.
    SessionTuning closed() && {
        tuning.batter.model.speedCurves = pl::SpeedCurves(speed);
        tuning.batter.model.jumpCurves = pl::JumpCurves(jump);
        tuning.batter.model.climbRhythm = pl::ClimbRhythm(climb);
        return std::move(tuning);
    }
};

/// Every field a file may name, always in the same order.
std::vector<Field> fieldsOf(Opened& opened) {
    SessionTuning& tuning = opened.tuning;
    std::vector<Field> fields;
    const auto add = [&]<typename T>(std::string_view section, T& part, std::span<const Slider<T>> sliders,
                                     std::span<const Toggle<T>> toggles = {}) {
        for (const Slider<T>& s : sliders) {
            if (s.member) {
                fields.push_back({section, s.key, &(part.*s.member)});
            } else {
                fields.push_back({section, s.key, &(part.*s.whole)});
            }
        }
        for (const Toggle<T>& t : toggles) {
            fields.push_back({section, t.key, &(part.*t.member)});
        }
    };
    for (const auto& s : prkos::platformer::paramSliders()) {
        fields.push_back({"movement", s.key, &(tuning.batter.model.params.*s.member)});
    }
    const auto shape = [&](std::string_view section, const std::array<std::string_view, 4>& keys,
                           prkos::math::UnitCurveHandles& handles) {
        for (std::size_t i = 0; i < keys.size(); ++i) {
            fields.push_back({section, keys[i], &handles[i]});
        }
    };
    constexpr std::array<std::string_view, 4> rise{"riseX1", "riseY1", "riseX2", "riseY2"},
        stop{"stopX1", "stopY1", "stopX2", "stopY2"}, fall{"fallX1", "fallY1", "fallX2", "fallY2"};
    for (const auto& [section, gait] :
         {std::pair{"runCurve", &opened.speed.run}, std::pair{"walkCurve", &opened.speed.walk}}) {
        fields.push_back({section, "riseSeconds", &gait->riseSeconds});
        fields.push_back({section, "stopSeconds", &gait->stopSeconds});
        shape(section, rise, gait->rise);
        shape(section, stop, gait->stop);
    }
    for (const auto& [section, jump] :
         {std::pair{"jumpCurve", &opened.jump.jump}, std::pair{"doubleJumpCurve", &opened.jump.doubleJump}}) {
        fields.push_back({section, "heightStatures", &jump->heightStatures});
        fields.push_back({section, "riseSeconds", &jump->riseSeconds});
        fields.push_back({section, "fallSeconds", &jump->fallSeconds});
        shape(section, rise, jump->rise);
        shape(section, fall, jump->fall);
    }
    fields.push_back({"jumpCurve", "statureMetres", &opened.jump.statureMetres});
    for (const auto& [key, value] :
         {std::pair{"cycleSeconds", &opened.climb.cycleSeconds}, std::pair{"duty", &opened.climb.duty},
          std::pair{"pushPhase", &opened.climb.pushPhase},
          std::pair{"betweenShare", &opened.climb.betweenShare},
          std::pair{"sharpness", &opened.climb.sharpness},
          std::pair{"steadySpeed", &opened.climb.steadySpeed}}) {
        fields.push_back({"climbRhythm", key, value});
    }
    fields.push_back({"animation", "layered", &tuning.batter.layered});
    add("swing", tuning.batter.swingSettings, swingSettingsSliders());
    add("flight", tuning.flight, flightSliders(), flightToggles());
    add("division", tuning.division, divisionSliders());
    add("timing", tuning.timing, timingSliders(), timingToggles());
    add("meet", tuning.meet, meetSliders());
    add("shot", tuning.shot, shotSliders());
    add("throw", tuning.throwing, throwSliders());
    add("crawler", tuning.crawler, crawlerSliders());
    return fields;
}

/// The build's own numbers, in the order of `fieldsOf`.
const std::vector<Field>& defaults() {
    static Opened build{SessionTuning{}};
    static const std::vector<Field> fields = fieldsOf(build);
    return fields;
}
} // namespace

std::string toJson(const SessionTuning& tuning) {
    Opened copy(tuning);
    const std::vector<Field> fields = fieldsOf(copy);
    Json doc;
    doc["format"] = formatName;
    doc["version"] = tuningFileVersion;
    for (std::size_t i = 0; i < fields.size(); ++i) {
        std::visit(
            [&]<typename T>(T* value) {
                if (*value != *std::get<T*>(defaults()[i].value)) {
                    doc[std::string(fields[i].section)][std::string(fields[i].key)] = *value;
                }
            },
            fields[i].value);
    }
    return doc.dump(2) + "\n";
}

void tuningFromJson(SessionTuning& tuning, std::string_view text, std::string_view origin) {
    const auto fail = [&](const std::string& what) {
        throw std::runtime_error(std::string(origin) + ": " + what);
    };
    Json doc;
    try {
        doc = Json::parse(text);
    } catch (const Json::parse_error& error) {
        fail(error.what());
    }
    if (!doc.is_object() || !doc.contains("format") || doc["format"] != formatName) {
        fail("this is no file of play tunings");
    }
    if (!doc.contains("version") || !doc["version"].is_number_integer() || doc["version"] < 1) {
        fail("version: a whole number is expected");
    }
    if (doc["version"] > tuningFileVersion) {
        fail("it is of a later version than this build knows");
    }
    Opened next(tuning);
    const std::vector<Field> fields = fieldsOf(next);
    std::size_t used = 0;
    for (std::size_t i = 0; i < fields.size(); ++i) {
        const std::string section(fields[i].section), key(fields[i].key);
        const bool listed = doc.contains(section) && doc[section].is_object() && doc[section].contains(key);
        used += listed;
        std::visit(
            [&]<typename T>(T* value) {
                if (!listed) {
                    *value = *std::get<T*>(defaults()[i].value);
                    return;
                }
                const Json& given = doc[section][key];
                const bool fits = std::is_same_v<T, bool>  ? given.is_boolean()
                                  : std::is_same_v<T, int> ? given.is_number_integer()
                                                           : given.is_number();
                if (!fits) {
                    fail(section + "." + key + ": " +
                         (std::is_same_v<T, bool>  ? "true or false"
                          : std::is_same_v<T, int> ? "a whole number"
                                                   : "a number") +
                         " is expected");
                }
                *value = given.get<T>();
            },
            fields[i].value);
    }
    // A key that is not known would be left out without a word: say which it is.
    std::size_t given = 0;
    for (const auto& [section, content] : doc.items()) {
        if (section == "format" || section == "version") {
            continue;
        }
        if (!content.is_object()) {
            fail(section + ": a list of names and numbers is expected");
        }
        for (const auto& [key, value] : content.items()) {
            const auto known = [&](const Field& f) { return f.section == section && f.key == key; };
            if (std::ranges::none_of(fields, known)) {
                fail(section + "." + key + " is not known");
            }
            ++given;
        }
    }
    if (given != used) {
        fail("a name is given twice");
    }
    tuning = std::move(next).closed();
}

void saveTuning(const SessionTuning& tuning, const std::filesystem::path& path) {
    std::filesystem::path part = path;
    part += ".part";
    {
        std::ofstream file(part, std::ios::binary);
        file << toJson(tuning);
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

void loadTuning(SessionTuning& tuning, const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        throw std::runtime_error(path.string() + ": cannot be read");
    }
    std::ostringstream text;
    text << file.rdbuf();
    tuningFromJson(tuning, text.str(), path.string());
}
} // namespace seedAndSprocket::play
