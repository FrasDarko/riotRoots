#include "stage/seedModels.hpp"

#include "prkos/procgen/figures/seed.hpp"

#include <exception>

namespace seedAndSprocket::stage {

SeedModels::SeedModels(prkos::paint::PainterlyRenderer* painter) : painter_(painter) {}

SeedModels::~SeedModels() {
    if (painter_) {
        for (const prkos::paint::ModelHandle handle : handles_) {
            painter_->releaseModel(handle);
        }
    }
}

prkos::paint::ModelHandle SeedModels::handle(const play::SeedKinds& kinds, int kindIndex) {
    if (!painter_ || kindIndex < 0) {
        return {};
    }
    const auto slot = static_cast<std::size_t>(kindIndex);
    if (slot >= handles_.size()) {
        handles_.resize(slot + 1);
        tried_.resize(slot + 1, false);
    }
    if (!tried_[slot]) {
        tried_[slot] = true;
        try {
            handles_[slot] = painter_->uploadModel(prkos::figures::seedModel(kinds[kindIndex].sizeCm));
        } catch (const std::exception&) {
            handles_[slot] = {}; // the seeds of this kind are left undrawn
        }
    }
    return handles_[slot];
}

} // namespace seedAndSprocket::stage
