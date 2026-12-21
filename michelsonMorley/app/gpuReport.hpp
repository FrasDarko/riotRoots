/// @file
/// @brief `michelson-morley --gpu-report <folder>`: Aether's performance on this machine, CPU reference
/// against the GPU passes, written as a page with pictures.
/// @details No window. Every scene of the content (`michelsonMorley/scenes`) is played at its busiest
/// moment (the most particles among a few sampled times; half its length when it has none) at each
/// profile, and the same state is drawn:
///
/// - on the CPU reference (`renderReference`), timed with steady_clock;
/// - on Aether's GPU passes (`prkos::render::AetherGpu`, a device of its own), after warm-up frames that
///   are not counted (the first frames compile pipelines and fill caches), as whole frames and then pass
///   by pass, with the medium's step (`stepMedium`) timed on its own.
///
/// GPU times are fence times: from a submission until its fence signalled, an upper bound of the GPU's
/// work (SDL GPU has no timer queries). Then an instance series (furnace-burst x N in the neutral scene, as
/// the Performance Lab lays it out) shows how both grow with the number of effects. The simulation
/// (particles, the medium) runs on the CPU in every case; its step is not part of either render time.
///
/// Written into the folder: `index.html` (tables, charts, the pictures and how to read them),
/// `report.json` (every number, for comparing machines) and `img/` (per case the GPU's picture, the CPU
/// reference's and their difference, all through the preview's display: stand-in scene, bloom, Reinhard,
/// sRGB). `--quick` measures Low and Medium only, fewer frames, at 640 x 360 (a software driver such as
/// lavapipe takes seconds a frame); the full report measures Low to Ultra at 1280 x 720.
///
/// Exit codes: 0, 1 when it could not be written, 77 when there is no GPU device (the page says why).
///
/// @code
///   michelson-morley --gpu-report ~/aether-report           # then open ~/aether-report/index.html
///   michelson-morley --gpu-report /tmp/quick --quick
///   michelson-morley --gpu-compare /tmp/playback --scene fog-chamber  # compare.json and img/
///   michelson-morley --gpu-display /tmp/display --scene crawler-beam # same steps, RGB error after timing
/// @endcode
#pragma once
#include "app/options.hpp"

namespace michelsonMorley {
/// @brief Measure and write the report (see the file comment). @return The exit code.
int runGpuReport(const Options& options);
} // namespace michelsonMorley
