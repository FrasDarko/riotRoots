#include "director/tuningFile.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>

namespace seedAndSprocket::director {
namespace {
/// A number a file may set, and what it may be.
struct Field {
    std::string_view layer, key;
    double* value;
    double least, most;
};
constexpr double shortest = .02, longest = 10; // seconds; a spring needs some

std::array<Field, 20> fieldsOf(ActiveGameplay::Tuning& t) {
    return {{{"speedWidth", "more", &t.speedWidth.more, 0, 1},
             {"speedWidth", "runFrom", &t.speedWidth.runFrom, 0, 100},
             {"speedWidth", "runFull", &t.speedWidth.runFull, 0, 100},
             {"speedWidth", "fallFrom", &t.speedWidth.fallFrom, 0, 100},
             {"speedWidth", "fallFull", &t.speedWidth.fallFull, 0, 100},
             {"speedWidth", "seconds", &t.speedWidth.seconds, shortest, longest},
             {"speedWidth", "wheelSeconds", &t.speedWidth.wheelSeconds, shortest, longest},
             {"ground", "hold", &t.ground.hold, 0, 1},
             {"ground", "fallSeconds", &t.ground.fallSeconds, 0, 2},
             {"ground", "fallReach", &t.ground.fallReach, 0, 1},
             {"ground", "seconds", &t.ground.seconds, shortest, longest},
             {"lookAhead", "share", &t.lookAhead.share, 0, .5},
             {"lookAhead", "fullSpeed", &t.lookAhead.fullSpeed, .1, 100},
             {"lookAhead", "seconds", &t.lookAhead.seconds, shortest, longest},
             {"lookAhead", "turnSeconds", &t.lookAhead.turnSeconds, shortest, longest},
             {"lookAhead", "followSeconds", &t.lookAhead.followSeconds, shortest, longest},
             {"raise", "feet", &t.raise.feet, 0, 1},
             {"keepInView", "side", &t.keepInView.side, 0, .5},
             {"keepInView", "above", &t.keepInView.above, 0, .5},
             {"keepInView", "below", &t.keepInView.below, 0, .5}}};
}
[[noreturn]] void wrong(std::string_view origin, const std::string& what) {
    throw std::runtime_error(std::string(origin) + ": " + what);
}
} // namespace

ActiveGameplay::Tuning tuningFromJson(std::string_view text, std::string_view origin) {
    const auto json = nlohmann::json::parse(text, nullptr, false);
    if (!json.is_object()) {
        wrong(origin, "no JSON object");
    }
    ActiveGameplay::Tuning tuning;
    const auto fields = fieldsOf(tuning);
    for (const auto& [layer, values] : json.items()) {
        if (!values.is_object()) {
            wrong(origin, "\"" + layer + "\" is no object");
        }
        for (const auto& [key, value] : values.items()) {
            const std::string name = "\"" + layer + "." + key + "\"";
            const auto field = std::ranges::find_if(
                fields, [&](const Field& f) { return f.layer == layer && f.key == key; });
            if (field == fields.end()) {
                wrong(origin, name + " is unknown");
            }
            if (!value.is_number() || value.get<double>() < field->least ||
                value.get<double>() > field->most) {
                std::ostringstream range;
                range << name << " is no number from " << field->least << " to " << field->most;
                wrong(origin, range.str());
            }
            *field->value = value.get<double>();
        }
    }
    if (tuning.speedWidth.runFull <= tuning.speedWidth.runFrom ||
        tuning.speedWidth.fallFull <= tuning.speedWidth.fallFrom) {
        wrong(origin, "\"speedWidth\" is whole at a higher speed than it begins at");
    }
    return tuning;
}

ActiveGameplay::Tuning loadTuning(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    if (!in) {
        throw std::runtime_error(path.string() + " cannot be read");
    }
    return tuningFromJson(text.str(), path.filename().string());
}
} // namespace seedAndSprocket::director
