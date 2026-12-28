#include "game/playLog.hpp"

#include "play/playState.hpp"
#include "prkos/platform/sdl.hpp"

#include <fstream>

namespace seedAndSprocket {
void PlayLog::add(const play::Session& session) {
    marks_.push_back({.fixedSteps = session.fixedSteps(),
                      .digest = play::digestOf(play::playState(session),
                                               marks_.empty() ? play::digestStart : marks_.back().digest),
                      .events = session.events().size(),
                      .happened = play::digestOf(play::playEvents(session))});
}

void PlayLog::pose(std::span<const prkos::paint::ModelInstance> instances) {
    if (marks_.empty()) {
        return;
    }
    std::uint64_t digest = play::digestStart;
    std::vector<double> numbers;
    for (const auto& instance : instances) {
        numbers.assign({instance.origin.x, instance.origin.y, instance.depthM});
        for (const auto& joint : instance.palette) {
            numbers.insert(numbers.end(), joint.begin(), joint.end());
        }
        digest = play::digestOf(numbers, digest);
    }
    marks_.back().poses = digest;
}

void PlayLog::save(const std::filesystem::path& file) const {
    std::ofstream out(file);
    out << "frame,fixed_steps,digest,events,happened,poses\n";
    for (std::size_t i = 0; i < marks_.size(); ++i) {
        const auto& mark = marks_[i];
        out << std::dec << i << ',' << mark.fixedSteps << ',' << std::hex << mark.digest << ',' << std::dec
            << mark.events << ',' << std::hex << mark.happened << ',' << mark.poses << '\n';
    }
    if (!out) {
        SDL_Log("How play stood could not be written to %s", file.string().c_str());
    }
}
} // namespace seedAndSprocket
