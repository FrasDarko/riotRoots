#include "game/runReport.hpp"

#include "prkos/sokrat/samples.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <fstream>
#include <string>

namespace seedAndSprocket {
void RunReport::add(const FrameRecord& frame) {
    if (records.size() >= most) {
        ++lost;
        return;
    }
    records.push_back(frame);
}

std::size_t RunReport::framesWithHoles() const {
    return static_cast<std::size_t>(
        std::ranges::count_if(records, [](const FrameRecord& f) { return f.rock.uncovered > nothing; }));
}

void RunReport::log(const prkos::paint::TilePace& pace) const {
    if (records.empty()) {
        SDL_Log("run: no frame was shown, nothing was measured");
        return;
    }
    prkos::sokrat::Samples work(most), interval(most), stepPixels(most), stepMs(most);
    double lastStepMs = -1;
    // How long something was seen: until the next frame replaced it.
    double holeMs = 0, longestMs = 0, runMs = 0, standsMs = 0, worstHole = 0, worstStand = 0;
    std::size_t mostBytes = 0;
    double depthTexels = 0, rayTexels = 0, movedTexels = 0;
    std::array<std::size_t, static_cast<std::size_t>(prkos::paint::ShadowWork::Cause::First) + 1> causes{};
    for (std::size_t i = 0; i < records.size(); ++i) {
        const FrameRecord& f = records[i];
        work.add(f.workMs);
        if (i > 0) {
            interval.add(f.intervalMs);
        }
        const double shownMs = i + 1 < records.size() ? records[i + 1].intervalMs : 0;
        const double stands = f.rock.resident + f.rock.earlier + f.rock.outdated;
        mostBytes = std::max(mostBytes, f.textureBytes);
        if (f.shadowsMovedPx > 0) {
            stepPixels.add(f.shadowsMovedPx);
            if (lastStepMs >= 0) {
                stepMs.add(f.atMs - lastStepMs);
            }
            lastStepMs = f.atMs;
        }
        depthTexels += static_cast<double>(f.shadows.depth);
        rayTexels += static_cast<double>(f.shadows.rays);
        movedTexels += static_cast<double>(f.shadows.moved);
        ++causes.at(static_cast<std::size_t>(f.shadows.cause));
        worstHole = std::max(worstHole, f.rock.uncovered / view);
        worstStand = std::max(worstStand, stands / view);
        standsMs += stands > nothing ? shownMs : 0;
        runMs = f.rock.uncovered > nothing ? runMs + shownMs : 0;
        holeMs += f.rock.uncovered > nothing ? shownMs : 0;
        longestMs = std::max(longestMs, runMs);
    }
    const auto ms = [](const prkos::sokrat::Samples& s, double share) { return s.percentile(share); };
    SDL_Log("run: frames=%zu kept=%zu wall_s=%.2f sim_s=%.2f", frames(), records.size(),
            (records.back().atMs - records.front().atMs) / 1000, records.back().simSeconds);
    SDL_Log("run: interval_ms p50=%.2f p95=%.2f p99=%.2f max=%.2f over_target=%.2f%% (%.2f ms)",
            ms(interval, .5), ms(interval, .95), ms(interval, .99), interval.largest(),
            100 * interval.shareAbove(target), target);
    SDL_Log("run: work_ms p50=%.2f p95=%.2f p99=%.2f max=%.2f", ms(work, .5), ms(work, .95), ms(work, .99),
            work.largest());
    SDL_Log("run: holes frames=%zu total_ms=%.0f longest_ms=%.0f worst=%.1f%% of the view", framesWithHoles(),
            holeMs, longestMs, 100 * worstHole);
    SDL_Log("run: stand_ins total_ms=%.0f worst=%.1f%% of the view", standsMs, 100 * worstStand);
    SDL_Log("run: tile textures at most %.0f MiB", static_cast<double>(mostBytes) / (1 << 20));
    const double perFrame = 1e-6 / static_cast<double>(records.size());
    SDL_Log("run: shadow texels a frame, millions: depth=%.3f rays=%.3f moved=%.3f", depthTexels * perFrame,
            rayTexels * perFrame, movedTexels * perFrame);
    std::string reasons;
    for (std::size_t i = 0; i < causes.size(); ++i) {
        reasons += std::string(i ? " " : "") +
                   prkos::paint::causeName(static_cast<prkos::paint::ShadowWork::Cause>(i)) + "=" +
                   std::to_string(causes[i]);
    }
    SDL_Log("run: shadows cast anew because of, frames: %s", reasons.c_str());
    SDL_Log("run: shadow steps=%zu every_ms p50=%.0f p95=%.0f by_px p50=%.2f max=%.2f", stepPixels.count(),
            ms(stepMs, .5), ms(stepMs, .95), ms(stepPixels, .5), stepPixels.largest());
    const auto& late = pace.spare;
    SDL_Log("run: tiles finished=%zu open=%zu cancelled=%zu outdated=%zu failed=%zu seen=%zu late=%.0f "
            "seen_again=%zu never_seen=%zu dropped=%zu",
            pace.finished, pace.open, pace.cancelled, pace.outdated, pace.failed, late.count(),
            late.count() ? double(late.count()) * (1 - late.shareAbove(0)) : 0., pace.seenAgain,
            pace.neverSeen, pace.ready.dropped() + late.dropped());
    for (const auto& [name, s] :
         {std::pair{"queue", &pace.queue}, std::pair{"paint", &pace.paint}, std::pair{"upload", &pace.upload},
          std::pair{"ready", &pace.ready}, std::pair{"spare", &pace.spare}}) {
        SDL_Log("run: tile_%s_ms p1=%.0f p50=%.0f p95=%.0f p99=%.0f n=%zu", name, ms(*s, .01), ms(*s, .5),
                ms(*s, .95), ms(*s, .99), s->count());
    }
}

void RunReport::save(const std::filesystem::path& file) const {
    std::ofstream out(file);
    constexpr std::array<const char*, 20> columns{
        "at_ms",        "sim_s",        "interval_ms", "work_ms",      "prepare_ms",
        "uploaded",     "texture_mib",  "wanted",      "detail",       "empty",
        "earlier",      "outdated",     "resident",    "uncovered",    "late",
        "shadow_cause", "shadow_depth", "shadow_rays", "shadow_moved", "shadow_step_px"};
    for (std::size_t i = 0; i < columns.size(); ++i) {
        out << (i ? "," : "") << columns[i];
    }
    out << '\n';
    for (const FrameRecord& f : records) {
        const auto& r = f.rock;
        const auto share = [&](double pixels) { return pixels / view; };
        const std::array<double, 20> row{f.atMs,
                                         f.simSeconds,
                                         f.intervalMs,
                                         f.workMs,
                                         f.prepareMs,
                                         static_cast<double>(f.uploaded),
                                         static_cast<double>(f.textureBytes) / (1 << 20),
                                         share(r.wanted),
                                         share(r.detail),
                                         share(r.empty),
                                         share(r.earlier),
                                         share(r.outdated),
                                         share(r.resident),
                                         share(r.uncovered),
                                         static_cast<double>(r.late),
                                         static_cast<double>(f.shadows.cause),
                                         static_cast<double>(f.shadows.depth),
                                         static_cast<double>(f.shadows.rays),
                                         static_cast<double>(f.shadows.moved),
                                         f.shadowsMovedPx};
        static_assert(row.size() == columns.size());
        for (std::size_t i = 0; i < row.size(); ++i) {
            out << (i ? "," : "") << row[i];
        }
        out << '\n';
    }
    if (!out) {
        SDL_Log("The run could not be written to %s", file.string().c_str());
    }
}
} // namespace seedAndSprocket
