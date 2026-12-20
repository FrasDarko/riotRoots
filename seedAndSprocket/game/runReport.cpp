#include "game/runReport.hpp"

#include "play/session.hpp"

#include "prkos/sokrat/samples.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cmath>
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
    std::size_t mostBytes = 0, coarserFrames = 0;
    std::vector<double> afterSwitch; // how long something stood in for detail, from each change to the next
    prkos::paint::TerrainMemory rockMost;
    prkos::paint::RenderStats drawn;
    const auto raise = [](std::size_t& to, std::size_t value) { to = std::max(to, value); };
    double depthTexels = 0, rayTexels = 0, movedTexels = 0;
    prkos::paint::BuildingWork triangles; // of all frames, and the most there were
    std::size_t draws = 0;
    std::array<std::size_t, static_cast<std::size_t>(prkos::paint::ShadowWork::Cause::First) + 1> causes{};
    for (std::size_t i = 0; i < records.size(); ++i) {
        const FrameRecord& f = records[i];
        work.add(f.workMs);
        if (i > 0) {
            interval.add(f.intervalMs);
        }
        const double shownMs = i + 1 < records.size() ? records[i + 1].intervalMs : 0;
        const double stands = f.rock.resident + f.rock.earlier + f.rock.outdated;
        raise(mostBytes, f.textureBytes);
        for (const auto part :
             {&prkos::paint::TerrainMemory::needed, &prkos::paint::TerrainMemory::ahead,
              &prkos::paint::TerrainMemory::elsewhere, &prkos::paint::TerrainMemory::standing,
              &prkos::paint::TerrainMemory::resident, &prkos::paint::TerrainMemory::unused,
              &prkos::paint::TerrainMemory::free, &prkos::paint::TerrainMemory::staging,
              &prkos::paint::TerrainMemory::surfaces}) {
            raise(rockMost.*part, f.memory.*part);
        }
        for (const auto part :
             {&prkos::paint::RenderStats::targetBytes, &prkos::paint::RenderStats::shadowBytes,
              &prkos::paint::RenderStats::textureBytes, &prkos::paint::RenderStats::meshBytes}) {
            raise(drawn.*part, f.drawn.*part);
        }
        coarserFrames += f.coarser > 0;
        if (f.switched) {
            afterSwitch.push_back(0);
        }
        if (!afterSwitch.empty()) {
            afterSwitch.back() += stands > nothing ? shownMs : 0;
        }
        if (f.shadowsMovedPx > 0) {
            stepPixels.add(f.shadowsMovedPx);
            if (lastStepMs >= 0) {
                stepMs.add(f.atMs - lastStepMs);
            }
            lastStepMs = f.atMs;
        }
        depthTexels += static_cast<double>(f.drawn.shadows.depth);
        rayTexels += static_cast<double>(f.drawn.shadows.rays);
        movedTexels += static_cast<double>(f.drawn.shadows.moved);
        ++causes.at(static_cast<std::size_t>(f.drawn.shadows.cause));
        raise(triangles.all, f.drawn.buildings.all);
        triangles.picture += f.drawn.buildings.picture;
        triangles.depth += f.drawn.buildings.depth;
        triangles.skin += f.drawn.buildings.skin;
        draws += f.drawn.draws;
        worstHole = std::max(worstHole, f.rock.uncovered / view);
        worstStand = std::max(worstStand, stands / view);
        standsMs += stands > nothing ? shownMs : 0;
        runMs = f.rock.uncovered > nothing ? runMs + shownMs : 0;
        holeMs += f.rock.uncovered > nothing ? shownMs : 0;
        longestMs = std::max(longestMs, runMs);
    }
    const auto ms = [](const prkos::sokrat::Samples& s, double share) { return s.percentile(share); };
    const double wall = (records.back().atMs - records.front().atMs) / 1000;
    const double played = records.back().playSeconds - records.front().playSeconds;
    SDL_Log("run: clocks, s: wall=%.2f camera=%.2f play=%.2f; frames too long for play to keep up with: %zu",
            wall, records.back().simSeconds - records.front().simSeconds, played,
            static_cast<std::size_t>(std::ranges::count_if(records, [](const FrameRecord& f) {
                return f.intervalMs > 1000 * play::Session::longestFrame;
            })));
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
    if (!afterSwitch.empty()) {
        std::string each;
        for (const double switchMs : afterSwitch) {
            each += " " + std::to_string(std::lround(switchMs));
        }
        SDL_Log("run: after each change of character something stood in for detail, ms:%s", each.c_str());
    }
    const auto mib = [](std::size_t bytes) { return static_cast<double>(bytes) / (1 << 20); };
    SDL_Log("run: tile textures at most %.0f MiB; made before the first frame %zu, after it %zu",
            mib(mostBytes), records.front().texturesMade,
            records.back().texturesMade - records.front().texturesMade);
    SDL_Log("run: rock at most, MiB by use: needed=%.0f ahead=%.0f elsewhere=%.0f standing=%.0f "
            "resident=%.0f unused=%.0f free=%.0f; staging=%.0f, painted in memory=%.0f; coarser for want of "
            "room in %zu frames",
            mib(rockMost.needed), mib(rockMost.ahead), mib(rockMost.elsewhere), mib(rockMost.standing),
            mib(rockMost.resident), mib(rockMost.unused), mib(rockMost.free), mib(rockMost.staging),
            mib(rockMost.surfaces), coarserFrames);
    SDL_Log("run: drawing at most, MiB: targets=%.0f of them shadows=%.0f, textures=%.0f meshes=%.0f",
            mib(drawn.targetBytes), mib(drawn.shadowBytes), mib(drawn.textureBytes), mib(drawn.meshBytes));
    const double perFrame = 1e-6 / static_cast<double>(records.size());
    SDL_Log("run: shadow texels a frame, millions: depth=%.3f rays=%.3f moved=%.3f", depthTexels * perFrame,
            rayTexels * perFrame, movedTexels * perFrame);
    SDL_Log("run: triangles of buildings a frame, thousands: picture=%.1f shadow depth=%.1f skin=%.1f, of "
            "%.1f there are; draws of everything %.0f",
            static_cast<double>(triangles.picture) * perFrame * 1000,
            static_cast<double>(triangles.depth) * perFrame * 1000,
            static_cast<double>(triangles.skin) * perFrame * 1000, static_cast<double>(triangles.all) / 1000,
            static_cast<double>(draws) * perFrame * 1e6);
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
    constexpr std::array<const char*, 30> columns{"at_ms",          "sim_s",
                                                  "interval_ms",    "work_ms",
                                                  "prepare_ms",     "uploaded",
                                                  "texture_mib",    "wanted",
                                                  "detail",         "empty",
                                                  "earlier",        "outdated",
                                                  "resident",       "uncovered",
                                                  "late",           "shadow_cause",
                                                  "shadow_depth",   "shadow_rays",
                                                  "shadow_moved",   "shadow_step_px",
                                                  "surfaces_mib",   "coarser",
                                                  "elsewhere_mib",  "switched",
                                                  "textures_made",  "building_picture",
                                                  "building_depth", "building_skin",
                                                  "draws",          "play_s"};
    for (std::size_t i = 0; i < columns.size(); ++i) {
        out << (i ? "," : "") << columns[i];
    }
    out << '\n';
    for (const FrameRecord& f : records) {
        const auto& r = f.rock;
        const auto share = [&](double pixels) { return pixels / view; };
        const std::array<double, 30> row{f.atMs,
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
                                         static_cast<double>(f.drawn.shadows.cause),
                                         static_cast<double>(f.drawn.shadows.depth),
                                         static_cast<double>(f.drawn.shadows.rays),
                                         static_cast<double>(f.drawn.shadows.moved),
                                         f.shadowsMovedPx,
                                         static_cast<double>(f.memory.surfaces) / (1 << 20),
                                         static_cast<double>(f.coarser),
                                         static_cast<double>(f.memory.elsewhere) / (1 << 20),
                                         static_cast<double>(f.switched),
                                         static_cast<double>(f.texturesMade),
                                         static_cast<double>(f.drawn.buildings.picture),
                                         static_cast<double>(f.drawn.buildings.depth),
                                         static_cast<double>(f.drawn.buildings.skin),
                                         static_cast<double>(f.drawn.draws),
                                         f.playSeconds};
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
