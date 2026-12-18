#include "stage/cast.hpp"

#include <cmath>

namespace seedAndSprocket::stage {

Cast::Cast(const Wardrobe& wardrobe, Machines& machines, SeedModels& pods)
    : wardrobe_(wardrobe), machines_(machines), pods_(pods) {}

void Cast::dress(const play::Session& session, prkos::WorldPoint originM, const DressOptions& show) {
    used_ = 0;
    instances_.clear();
    const auto next = [&]() -> Placement& {
        if (used_ == placements_.size()) {
            placements_.emplace_back();
        }
        Placement& placement = placements_[used_++];
        placement.count = 0;
        return placement;
    };
    if (show.batters && wardrobe_.ready()) {
        for (int i = 0; i < session.batterCount(); ++i) {
            const play::Batter& batter = session.batter(i);
            if (batter.frame) {
                wardrobe_.dress(batter.rig(), batter.frame->solved, true, next());
            }
        }
    }
    if (show.crawlers) {
        for (int i = 0; i < session.crawlerCount(); ++i) {
            machines_.dress(session.crawler(i).pose(), next());
        }
    }
    // The palettes of the seeds, one joint each: the pod turned by its spin about the axis away from the
    // viewer. Its model has +Y up and the level's y is down, so the turn is composed with a half turn about
    // X (y and z negated), a proper rotation.
    seedPalettes_.clear();
    if (show.seeds) {
        for (const play::Seed& seed : session.seeds().all()) {
            const double c = std::cos(seed.drawnRotationRad), s = std::sin(seed.drawnRotationRad);
            seedPalettes_.push_back(
                {float(c), float(s), 0.f, 0.f, float(s), float(-c), 0.f, 0.f, 0.f, 0.f, -1.f, 0.f});
        }
    }
    for (std::size_t i = 0; i < used_; ++i) {
        for (std::size_t k = 0; k < placements_[i].count; ++k) {
            prkos::paint::ModelInstance instance = placements_[i].drawn[k];
            instance.origin.x += originM.x;
            instance.origin.y += originM.y;
            instances_.push_back(instance);
        }
    }
    if (show.seeds) {
        std::size_t slot = 0;
        for (const play::Seed& seed : session.seeds().all()) {
            const prkos::paint::ModelHandle model = pods_.handle(session.seeds().kinds(), seed.kind);
            if (model) {
                instances_.push_back({.model = model,
                                      .origin = {originM.x + seed.drawnPosition.x / play::unitsPerMetre,
                                                 originM.y + seed.drawnPosition.y / play::unitsPerMetre},
                                      .depthM = 0,
                                      .palette = {&seedPalettes_[slot], 1}});
            }
            ++slot;
        }
    }
}

} // namespace seedAndSprocket::stage
