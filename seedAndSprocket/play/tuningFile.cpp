#include "play/tuningFile.hpp"

#include "prkos/settings/settings.hpp"

#include <array>
#include <string>
#include <utility>
#include <vector>

namespace seedAndSprocket::play {
namespace {
using prkos::settings::Field;
constexpr prkos::settings::Format format{"seed-and-sprocket.play-tuning", tuningFileVersion};

namespace pl = prkos::platformer;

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
    const auto field = [&](std::string_view section, std::string_view key, auto* value) {
        fields.push_back({std::string(section).append(".").append(key), value});
    };
    const auto add = [&]<typename T>(std::string_view section, T& part, std::span<const Slider<T>> sliders,
                                     std::span<const Toggle<T>> toggles = {}) {
        for (const Slider<T>& s : sliders) {
            if (s.member) {
                field(section, s.key, &(part.*s.member));
            } else {
                field(section, s.key, &(part.*s.whole));
            }
        }
        for (const Toggle<T>& t : toggles) {
            field(section, t.key, &(part.*t.member));
        }
    };
    for (const auto& s : prkos::platformer::paramSliders()) {
        field("movement", s.key, &(tuning.batter.model.params.*s.member));
    }
    const auto shape = [&](std::string_view section, const std::array<std::string_view, 4>& keys,
                           prkos::math::UnitCurveHandles& handles) {
        for (std::size_t i = 0; i < keys.size(); ++i) {
            field(section, keys[i], &handles[i]);
        }
    };
    constexpr std::array<std::string_view, 4> rise{"riseX1", "riseY1", "riseX2", "riseY2"},
        stop{"stopX1", "stopY1", "stopX2", "stopY2"}, fall{"fallX1", "fallY1", "fallX2", "fallY2"};
    for (const auto& [section, gait] :
         {std::pair{"runCurve", &opened.speed.run}, std::pair{"walkCurve", &opened.speed.walk}}) {
        field(section, "riseSeconds", &gait->riseSeconds);
        field(section, "stopSeconds", &gait->stopSeconds);
        shape(section, rise, gait->rise);
        shape(section, stop, gait->stop);
    }
    for (const auto& [section, jump] :
         {std::pair{"jumpCurve", &opened.jump.jump}, std::pair{"doubleJumpCurve", &opened.jump.doubleJump}}) {
        field(section, "heightStatures", &jump->heightStatures);
        field(section, "riseSeconds", &jump->riseSeconds);
        field(section, "fallSeconds", &jump->fallSeconds);
        shape(section, rise, jump->rise);
        shape(section, fall, jump->fall);
    }
    field("jumpCurve", "statureMetres", &opened.jump.statureMetres);
    for (const auto& [key, value] :
         {std::pair{"cycleSeconds", &opened.climb.cycleSeconds}, std::pair{"duty", &opened.climb.duty},
          std::pair{"pushPhase", &opened.climb.pushPhase},
          std::pair{"betweenShare", &opened.climb.betweenShare},
          std::pair{"sharpness", &opened.climb.sharpness},
          std::pair{"steadySpeed", &opened.climb.steadySpeed}}) {
        field("climbRhythm", key, value);
    }
    field("animation", "layered", &tuning.batter.layered);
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
    return prkos::settings::write(fieldsOf(copy), defaults(), format);
}

void tuningFromJson(SessionTuning& tuning, std::string_view text, std::string_view origin) {
    Opened next(tuning);
    const std::vector<Field> fields = fieldsOf(next);
    prkos::settings::assign(fields, defaults());
    prkos::settings::read(fields, text, origin, format);
    tuning = std::move(next).closed();
}

void saveTuning(const SessionTuning& tuning, const std::filesystem::path& path) {
    prkos::settings::writeText(path, toJson(tuning));
}

void loadTuning(SessionTuning& tuning, const std::filesystem::path& path) {
    tuningFromJson(tuning, prkos::settings::readText(path), path.string());
}
} // namespace seedAndSprocket::play
