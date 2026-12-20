#include "playgroundDraft.hpp"

#include "prkos/level/playgroundLevel.hpp"

#include <exception>

namespace foundry {
prkos::playground::Options PlaygroundDraft::everyZone() {
    prkos::playground::Options all;
    for (const auto& info : prkos::playground::zones()) {
        all.zones.insert(info.zone);
    }
    return all;
}

const PlaygroundPreview& PlaygroundDraft::preview(const prkos::profile::MovementProfile* her) {
    if (made_ == options && (her ? for_ == *her : !for_)) {
        return preview_;
    }
    made_ = options;
    for_ = her ? std::optional(*her) : std::nullopt;
    preview_ = {};
    if (!her) {
        preview_.problem = "load a movement profile";
        return preview_;
    }
    preview_.problem = prkos::playground::problemOf(options);
    if (!preview_.problem.empty()) {
        return preview_;
    }
    try {
        const auto made = prkos::playground::generate(*her, options);
        preview_.tests = made.tests.size();
        preview_.lengthM = made.areas.back().bounds.right - made.areas.front().bounds.left;
        preview_.notes = made.notes;
        (void)prkos::playgroundLevel(made, options);
    } catch (const std::exception& error) {
        preview_.problem = error.what();
    }
    return preview_;
}

prkos::LevelDocument PlaygroundDraft::level(const prkos::profile::MovementProfile& her) const {
    return prkos::playgroundLevel(prkos::playground::generate(her, options), options);
}
} // namespace foundry
