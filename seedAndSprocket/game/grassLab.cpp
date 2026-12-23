#include "game/game.hpp"
#include <algorithm>
#include <chrono>
#include <fstream>
#include <iomanip>

namespace seedAndSprocket {
namespace {
constexpr double zones[] = {0, 12, 24, 36, 48, 60, 72, 88, 112};
constexpr const char* labels[] = {"Hill",   "Bridge", "Rings",   "Slope", "Studies",
                                  "Owners", "Seam",   "Density", "Finish"};
void bridge(prkos::grass::Patch& p, int state) {
    // Replay the small original edit window. No stale edges from the previous bridge.
    p.bed.strokes.resize(2);
    auto arc = [&](double x) { return p.surface.arcAt(x); };
    if (state) {
        p.bed.strokes.push_back(prkos::grass::stamp(3, {2.2, .6, 0, 0}, arc(17), .75));
        if (state == 2) {
            auto& cut = p.bed.strokes.emplace_back();
            cut.id = 4;
            cut.erase = cut.polygon = true;
            cut.path = {{arc(16.85), 0}, {arc(17.15), 0}, {arc(17.15), 1.5}, {arc(16.85), 1.5}};
        }
    }
    prkos::grass::Gap changed{arc(17) - 1.12, arc(17) + 1.12, 0, 1.5};
    p.rasterize(&changed);
    p.mesh(false);
}
void fragments(prkos::grass::Patch& p, bool active) {
    auto& edits = p.bed.strokes;
    edits.clear();
    if (active) {
        for (int i = 0; i < 48; ++i) {
            for (int j = 0; j < 6; ++j) {
                unsigned seed = 41027 + i * 61 + j;
                double length = .25 + .35 * ((seed * 2654435761u) % 101) / 100.;
                edits.push_back(prkos::grass::stamp(seed, {length, .31, 0, .18, 4, seed},
                                                    p.surface.arcAt(88.25 + .5 * i), .25 + .5 * j));
            }
        }
    } else {
        auto& fill = edits.emplace_back();
        fill.id = 1;
        fill.polygon = true;
        double end = p.surface.line.back().arc;
        fill.path = {{0, 0}, {end, 0}, {end, 3}, {0, 3}};
    }
    p.rebuild();
}
} // namespace
void Game::labEdit(bool dense, bool reset) {
    if (!vegetation || options.fullGrass) {
        return;
    }
    if (dense) {
        lab.fragmented = !reset && !lab.fragmented;
    } else {
        lab.bridge = reset ? 0 : (lab.bridge + 1) % 3;
    }
    lab.requested[dense] = SDL_GetTicksNS();
    startEdit();
}
void Game::startEdit() {
    if (lab.job.valid() || lab.pending || (!lab.requested[0] && !lab.requested[1])) {
        return;
    }
    // Keep at most the newest request for each surface. Run the older of the two first.
    bool dense = !lab.requested[0] || (lab.requested[1] && lab.requested[1] < lab.requested[0]);
    lab.editStart = lab.requested[dense];
    lab.requested[dense] = 0;
    lab.editingDense = dense;
    auto& objects = vegetation->patches;
    auto it = std::ranges::find_if(
        objects, [&](auto& obj) { return obj.patch.bed.id == (dense ? "dense" : "bridge"); });
    if (it == objects.end()) {
        return;
    }
    lab.active = size_t(it - objects.begin());
    lab.job = std::async(std::launch::async,
                         [object = *it, dense, state = lab.bridge, fragmented = lab.fragmented]() mutable {
                             if (dense) {
                                 fragments(object.patch, fragmented);
                             } else {
                                 bridge(object.patch, state);
                             }
                             return std::move(object);
                         });
}
void Game::labPoll() {
    if (!lab.pending) {
        if (!lab.job.valid() || lab.job.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
            return;
        }
        lab.pending = lab.job.get();
    }
    if (lab.requested[lab.editingDense]) {
        vegetationRenderer->cancelGrassUpdate();
        lab.pending.reset();
        startEdit();
        return;
    }
    if (!vegetationRenderer->updateGrass(lab.active, *lab.pending)) {
        return;
    }
    auto& item = vegetation->patches.at(lab.active);
    item = std::move(*lab.pending);
    lab.pending.reset();
    lab.latency = (SDL_GetTicksNS() - lab.editStart) * 1e-6;
    startEdit();
    if (options.grassTest.empty()) {
        SDL_Log("%s revision %llu components %d", item.patch.bed.id.c_str(),
                static_cast<unsigned long long>(item.patch.mask.revision), item.patch.components());
    }
}
void Game::labSave(bool load) {
    if (!vegetation || lab.job.valid() || lab.pending || !session.batterCount()) {
        return;
    }
    auto slot = std::filesystem::path("grass-lab.checkpoint");
    if (load) {
        std::ifstream in(slot);
        int state = 0;
        bool fragment = false, full = false;
        prkos::WorldPoint pos;
        if (!(in >> full >> state >> fragment >> pos.x >> pos.y) || full != options.fullGrass || state < 0 ||
            state > 2) {
            SDL_Log("No compatible Grass Lab checkpoint");
            return;
        }
        const auto& params = tuning.batter.model.params;
        const auto spawn = levelArena.spawnAt(pos, {params.width, params.height});
        if (!spawn) {
            SDL_Log("Invalid Grass Lab checkpoint position");
            return;
        }
        auto objects = vegetation->patches;
        for (auto& o : objects) {
            if (o.patch.bed.id == "bridge") {
                bridge(o.patch, state);
            }
            if (o.patch.bed.id == "dense") {
                fragments(o.patch, fragment);
            }
            unsigned long long expected{};
            if (!(in >> expected) || expected != o.patch.mask.hash()) {
                if (options.grassTest == "walk") {
                    throw std::runtime_error("Checkpoint mask mismatch");
                }
                SDL_Log("Checkpoint mask mismatch on %s", o.patch.bed.id.c_str());
                return;
            }
        }
        lab.bridge = state;
        lab.fragmented = fragment;
        vegetation->patches = std::move(objects);
        vegetationRenderer->upload(*vegetation);
        session.moveSpawn({play::CharacterKind::Batter, 0}, *spawn);
        camera.land();
        SDL_Log("Loaded checkpoint x %.3f, all %zu grass hashes match", pos.x, vegetation->patches.size());
    } else {
        auto pos = levelArena.toMetres(session.batter(0).drawnPosition);
        std::ofstream out(slot);
        out << options.fullGrass << ' ' << lab.bridge << ' ' << lab.fragmented << ' ' << std::setprecision(17)
            << pos.x << ' ' << pos.y << '\n';
        for (auto& o : vegetation->patches) {
            out << o.patch.mask.hash() << '\n';
        }
        out.close();
        if (!out) {
            throw std::runtime_error("Cannot save Grass Lab checkpoint");
        }
        SDL_Log("Saved checkpoint x %.3f", pos.x);
    }
}
bool Game::labKey(SDL_Keycode key) {
    if (!vegetation) {
        return false;
    }
    auto& v = vegetation->grass;
    if (key >= SDLK_1 && key <= SDLK_9) {
        startAt({zones[key - SDLK_1] + 1.5, -1.5});
        return true;
    }
    switch (key) {
    case SDLK_F1:
        lab.help = !lab.help;
        break;
    case SDLK_F2:
        labEdit(false);
        break;
    case SDLK_F4:
        labEdit(true);
        break;
    case SDLK_F5:
        labSave(false);
        break;
    case SDLK_F6:
        lab.switchLevel = true;
        break;
    case SDLK_F7:
        v.enabled = !v.enabled;
        break;
    case SDLK_F8:
        v.strips = !v.strips;
        break;
    case SDLK_F9:
        labSave(true);
        break;
    case SDLK_F10:
        v.wind = !v.wind;
        break;
    case SDLK_F11:
        v.forced = (v.forced + 2) % 5 - 1;
        break;
    case SDLK_F12:
        v.seams = !v.seams;
        break;
    case SDLK_M:
        v.mask = !v.mask;
        v.strips = !v.mask;
        break;
    case SDLK_N:
        v.wire = !v.wire;
        break;
    case SDLK_0:
        labEdit(false, true);
        break;
    default:
        return false;
    }
    return true;
}
void Game::labOverlay() {
    auto& s = vegetationRenderer->grassStats();
    int zone = std::max(0, int(std::ranges::upper_bound(zones, shown.center.x) - zones) - 1);
    auto* out = graphics.renderer();
    SDL_FRect bg{8, 48, 595, 94};
    SDL_SetRenderDrawColor(out, 10, 26, 28, 230);
    SDL_RenderFillRect(out, &bg);
    SDL_SetRenderDrawColor(out, 214, 238, 156, 255);
    SDL_RenderDebugTextFormat(out, 18, 57, "Nursery / Grass Lab    %s    x %.1f m    LOD %d    %zu pages",
                              options.fullGrass ? "100 m" : labels[zone], shown.center.x, s.lod, s.pages);
    SDL_RenderDebugTextFormat(out, 18, 74,
                              "%zu triangles | %zu draws | %zu spans | %zu omitted | %.3f ms CPU",
                              s.triangles, s.draws, s.spans, s.omitted, lab.cpu);
    SDL_RenderDebugText(out, 18, 91, "1-9 zones  0 reset bridge  F2 join/cut  F4 fragments  F5/F9 save/load");
    SDL_RenderDebugText(out, 18, 108, "F6 100 m  F7 grass  F8 base  F10 wind  F11 LOD  F12 seams");
    SDL_RenderDebugTextFormat(out, 18, 125,
                              "M mask  N wire  F1 hide  |  queue %zu pages  last edit %.2f ms  goal 118 m",
                              s.queued, lab.latency);
}
void Game::labReport() const {
    auto quantile = [](auto& values, double f) {
        if (values.empty()) {
            return 0.;
        }
        std::ranges::sort(values);
        return values[size_t((values.size() - 1) * f)];
    };
    for (size_t start = 0; start + 600 <= lab.samples.size(); start += 600) {
        std::vector<double> cpu, frame, edits;
        prkos::paint::GrassStats peak;
        size_t shadows = 0;
        for (size_t i = start; i < start + 600; ++i) {
            auto& a = lab.samples[i];
            auto& s = a.stats;
            cpu.push_back(a.cpu);
            frame.push_back(frameMs[i]);
            if (a.latency > 0) {
                edits.push_back(a.latency);
            }
            for (auto member : {&prkos::paint::GrassStats::draws, &prkos::paint::GrassStats::triangles,
                                &prkos::paint::GrassStats::pages, &prkos::paint::GrassStats::omitted,
                                &prkos::paint::GrassStats::bytes, &prkos::paint::GrassStats::uploads,
                                &prkos::paint::GrassStats::queued, &prkos::paint::GrassStats::baseTriangles,
                                &prkos::paint::GrassStats::accents}) {
                peak.*member = std::max(peak.*member, s.*member);
            }
            shadows = std::max(shadows, a.shadows);
        }
        SDL_Log("GRASS,%s,%s,%zu,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%zu,%zu,%zu,%zu,%zu,%zu,%zu,%zu,%zu,%zu,%zu",
                options.grassTest.c_str(), options.grassMode.c_str(), start / 600 + 1, quantile(cpu, .5),
                quantile(cpu, .95), quantile(frame, .5), quantile(frame, .95), quantile(edits, .5),
                quantile(edits, .95), peak.triangles, peak.draws, peak.pages, peak.bytes, peak.uploads,
                peak.omitted, shadows, peak.baseTriangles, peak.accents, edits.size(), peak.queued);
    }
}
} // namespace seedAndSprocket
