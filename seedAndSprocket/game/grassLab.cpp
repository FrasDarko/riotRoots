#include "game/grassLab.hpp"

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

void GrassLab::edit(bool dense, bool reset) {
    if (!plants_.scene || options_.fullGrass || planting_.valid()) {
        return;
    }
    if (dense) {
        fragmented_ = !reset && !fragmented_;
    } else {
        bridge_ = reset ? 0 : (bridge_ + 1) % 3;
    }
    requested_[dense] = SDL_GetTicksNS();
    startEdit();
}

void GrassLab::startEdit() {
    if (job_.valid() || pending_ || (!requested_[0] && !requested_[1])) {
        return;
    }
    // Keep at most the newest request for each surface. Run the older of the two first.
    bool dense = !requested_[0] || (requested_[1] && requested_[1] < requested_[0]);
    editStart_ = requested_[dense];
    requested_[dense] = 0;
    editingDense_ = dense;
    auto& objects = plants_.scene->patches;
    auto it = std::ranges::find_if(
        objects, [&](auto& obj) { return obj.patch.bed.id == (dense ? "dense" : "bridge"); });
    if (it == objects.end()) {
        return;
    }
    active_ = size_t(it - objects.begin());
    job_ = std::async(std::launch::async,
                      [object = *it, dense, state = bridge_, broken = fragmented_]() mutable {
                          if (dense) {
                              fragments(object.patch, broken);
                          } else {
                              bridge(object.patch, state);
                          }
                          return std::move(object);
                      });
}

void GrassLab::reload() {
    if (!planting_.valid() && !job_.valid() && !pending_)
        planting_ = plants_.prepare(options_);
}

void GrassLab::poll() {
    if (planting_.valid()) {
        if (planting_.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            return;
        try {
            auto next = planting_.get();
            next.grass = plants_.scene->grass;
            next.grass.enabled = options_.meadowStyle != "off";
            auto renderer = std::make_unique<prkos::paint::VegetationRenderer>(
                graphics_.gpu(), graphics_.renderer(), prkos::platform::assetRoot());
            renderer->upload(next, true);
            for (auto& o : next.patches)
                if (o.patch.style.profile)
                    o.atlas.reset();
            plants_.scene = std::move(next);
            plants_.renderer = std::move(renderer);
            bridge_ = 0;
            fragmented_ = false;
            SDL_Log("Restored vegetation %s %s", options_.meadowStyle.c_str(), options_.meadowLayers.c_str());
        } catch (const std::exception& e) {
            SDL_Log("Vegetation reload failed: %s", e.what());
        }
    }
    if (!pending_) {
        if (!job_.valid() || job_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
            return;
        }
        pending_ = job_.get();
    }
    if (requested_[editingDense_]) {
        plants_.renderer->cancelGrassUpdate();
        pending_.reset();
        startEdit();
        return;
    }
    if (!plants_.renderer->updateGrass(active_, *pending_)) {
        return;
    }
    auto& item = plants_.scene->patches.at(active_);
    item = std::move(*pending_);
    pending_.reset();
    latency_ = (SDL_GetTicksNS() - editStart_) * 1e-6;
    startEdit();
    if (options_.grassTest.empty()) {
        SDL_Log("%s revision %llu components %d", item.patch.bed.id.c_str(),
                static_cast<unsigned long long>(item.patch.mask.revision), item.patch.components());
    }
}

void GrassLab::save(bool load) {
    if (!plants_.scene || job_.valid() || pending_ || !session_.batterCount()) {
        return;
    }
    auto slot = std::filesystem::path(options_.meadowStyle == "legacy"
                                          ? "grass-checkpoint_"
                                          : "meadow-" + options_.meadowStyle + ".checkpoint");
    if (load) {
        std::ifstream in(slot);
        int state = 0;
        bool fragment = false, full = false;
        prkos::WorldPoint pos;
        if (!(in >> full >> state >> fragment >> pos.x >> pos.y) || full != options_.fullGrass || state < 0 ||
            state > 2) {
            SDL_Log("No compatible Grass Lab checkpoint");
            return;
        }
        const auto& params = tuning_.batter.model.params;
        const auto spawn = ground_.spawnAt(pos, {params.width, params.height});
        if (!spawn) {
            SDL_Log("Invalid Grass Lab checkpoint position");
            return;
        }
        auto objects = plants_.scene->patches;
        for (auto& o : objects) {
            if (o.patch.bed.id == "bridge") {
                bridge(o.patch, state);
            }
            if (o.patch.bed.id == "dense") {
                fragments(o.patch, fragment);
            }
            unsigned long long expected{};
            if (!(in >> expected) || expected != o.patch.mask.hash()) {
                if (options_.grassTest == "walk") {
                    throw std::runtime_error("Checkpoint mask mismatch");
                }
                SDL_Log("Checkpoint mask mismatch on %s", o.patch.bed.id.c_str());
                return;
            }
        }
        bridge_ = state;
        fragmented_ = fragment;
        plants_.scene->patches = std::move(objects);
        plants_.renderer->restoreGrass(*plants_.scene);
        session_.moveSpawn({play::CharacterKind::Batter, 0}, *spawn);
        camera_.land();
        SDL_Log("Loaded checkpoint x %.3f, all %zu grass hashes match", pos.x, plants_.scene->patches.size());
    } else {
        auto pos = ground_.toMetres(session_.batter(0).drawnPosition);
        std::ofstream out(slot);
        out << options_.fullGrass << ' ' << bridge_ << ' ' << fragmented_ << ' ' << std::setprecision(17)
            << pos.x << ' ' << pos.y << '\n';
        for (auto& o : plants_.scene->patches) {
            out << o.patch.mask.hash() << '\n';
        }
        out.close();
        if (!out) {
            throw std::runtime_error("Cannot save Grass Lab checkpoint");
        }
        SDL_Log("Saved checkpoint x %.3f", pos.x);
    }
}

bool GrassLab::key(SDL_Keycode code) {
    if (!plants_.scene) {
        return false;
    }
    auto& v = plants_.scene->grass;
    if (code >= SDLK_1 && code <= SDLK_9) {
        startAt_({zones[code - SDLK_1] + 1.5, -1.5});
        return true;
    }
    switch (code) {
    case SDLK_H:
        if (!planting_.valid() && !job_.valid() && !pending_) {
            auto& style = options_.meadowStyle;
            style = style == "legacy"   ? "bujna"
                    : style == "bujna"  ? "divlja"
                    : style == "divlja" ? "pitoma"
                                        : "legacy";
            options_.meadowLayers = "111111";
            reload();
        }
        break;
    case SDLK_G:
        if (!planting_.valid() && !job_.valid() && !pending_ && options_.meadowStyle != "legacy") {
            auto& layers = options_.meadowLayers;
            auto at = layers == "111111" ? 0 : layers.find('1') + 1;
            layers = at >= 6 ? "111111" : "000000";
            if (at < 6)
                layers[at] = '1';
            reload();
        }
        break;
    case SDLK_I:
        v.interaction = !v.interaction;
        break;
    case SDLK_U:
        v.receive = !v.receive;
        break;
    case SDLK_P:
        v.depth = !v.depth;
        break;
    case SDLK_O: {
        using Mode = prkos::paint::Occlusion;
        look_.occlusion = look_.occlusion == Mode::Off       ? Mode::Observe
                          : look_.occlusion == Mode::Observe ? Mode::On
                                                             : Mode::Off;
        break;
    }
    case SDLK_F1:
        help_ = !help_;
        break;
    case SDLK_F2:
        edit(false);
        break;
    case SDLK_F4:
        edit(true);
        break;
    case SDLK_F5:
        save(false);
        break;
    case SDLK_F6:
        switchLevel_ = true;
        break;
    case SDLK_F7:
        v.enabled = !v.enabled;
        break;
    case SDLK_F8:
        v.strips = !v.strips;
        break;
    case SDLK_F9:
        save(true);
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
        edit(false, true);
        break;
    default:
        return false;
    }
    return true;
}

// An opaque foreground plate in the final compositor, with no depth shared with
// buildings. The Grass Lab changes its bridge while the plate covers the centre.
void GrassLab::drawShutter(int width, int height) {
    size_t phase = frameMs_.size() % 120;
    float t = std::min(1.f, float(std::min(phase, 120 - phase)) / 27.f);
    t = t * t * (3 - 2 * t);
    float w = width * .69f, x = -w + (width + w) * .5f * t;
    auto* out = graphics_.renderer();
    auto fill = [&](float a, float b, float dx, float dy, Uint8 r, Uint8 g, Uint8 blue) {
        SDL_FRect rect{x + a, b, dx, dy};
        SDL_SetRenderDrawColor(out, r, g, blue, 255);
        SDL_RenderFillRect(out, &rect);
    };
    fill(0, 0, w, float(height), 37, 46, 48);
    fill(6, 0, w - 12, float(height), 78, 93, 88);
    for (int y = 0; y < height; y += 70) {
        fill(9, float(y), w - 18, 3, 111, 123, 107);
        fill(9, float(y + 65), w - 18, 4, 50, 62, 60);
        for (float u : {20.f, w - 27})
            fill(u, float(y + 30), 7, 7, 30, 39, 39);
    }
    fill(w - 12, 0, 6, float(height), 226, 166, 63);
}

void GrassLab::drawHelp(double middleX) {
    if (!help_) {
        return;
    }
    auto& s = plants_.renderer->grassStats();
    int zone = std::max(0, int(std::ranges::upper_bound(zones, middleX) - zones) - 1);
    auto* out = graphics_.renderer();
    SDL_FRect bg{8, 48, 670, 134};
    SDL_SetRenderDrawColor(out, 10, 26, 28, 230);
    SDL_RenderFillRect(out, &bg);
    SDL_SetRenderDrawColor(out, 214, 238, 156, 255);
    SDL_RenderDebugTextFormat(out, 18, 57, "Nursery / Grass Lab    %s    x %.1f m    LOD %d    %zu pages",
                              options_.fullGrass ? "100 m" : labels[zone], middleX, s.lod, s.pages);
    SDL_RenderDebugTextFormat(out, 18, 74,
                              "%zu triangles | %zu draws | %zu spans | %zu omitted | %.3f ms CPU",
                              s.triangles, s.draws, s.spans, s.omitted, plants_.drawMs);
    SDL_RenderDebugText(out, 18, 91, "1-9 zones  0 reset bridge  F2 join/cut  F4 fragments  F5/F9 save/load");
    SDL_RenderDebugText(out, 18, 108, "F6 100 m  F7 grass  F8 base  F10 wind  F11 LOD  F12 seams");
    SDL_RenderDebugTextFormat(out, 18, 125,
                              "M mask  N wire  F1 hide  |  queue %zu pages  last edit %.2f ms  goal 118 m",
                              s.queued, latency_);
    SDL_RenderDebugTextFormat(
        out, 18, 142, "H %s   G layers %s    I touch %d   U shadow %d   P depth   O occlusion %d",
        options_.meadowStyle.c_str(), options_.meadowLayers.c_str(), int(plants_.scene->grass.interaction),
        int(plants_.scene->grass.receive), int(look_.occlusion));
    SDL_RenderDebugTextFormat(
        out, 18, 159,
        "%.2f MiB GPU   %.2f MiB CPU   %zu contacts   %zu fallback pages   F10 disables occlusion",
        s.bytes / 1048576., s.cpuBytes / 1048576., s.contacts, s.fallback);
}

void GrassLab::report() const {
    auto quantile = [](auto& values, double f) {
        if (values.empty()) {
            return 0.;
        }
        std::ranges::sort(values);
        return values[size_t((values.size() - 1) * f)];
    };
    for (size_t start = 0; start + 600 <= samples_.size(); start += 600) {
        std::vector<double> cpu, frame, edits;
        prkos::paint::GrassStats peak;
        size_t shadows = 0;
        for (size_t i = start; i < start + 600; ++i) {
            auto& a = samples_[i];
            auto& s = a.stats;
            cpu.push_back(a.cpu);
            frame.push_back(frameMs_[i]);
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
                options_.grassTest.c_str(), options_.grassMode.c_str(), start / 600 + 1, quantile(cpu, .5),
                quantile(cpu, .95), quantile(frame, .5), quantile(frame, .95), quantile(edits, .5),
                quantile(edits, .95), peak.triangles, peak.draws, peak.pages, peak.bytes, peak.uploads,
                peak.omitted, shadows, peak.baseTriangles, peak.accents, edits.size(), peak.queued);
    }
}

void GrassLab::begin() {
    SDL_Log("Grass Lab ready %.3f ms", (SDL_GetTicksNS() - plants_.begunNs) * 1e-6);
    if (options_.grassMode == "joined" || options_.grassMode == "cut") {
        bridge_ = options_.grassMode == "cut" ? 1 : 0;
        edit(false);
    }
    if (options_.grassMode == "fragments") {
        edit(true);
    }
    samples_.reserve(1800);
}

bool GrassLab::measures() const {
    return options_.grassLab && !options_.grassTest.empty() && options_.grassTest != "walk";
}

bool GrassLab::direct(Uint64 now, bool playing) {
    const bool warm = measures() && (!warmup_ || now - warmup_ < 5000000000ull);
    if (measures() && !warm) {
        if (options_.grassTest == "seam") {
            camera_.place({{76. + 8. * (frameMs_.size() % 600) / 599., 0}, 8});
        }
        if (options_.grassTest == "edit" && frameMs_.size() % 60 == 0 && !job_.valid() && !pending_) {
            edit(false);
        }
    }
    if (plants_.scene && options_.grassMode == "cycle" && playing) {
        size_t step = frameMs_.size();
        if (step == 30 || step == 60)
            key(SDLK_F7);
        if (step % 40 == 0)
            camera_.place({{step % 120 == 0 ? 4. : step % 120 == 40 ? 64. : 100., 0}, 8});
        if (step == 80 && options_.grassLab)
            edit(false);
    }
    if (plants_.scene && options_.grassMode == "reveal" && playing && options_.grassLab &&
        frameMs_.size() == 32)
        edit(false);
    if (plants_.scene && options_.grassMode == "reload" && playing && frameMs_.size() == 30)
        reload();
    return warm;
}

void GrassLab::pictured() {
    if (measures() && !warmup_) {
        warmup_ = SDL_GetTicksNS();
    }
}

void GrassLab::measure(size_t shadowDraws) {
    if (measures() && plants_.renderer) {
        samples_.push_back({plants_.drawMs, takeLatency(), plants_.stats(), shadowDraws});
    }
}

void GrassLab::walk(double demoSeconds, prkos::input::ActionScript& demoScript) {
    auto pos = ground_.toMetres(session_.batter(0).drawnPosition);
    if (!returning_ && pos.x >= 118) {
        SDL_Log("Reached goal x %.3f at %.3f s", pos.x, demoSeconds);
        returning_ = true;
        demoScript = {};
        demoScript.hold(session_.actions().left, 0, 100);
    } else if (returning_ && pos.x <= 1.5) {
        SDL_Log("Returned x %.3f at %.3f s", pos.x, demoSeconds);
        save(false);
        save(true);
        walked_ = true;
    }
    if (int(demoSeconds * 60) % 300 == 0) {
        SDL_Log("Walk x %.3f y %.3f", pos.x, pos.y);
    }
}
} // namespace seedAndSprocket
