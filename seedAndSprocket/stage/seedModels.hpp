/// @file
/// @brief The seeds' models on the GPU: one pod model per kind of seed, uploaded the first time a seed of the
/// kind is drawn.
/// @details A kind's `sizeCm` is the pod's length (`prkos::figures::seedModel`). The size is read when the
/// kind is first drawn and kept: a tool that edits kinds while it runs makes a new `SeedModels`.
///
/// Without a GPU (a null painter) no model is made and `handle` answers none.
///
/// @code
///   seedAndSprocket::stage::SeedModels pods(painter);                  // painter may be null
///   prkos::paint::ModelHandle pod = pods.handle(session.seeds().kinds(), seed.kind);
/// @endcode
#pragma once
#include "play/seeds.hpp"
#include "prkos/render/painterlyRenderer.hpp"

#include <vector>

namespace seedAndSprocket::stage {

class SeedModels {
public:
    /// @param painter The renderer the models are uploaded to; null without a GPU. Must outlive this.
    explicit SeedModels(prkos::paint::PainterlyRenderer* painter);
    ~SeedModels();
    SeedModels(const SeedModels&) = delete;
    SeedModels& operator=(const SeedModels&) = delete;

    /// @return The model of the kind at `kindIndex` of `kinds`, uploaded now if it is not yet; none (a zero
    /// handle) without a GPU or when the upload fails.
    prkos::paint::ModelHandle handle(const play::SeedKinds& kinds, int kindIndex);

private:
    prkos::paint::PainterlyRenderer* painter_;
    std::vector<prkos::paint::ModelHandle> handles_; ///< By kind index.
    std::vector<bool> tried_;
};

} // namespace seedAndSprocket::stage
