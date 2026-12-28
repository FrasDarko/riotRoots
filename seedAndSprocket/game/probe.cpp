#include "game/probe.hpp"

#include <algorithm>
#include <fstream>
#include <stdexcept>

namespace seedAndSprocket {
Probe::Probe(const Options& options) : file_(options.probe) {
    if (!on()) {
        return;
    }
    rows_.reserve(static_cast<size_t>(options.frames));
    meter_ = static_cast<long long*>(
        SDL_GetPointerProperty(SDL_GetGlobalProperties(), "prkos.profile.frame", nullptr));
    // Stop a timed external probe once its wall-clock interval is complete. A frame bound remains
    // mandatory so a broken clock cannot grow the buffer indefinitely.
    if (const char* seconds = SDL_getenv("PRKOS_PROBE_SECONDS")) {
        seconds_ = std::clamp(SDL_atoi(seconds), 0, 120);
    }
    paced_ = SDL_getenv("PRKOS_PROBE_60HZ") != nullptr;
}

bool Probe::warmUp(const std::function<bool()>& events, const std::function<bool()>& draw) const {
    if (!on() || !SDL_getenv("PRKOS_PROBE_WARMUP")) {
        return true;
    }
    const auto start = SDL_GetTicksNS();
    const auto seconds = std::clamp(SDL_atoi(SDL_getenv("PRKOS_PROBE_WARMUP")), 0, 60);
    Uint64 ready = 0;
    while (!ready || SDL_GetTicksNS() - ready < Uint64(seconds) * 1000000000ull) {
        if (!events()) {
            return false;
        }
        if (draw() && !ready) {
            ready = SDL_GetTicksNS();
        }
        if (!ready && SDL_GetTicksNS() - start > 30000000000ull) {
            throw std::runtime_error("Probe warmup timeout");
        }
    }
    SDL_Log("Settled for %.2f seconds", double(SDL_GetTicksNS() - ready) * 1e-9);
    return true;
}

void Probe::begin(Uint64 now) {
    begun_ = last_ = now;
}

void Probe::add(const Frame& frame) {
    rows_.push_back({frame, double(frame.atNs - last_) * 1e-6});
    last_ = frame.atNs;
}

void Probe::save() const {
    if (!on()) {
        return;
    }
    std::ofstream out(file_);
    out << "frameId,simStep,viewId,cpuFrameMs,frameMs,cpuSubmitMs,draws,triangles,shadowDraws,"
           "buildingTriangles,shadowBuildingTriangles,grassMs,cpuOccMs,candidates,hidden,cellTests,"
           "peakBytes,overflow,hits,allocations,meadowBytes,meadowCpuBytes,residentPages,visiblePages,"
           "lod0,lod1,lod2,lod3,strips,grassTriangles,grassDraws,contacts,rebuilt,uploadBytes,queue,"
           "grassShadowDraws,atlasChanges,latencyMs,refinedPages,fallback,shadowFallback,enabled,"
           "peakGrassBytes,stagingBytes,coldBytes";
    out << "\n";
    for (const auto& row : rows_) {
        const auto& d = row.seen.drawn;
        out << row.seen.id << ',' << row.seen.step << ",0," << row.seen.frameMs << ',' << row.intervalMs
            << ',' << d.submitMs << ',' << d.draws << ',' << d.vertices / 3 << ',' << d.shadowDraws << ','
            << d.buildings.picture << ',' << d.buildings.depth << ',' << row.seen.grassMs;
        const auto& o = d.occlusion;
        out << ',' << o.cpuMs << ',' << o.candidates << ',' << o.hidden << ',' << o.cellTests << ','
            << o.peakBytes << ',' << o.overflow << ',' << o.hits << ',' << o.allocations;
        auto& g = row.seen.plants;
        out << ',' << g.bytes << ',' << g.cpuBytes << ',' << g.resident << ',' << g.pages;
        for (auto count : g.levels)
            out << ',' << count;
        out << ',' << g.spans << ',' << g.triangles << ',' << g.draws << ',' << g.contacts << ',' << g.rebuilt
            << ',' << g.uploads << ',' << g.queued << ',' << 0 << ',' << g.atlasChanges << ','
            << row.seen.latencyMs << ',' << g.refined << ',' << g.fallback << ',' << g.shadowFallback << ','
            << row.seen.grassShown << ',' << g.peak << ',' << g.pendingBytes << ',' << g.coldBytes << '\n';
    }
    if (!out) {
        throw std::runtime_error("Cannot write probe CSV");
    }
}
} // namespace seedAndSprocket
