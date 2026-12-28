#include "director/tuningFile.hpp"

#include "prkos/settings/settings.hpp"

#include <stdexcept>
#include <string>
#include <vector>

namespace seedAndSprocket::director {
namespace {
constexpr double shortest = .02, longest = 10; // seconds; a spring needs some

std::vector<prkos::settings::Field> fieldsOf(ActiveGameplay::Tuning& t) {
    return {{"speedWidth.more", &t.speedWidth.more, 0, 1},
            {"speedWidth.runFrom", &t.speedWidth.runFrom, 0, 100},
            {"speedWidth.runFull", &t.speedWidth.runFull, 0, 100},
            {"speedWidth.fallFrom", &t.speedWidth.fallFrom, 0, 100},
            {"speedWidth.fallFull", &t.speedWidth.fallFull, 0, 100},
            {"speedWidth.seconds", &t.speedWidth.seconds, shortest, longest},
            {"speedWidth.wheelSeconds", &t.speedWidth.wheelSeconds, shortest, longest},
            {"ground.hold", &t.ground.hold, 0, 1},
            {"ground.fallSeconds", &t.ground.fallSeconds, 0, 2},
            {"ground.fallReach", &t.ground.fallReach, 0, 1},
            {"ground.seconds", &t.ground.seconds, shortest, longest},
            {"lookAhead.share", &t.lookAhead.share, 0, .5},
            {"lookAhead.fullSpeed", &t.lookAhead.fullSpeed, .1, 100},
            {"lookAhead.seconds", &t.lookAhead.seconds, shortest, longest},
            {"lookAhead.turnSeconds", &t.lookAhead.turnSeconds, shortest, longest},
            {"lookAhead.followSeconds", &t.lookAhead.followSeconds, shortest, longest},
            {"raise.feet", &t.raise.feet, 0, 1},
            {"keepInView.side", &t.keepInView.side, 0, .5},
            {"keepInView.above", &t.keepInView.above, 0, .5},
            {"keepInView.below", &t.keepInView.below, 0, .5}};
}
} // namespace

ActiveGameplay::Tuning tuningFromJson(std::string_view text, std::string_view origin) {
    ActiveGameplay::Tuning tuning;
    prkos::settings::read(fieldsOf(tuning), text, origin);
    if (tuning.speedWidth.runFull <= tuning.speedWidth.runFrom ||
        tuning.speedWidth.fallFull <= tuning.speedWidth.fallFrom) {
        throw std::runtime_error(std::string(origin) +
                                 ": speedWidth: it is whole at a higher speed than it begins at");
    }
    return tuning;
}

ActiveGameplay::Tuning loadTuning(const std::filesystem::path& path) {
    return tuningFromJson(prkos::settings::readText(path), path.filename().string());
}
} // namespace seedAndSprocket::director
