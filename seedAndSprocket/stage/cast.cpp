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
    // each batter's placement, and once they are laid out its first instance
    batterInstances_.assign(static_cast<std::size_t>(session.batterCount()), -1);
    if (show.batters && wardrobe_.ready()) {
        for (int i = 0; i < session.batterCount(); ++i) {
            const play::Batter& batter = session.batter(i);
            if (batter.frame) {
                batterInstances_[static_cast<std::size_t>(i)] = static_cast<int>(used_);
                Placement& placement = next();
                wardrobe_.dress(batter.rig(), batter.drawnPose(), true, placement);
                for (std::size_t part = 0; part < placement.count; ++part) {
                    placement.drawn[part].depthM += batter.depth.drawn(batter.blend.alpha);
                }
            }
        }
    }
    if (show.crawlers) {
        for (int i = 0; i < session.crawlerCount(); ++i) {
            Placement& placement = next();
            const auto& crawler = session.crawler(i);
            machines_.dress(crawler.drawnPose(), placement);
            if (placement.count) {
                placement.drawn[0].depthM += crawler.drawnDepthM();
            }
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
    firstInstances_.resize(used_);
    for (std::size_t i = 0; i < used_; ++i) {
        firstInstances_[i] = placements_[i].count > 0 ? static_cast<int>(instances_.size()) : -1;
        for (std::size_t k = 0; k < placements_[i].count; ++k) {
            prkos::paint::ModelInstance instance = placements_[i].drawn[k];
            instance.origin.x += originM.x;
            instance.origin.y += originM.y;
            instances_.push_back(instance);
        }
    }
    for (int& index : batterInstances_) {
        index = index >= 0 ? firstInstances_[static_cast<std::size_t>(index)] : -1;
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
