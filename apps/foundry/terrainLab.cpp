#include "terrainLab.hpp"
#include "numericInput.hpp"
#include "riot/levelDocument.hpp"
#include "riot/walkContact.hpp"
#include "workspaceControls.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <imgui.h>
#include <limits>
namespace foundry {
namespace {
constexpr std::array descriptions{
    "Build broad, nearly continuous banks with occasional shallow recesses.",
    "Keep a thin roof over elongated openings between irregular abutments.",
    "Divide openings with slanted rock ligaments and fork compatible elevated buttresses.",
    "Carve asymmetric chambers, including through openings and recessed inner walls.",
    "Vary local bank thickness, aperture and branching continuously along the same route."};
constexpr std::array views{"Silhouette", "Walking lines", "Diagnostics", "Neutral collision",
                           "Painted terrain"};
constexpr std::array viewHints{
    "Show rock masses and the darker inner walls of recesses.",
    "Show only the exact open lines authored by the designer.",
    "Show walking lines, support contacts, protected space, through openings and unresolved owners.",
    "Show the exact neutral collision segments and endpoints without decorative rock.",
    "Inspect the shared GPU painter, pigment, relief and explicit lighting."};
void line(SDL_Renderer* renderer, const riot::Camera& camera, const riot::Viewport& view, riot::WorldPoint a,
          riot::WorldPoint b) {
    const auto p = camera.project(a, view), q = camera.project(b, view);
    checkSdl(SDL_RenderLine(renderer, float(p.x), float(p.y), float(q.x), float(q.y)),
             "Draw terrain diagnostic line");
}
} // namespace
TerrainLab::TerrainLab(TerrainOptions initial, SDL_Window* window, SDL_Renderer* renderer)
    : options(std::move(initial)),
      document(riot::terrain::Document::load(options.file.empty() ? std::filesystem::path(SDL_GetBasePath()) /
                                                                        "assets/terrain/land.json"
                                                                  : options.file)),
      ui(window, renderer) {
    land.update(document, options.style, options.seed, options.variation);
    rebuildScene();
}
void TerrainLab::rebuildScene() {
    paintedScene.clear();
    riot::paint::appendGeology(paintedScene, land);
    if (mineralSample && land.sections().contains(*mineralSample)) {
        const auto& mesh = land.sections().at(*mineralSample);
        for (auto& item : paintedScene) {
            if (item.geology == mesh) {
                item.localRock = riot::paint::RockTreatment::Mineral;
                break;
            }
        }
    }
    cached = false;
}
std::optional<riot::terrain::Land::Key> TerrainLab::closestSection(const riot::Camera& camera) const {
    std::optional<riot::terrain::Land::Key> closest;
    // Select the nearest occupied section by its walking contact, including near an authored gap.
    // The override follows the stable authored owner and metric cell when that section is regenerated.
    double best = std::numeric_limits<double>::infinity();
    for (const auto& [key, mesh] : land.sections()) {
        if (mesh->surface.empty()) {
            continue;
        }
        const auto x =
            std::clamp(camera.center.x, mesh->surface.front().contact.x, mesh->surface.back().contact.x);
        // Prune by horizontal distance before sampling the two local contact stations.
        if (std::abs(x - camera.center.x) >= best) {
            continue;
        }
        const auto right =
            std::lower_bound(mesh->surface.begin() + 1, mesh->surface.end(), x,
                             [](const auto& station, double target) { return station.contact.x < target; });
        const std::array segment{(right - 1)->contact, right->contact};
        if (const auto y = riot::sampleSurface(segment, x)) {
            const double distance = std::hypot(x - camera.center.x, *y - camera.center.y);
            if (distance < best) {
                best = distance;
                closest = key;
            }
        }
    }
    return closest;
}
void TerrainLab::sampleLocalMaterial(const riot::Camera& camera) {
    mineralSample = closestSection(camera);
    rebuildScene();
}
void TerrainLab::fit(riot::Camera& camera, const riot::Viewport& view) const {
    if (options.widthM > 0) {
        camera.center = options.center;
        camera.zoom = 1;
        camera.zoom = view.pixelWidth / (options.widthM * camera.pixelsPerMeter(view));
        return;
    }
    double left = std::numeric_limits<double>::infinity(), right = -left, top = left, bottom = -left;
    for (const auto& route : document.routes) {
        for (auto p : route.points) {
            left = std::min(left, p.x);
            right = std::max(right, p.x);
            top = std::min(top, p.y);
            bottom = std::max(bottom, p.y);
        }
    }
    if (!std::isfinite(left)) {
        camera = {};
        return;
    }
    if (options.variation == riot::terrain::Variation::Baseline) {
        bottom += 3.5;
    } else {
        // Fit the published metric extents. Pan/zoom only change projection and never the depth of rock.
        for (const auto& [key, mesh] : land.sections()) {
            bottom = std::max(bottom, mesh->bounds.bottom);
        }
    }
    camera.center = {(left + right) * .5, (top + bottom) * .5};
    camera.zoom = 1;
    const double scale = std::min(view.pixelWidth * .93 / std::max(1., right - left),
                                  view.pixelHeight * .72 / std::max(1., bottom - top));
    camera.zoom = scale / camera.pixelsPerMeter(view);
}
bool TerrainLab::event(const SDL_Event& event, riot::Camera& camera, const riot::Viewport& view) {
    ui.process(event);
    if (event.type == SDL_EVENT_KEY_DOWN && !ImGui::GetIO().WantTextInput && !event.key.repeat) {
        if (event.key.key >= SDLK_1 && event.key.key <= SDLK_5) {
            options.style = static_cast<riot::terrain::Style>(event.key.key - SDLK_1);
            land.update(document, options.style, options.seed, options.variation);
            rebuildScene();
            return true;
        }
        if (event.key.key == SDLK_F1) {
            showWhy = !showWhy;
            return true;
        }
        if (event.key.key == SDLK_HOME) {
            fit(camera, view);
            return true;
        }
    }
    if (event.type == SDL_EVENT_KEY_DOWN && ImGui::GetIO().WantTextInput) {
        return true;
    }
    return ImGui::GetIO().WantCaptureMouse &&
           (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || event.type == SDL_EVENT_MOUSE_WHEEL);
}
void TerrainLab::panel(riot::Camera& camera, const riot::Viewport& view) {
    ImGui::SetNextWindowPos({12, 12}, ImGuiCond_Always);
    ImGui::SetNextWindowSizeConstraints(
        {0, 0}, {ImGui::GetIO().DisplaySize.x - 24, ImGui::GetIO().DisplaySize.y * .85f});
    ImGui::Begin("Land geometry", nullptr,
                 ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoCollapse);
    ImGui::SetNextItemWidth(145 * ui.scale());
    bool changed = false;
    if (ImGui::BeginCombo("##formation", riot::terrain::name(options.style).data())) {
        for (size_t i = 0; i < descriptions.size(); ++i) {
            const auto style = static_cast<riot::terrain::Style>(i);
            if (option(riot::terrain::name(style).data(), descriptions[i], options.style == style)) {
                options.style = style;
                changed = true;
            }
        }
        ImGui::EndCombo();
    }
    tip("Choose the interpretation of these same walking lines. Keyboard shortcuts 1 through 5.");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(145 * ui.scale());
    if (ImGui::BeginCombo("##view", views.at(static_cast<size_t>(options.view)))) {
        for (size_t i = 0; i < views.size(); ++i) {
            const auto mode = static_cast<TerrainView>(i);
            if (option(views[i], viewHints[i], options.view == mode)) {
                options.view = mode;
            }
        }
        ImGui::EndCombo();
    }
    tip("Choose which geometry and authoring evidence to inspect.");
    if (ImGui::GetIO().DisplaySize.x > 720 * ui.scale()) {
        ImGui::SameLine();
    }
    ImGui::SetNextItemWidth(100 * ui.scale());
    changed |= inputNumber("Seed", options.seed);
    tip("Enter an unsigned seed and press Enter to regenerate the same owners.");
    ImGui::SameLine();
    if (button("Fit", "Frame the terrain and unresolved routes. The wheel zooms and middle drag pans.")) {
        fit(camera, view);
    }
    ImGui::SameLine();
    if (button("Why?", "Show the actual parent, grounded root or rejection for each walking route. F1 opens "
                       "this panel.")) {
        showWhy = !showWhy;
    }
    ImGui::SetNextItemWidth(165 * ui.scale());
    if (ImGui::BeginCombo("Geometry study", riot::terrain::name(options.variation).data())) {
        constexpr std::array hints{
            "A: reproduce the N7A sections and original bearing planner.",
            "B: double the depth of main land before applying protected spaces; retain N7A shelves.",
            "C: use deep cliffs, wide chambers and bottomless bridge spans with the original shelf supports.",
            "D: adapt the strata to local relief and span; permit multiple bearings and shared rock "
            "junctions.",
            "Historical N7C/D deep bedrock and strengthened trunk contacts.",
            "Open beds: shallow strata pierced by off-centre weathering.",
            "Subtractive scour: directional cutaways in a resistant bluff.",
            "Rock network: surviving ledges, ribs and thin interlocking stems.",
            "Wind-carved: eroded shoulders with branching remnants and open passages."};
        for (size_t i = 0; i < hints.size(); ++i) {
            const auto study = static_cast<riot::terrain::Variation>(i);
            if (option(riot::terrain::name(study).data(), hints[i], study == options.variation)) {
                options.variation = study;
                changed = true;
            }
        }
        ImGui::EndCombo();
    }
    tip("Compare these experimental geometries on the same input, seed and camera.");
    if (options.variation >= riot::terrain::Variation::Refined) {
        constexpr std::array labels{"No depth", "Minimal", "Moderate", "Adaptive"};
        constexpr std::array help{
            "Inspect the exposed rock silhouette.", "Show 23 percent of the local depth envelope.",
            "Show 61 percent of the local envelope.", "Use the full locally available depth."};
        if (ImGui::BeginCombo("Surface depth", labels.at(size_t(options.depth)))) {
            for (size_t i = 0; i < labels.size(); ++i) {
                if (option(labels[i], help[i], i == size_t(options.depth))) {
                    options.depth = static_cast<riot::terrain::Depth>(i);
                }
            }
            ImGui::EndCombo();
        }
        tip("Compare visual width at fixed collision, seed and camera.");
        ImGui::SameLine();
        ImGui::Checkbox("Scale proxy", &options.proxy);
        tip("Seat a neutral 1.75 m figure at the grounded walking line nearest the view centre.");
    }
    if (options.view == TerrainView::Painted) {
        constexpr std::array treatments{"Golden sandstone", "Weathered stone", "Mineral beds"};
        constexpr std::array notes{"Warm exposed beds, pale scoured faces and dry sediment.",
                                   "Muted fractured stone, chalky exposed beds and stronger clay deposits.",
                                   "Mixed mineral seams across pale sandstone with exposed rocky edges."};
        if (ImGui::BeginCombo("Material", treatments.at(size_t(options.appearance.rock)))) {
            for (size_t i = 0; i < treatments.size(); ++i) {
                if (option(treatments[i], notes[i], i == size_t(options.appearance.rock))) {
                    options.appearance.rock = static_cast<riot::paint::RockTreatment>(i);
                }
            }
            ImGui::EndCombo();
        }
        tip("Compare treatments on identical rock geometry and metric coordinates.");
        if (button("Sample local mineral", "Apply mineral beds to the body section nearest the view centre, "
                                           "including after a local height edit.")) {
            sampleLocalMaterial(camera);
        }
        ImGui::SameLine();
        if (button("Clear sample", "Restore the common palette for the previously sampled section.")) {
            mineralSample.reset();
            rebuildScene();
        }
        if (options.variation >= riot::terrain::Variation::OpenBeds) {
            constexpr std::array labels{"Base pigment", "Bedding",      "Exposed faces", "Eroded edges",
                                        "Sediment",     "Recess walls", "Complete"};
            constexpr std::array help{"Inspect the primary pigment registration.",
                                      "Include dipping resistant beds.",
                                      "Include tilted exposed planes.",
                                      "Include localized wind-polished edges.",
                                      "Include sediment collected on sheltered crests.",
                                      "Include relief of the inner walls.",
                                      "Include local mineral weathering and the full face response."};
            if (ImGui::BeginCombo("Composition", labels.at(size_t(options.appearance.composition)))) {
                for (size_t i = 0; i < labels.size(); ++i) {
                    if (option(labels[i], help[i], i == size_t(options.appearance.composition))) {
                        options.appearance.composition = static_cast<riot::paint::GeologyStage>(i);
                    }
                }
                ImGui::EndCombo();
            }
            tip("Reveal successive geological paint stages at fixed geometry and lighting.");
        }
        constexpr std::array channels{riot::paint::View::Lit,       riot::paint::View::Albedo,
                                      riot::paint::View::Normal,    riot::paint::View::Height,
                                      riot::paint::View::Roughness, riot::paint::View::MetricUv};
        constexpr std::array hints{"Evaluate pigment in explicit preview lighting.",
                                   "Display unlit registered pigment.",
                                   "Show the world-space normal used for shading.",
                                   "Inspect blended material relief.",
                                   "Show the linear roughness controlling the reflected light.",
                                   "Check the continuous ten-centimetre grid."};
        if (ImGui::BeginCombo("Map", riot::paint::viewName(options.appearance.view))) {
            for (size_t i = 0; i < channels.size(); ++i) {
                if (option(riot::paint::viewName(channels[i]), hints[i],
                           options.appearance.view == channels[i])) {
                    options.appearance.view = channels[i];
                }
            }
            ImGui::EndCombo();
        }
        tip("Inspect each registered channel on the actual visible formation.");
        if (button("Left light", "Illuminate from above left at a fixed world direction.")) {
            options.appearance.light = {-.65f, -.61f, .55f};
        }
        ImGui::SameLine();
        if (button("Right light", "Illuminate from below right to inspect relief orientation.")) {
            options.appearance.light = {.69f, .54f, .48f};
        }
        ImGui::SameLine();
        if (button("Front light", "Illuminate along the viewing axis.")) {
            options.appearance.light = {0, 0, 1};
        }
    }
    if (changed) {
        land.update(document, options.style, options.seed, options.variation);
        rebuildScene();
    }
    if (showWhy) {
        if (const auto key = closestSection(camera)) {
            const auto& surface = land.sections().at(*key)->surface;
            const auto station =
                std::min_element(surface.begin(), surface.end(), [&](const auto& a, const auto& b) {
                    return std::abs(a.contact.x - camera.center.x) < std::abs(b.contact.x - camera.center.x);
                });
            const auto depth = riot::terrain::treatedDepth(*station, options.depth);
            ImGui::TextWrapped(
                "%s, section %lld: at x %.2f m the authored surface is y %.2f m. "
                "The selected envelope rises %.2f m behind the contact and extends %.2f m down the face.",
                riot::idText(key->first).c_str(), static_cast<long long>(key->second), depth.contact.x,
                depth.contact.y, depth.rearM, depth.frontM);
            if (options.variation >= riot::terrain::Variation::OpenBeds) {
                ImGui::TextWrapped(
                    "This station retains %.0f percent sediment cover before material blending.",
                    100. * depth.soilCover);
            }
            if (mineralSample == key) {
                ImGui::TextWrapped("This section uses the local mineral sample.");
            }
        }
        for (const auto& [id, d] : land.decisions()) {
            const std::string reason =
                d.reason.empty()
                    ? (d.parent == id
                           ? "declared or inferred land"
                           : ("bears on " + riot::idText(d.parent) + " / land " + riot::idText(d.root)))
                    : d.reason;
            ImGui::TextWrapped("%s  %s", riot::idText(id).c_str(), reason.c_str());
            for (const auto& bearing : d.bearings) {
                ImGui::TextWrapped("  %s at (%.2f, %.2f) m on %s / root %s",
                                   bearing.junction ? "Trunk junction" : "Rock contact", bearing.foot.x,
                                   bearing.foot.y, riot::idText(bearing.receiver).c_str(),
                                   riot::idText(bearing.root).c_str());
            }
        }
    }
    ImGui::End();
}
void TerrainLab::draw(Graphics& graphics, riot::Camera& camera, const riot::Viewport& view, float scale,
                      bool capture) {
    auto* renderer = graphics.drawTarget();
    ui.begin(float(view.pixelWidth) / view.windowWidth, scale);
    if (!capture) {
        panel(camera, view);
    }
    const bool diagnostics = options.view == TerrainView::Diagnostics;
    const bool collision = options.view == TerrainView::Collision;
    SDL_SetRenderDrawColor(renderer, 33, 39, 42, 255);
    checkSdl(SDL_RenderClear(renderer), "Clear terrain canvas");
    const bool painted = options.view == TerrainView::Painted;
    auto* painter = painted ? graphics.materialRenderer() : nullptr;
    if (painter) {
        options.appearance.depthScale = float(riot::terrain::depthScale(options.depth));
        if (!profiling && cached && previousWidth == view.pixelWidth && previousHeight == view.pixelHeight &&
            previousCamera.center == camera.center && previousCamera.zoom == camera.zoom &&
            previousAppearance == options.appearance &&
            (!materialStats.pending || !painter->hasReadyMaps())) {
            painter->compositeCached();
        } else {
            materialStats = painter->draw(paintedScene, camera, view, options.appearance, profiling);
            // Until the worker has completed a map batch, the last silhouette is still
            // the correct visible result for this exact camera and immutable scene.
            cached = materialStats.visible != 0;
            previousWidth = view.pixelWidth;
            previousHeight = view.pixelHeight;
            previousCamera = camera;
            previousAppearance = options.appearance;
        }
    } else {
        cached = false;
        materialStats = {};
    }
    if (diagnostics || options.view == TerrainView::Silhouette || (painted && !painter)) {
        vertices.clear();
        for (const auto& [id, mesh] : land.supports()) {
            projectTerrain(*mesh, camera, view, diagnostics, vertices, options.depth);
        }
        for (const auto& [key, mesh] : land.branches()) {
            projectTerrain(*mesh, camera, view, diagnostics, vertices, options.depth);
        }
        for (const auto& [key, mesh] : land.sections()) {
            projectTerrain(*mesh, camera, view, diagnostics, vertices, options.depth);
        }
        if (!vertices.empty()) {
            checkSdl(SDL_RenderGeometry(renderer, nullptr, vertices.data(), static_cast<int>(vertices.size()),
                                        nullptr, 0),
                     "Draw native rock strips");
        }
    }
    if (options.proxy && options.variation >= riot::terrain::Variation::Refined &&
        (diagnostics || painted || options.view == TerrainView::Silhouette)) {
        // Place the proxy only on an authored segment directly under the horizontal camera centre.
        // Use the closest height at that X when shelves overlap. Its foot is the contact witness.
        std::optional<double> seat;
        for (const auto& [owner, surface] : land.collision()) {
            if (!surface.grounded) {
                continue;
            }
            const auto contact = riot::walkContact(surface.vertices, camera.center.x);
            if (contact &&
                (!seat || std::abs(contact->point.y - camera.center.y) < std::abs(*seat - camera.center.y))) {
                seat = contact->point.y;
            }
        }
        if (seat) {
            const auto foot = camera.project({camera.center.x, *seat}, view);
            const float ppm = float(camera.pixelsPerMeter(view));
            auto part = [&](float x, float up, float width, float height) {
                const SDL_FRect rect{float(foot.x) + x * ppm, float(foot.y) - up * ppm, width * ppm,
                                     height * ppm};
                SDL_RenderFillRect(renderer, &rect);
            };
            SDL_SetRenderDrawColor(renderer, 76, 109, 119, 255);
            part(-.09f, 1.75f, .18f, .23f);
            part(-.16f, 1.52f, .32f, .70f);
            part(-.13f, .82f, .10f, .82f);
            part(.03f, .82f, .10f, .82f);
        }
    }
    if (!painted && options.view != TerrainView::Silhouette) {
        for (const auto& route : document.routes) {
            const auto& points = collision ? land.collision().at(route.id).vertices : route.points;
            const bool unresolved = !land.decisions().at(route.id).reason.empty();
            SDL_SetRenderDrawColor(renderer,
                                   unresolved && diagnostics ? 250
                                   : collision               ? 110
                                                             : 235,
                                   unresolved && diagnostics ? 112
                                   : collision               ? 220
                                                             : 207,
                                   collision ? 241 : 125, 255);
            for (size_t i = 1; i < points.size(); ++i) {
                line(renderer, camera, view, points[i - 1], points[i]);
            }
            if (collision) {
                for (auto p : points) {
                    const auto pixel = camera.project(p, view);
                    SDL_FRect mark{float(pixel.x) - 2, float(pixel.y) - 2, 4, 4};
                    SDL_RenderFillRect(renderer, &mark);
                }
            }
        }
    }
    if (diagnostics) {
        SDL_SetRenderDrawColor(renderer, 245, 150, 101, 255);
        for (const auto& space : document.reservations) {
            const auto box = space.bounds;
            const auto a = camera.project({box.left, box.top}, view),
                       b = camera.project({box.right, box.bottom}, view);
            SDL_FRect rectangle{float(a.x), float(a.y), float(b.x - a.x), float(b.y - a.y)};
            SDL_RenderRect(renderer, &rectangle);
        }
        for (const auto& [id, d] : land.decisions()) {
            if (d.root.empty() || d.parent == id) {
                continue;
            }
            auto contact = [&](riot::WorldPoint p) {
                const auto pixel = camera.project(p, view);
                SDL_FRect mark{float(pixel.x) - 2, float(pixel.y) - 2, 4, 4};
                SDL_RenderFillRect(renderer, &mark);
            };
            contact(d.crown);
            contact(d.foot);
            for (size_t i = 1; i < d.bearings.size(); ++i) {
                contact(d.bearings[i].crown);
                contact(d.bearings[i].foot);
            }
        }
    }
    // Draw a measured 1.75 m vertical scale using the same orthographic camera as the rock.
    const float y = float(view.pixelHeight) - 37, x = 24, h = float(1.75 * camera.pixelsPerMeter(view));
    SDL_SetRenderDrawColor(renderer, 33, 39, 42, 255);
    const bool narrow = view.pixelWidth < 960;
    const float footerHeight = diagnostics && narrow ? 50.f : 30.f;
    const SDL_FRect footer{0, float(view.pixelHeight) - footerHeight, float(view.pixelWidth), footerHeight};
    const SDL_FRect rulerLabel{x + 5, y - 11, 57, 15};
    SDL_RenderFillRect(renderer, &footer);
    SDL_RenderFillRect(renderer, &rulerLabel);
    SDL_RenderLine(renderer, x + 1, y, x + 1, y - h);
    SDL_SetRenderDrawColor(renderer, 200, 203, 198, 255);
    SDL_RenderLine(renderer, x, y, x, y - h);
    SDL_RenderLine(renderer, x - 3, y, x + 3, y);
    SDL_RenderLine(renderer, x - 3, y - h, x + 3, y - h);
    SDL_RenderDebugText(renderer, x + 9, y - 8, "1.75 m");
    const auto caption = std::string(riot::terrain::name(options.style)) + "  /  " +
                         views.at(static_cast<size_t>(options.view)) + "  /  seed " +
                         std::to_string(options.seed) + "  /  " +
                         std::string(riot::terrain::name(options.variation));
    SDL_RenderDebugText(renderer, 24, float(view.pixelHeight) - footerHeight + 8, caption.c_str());
    if (diagnostics) {
        SDL_RenderDebugText(
            renderer, narrow ? 24 : float(view.pixelWidth) - 602, float(view.pixelHeight) - 22,
            narrow ? "Gold: route  Teal: support  Red: unresolved"
                   : "Gold: walk  Teal: support  Blue: rear  Rose: lip  Orange: contact/space");
    }
    if (painted && !painter) {
        SDL_RenderDebugText(renderer, 24, 8, "GPU materials unavailable on this device");
    }
    ui.finish();
}
void TerrainLab::benchmark(Graphics& graphics, riot::Camera camera) {
    // Desktop shells may shrink decorated windows to the work area. Render every benchmark
    // pixel at Full HD, then send that target through the ordinary window compositor.
    const riot::Viewport view{1920, 1080, 1920, 1080};
    fit(camera, view);
    auto* renderer = graphics.drawTarget();
    SdlOwner<SDL_Texture, SDL_DestroyTexture> target(SDL_CreateTexture(
        renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, view.pixelWidth, view.pixelHeight));
    checkSdl(bool(target), "Allocate Full HD benchmark target");
    std::ofstream out(options.frameReport);
    out.exceptions(std::ios::badbit | std::ios::failbit);
    const bool painted = options.view == TerrainView::Painted;
    profiling = painted;
    out << "sample,width,height,draw_ms,present_ms,total_ms,vertices";
    if (painted) {
        out << ",operation,edit_ms,pending,visible,draws,triangles,builds,reused,map_uploads,mesh_bytes,"
               "texture_bytes,target_bytes,index_bytes,uv_ms,layout_ms,decode_ms,upload_ms,encode_ms,submit_"
               "ms,fence_ms,cold_elapsed_ms";
    }
    out << '\n';
    const auto coldBegin = SDL_GetTicksNS();
    bool ready = false;
    const auto origin = camera;
    for (int i = painted ? -1 : 0; i < 121;) {
        // Sweep fixed world coordinates, keeping zoom and pan independent of generation and frame rate.
        const auto station = painted && (i == 36 || i == 60 || i == 90) ? i - 1 : i;
        camera.center.x = origin.center.x + 4. * std::sin(station * .08);
        camera.zoom = origin.zoom * (1. + .19 * std::sin(station * .11));
        const auto begin = SDL_GetTicksNS();
        const char* operation = i <= 0 ? "cold" : "navigate";
        double editMs = 0.;
        if (painted && i == 36) {
            options.appearance.light = {.69f, .54f, .48f};
            operation = "light";
        } else if (painted && i == 60) {
            sampleLocalMaterial(camera);
            operation = "local-material";
        } else if (painted && i == 90 && !document.routes.empty()) {
            const auto found =
                std::find_if(document.routes.begin(), document.routes.end(),
                             [&](const auto& r) { return mineralSample && mineralSample->first == r.id; });
            const auto& route = found == document.routes.end() ? document.routes.front() : *found;
            if (!route.points.empty()) {
                const auto closest =
                    std::min_element(route.points.begin(), route.points.end(), [&](auto a, auto b) {
                        return std::abs(a.x - camera.center.x) < std::abs(b.x - camera.center.x);
                    });
                land.editHeight(route.id, size_t(closest - route.points.begin()), closest->y + .13);
                rebuildScene();
                operation = "local-height";
                editMs = double(SDL_GetTicksNS() - begin) / 1e6;
            }
        }
        checkSdl(SDL_SetRenderTarget(renderer, target.get()), "Select Full HD benchmark target");
        draw(graphics, camera, view, 1, true);
        checkSdl(SDL_SetRenderTarget(renderer, nullptr), "Restore benchmark window");
        checkSdl(SDL_RenderTexture(renderer, target.get(), nullptr, nullptr), "Composite Full HD frame");
        const auto encoded = SDL_GetTicksNS();
        checkSdl(SDL_RenderPresent(graphics.drawTarget()), "Present benchmark frame");
        const auto done = SDL_GetTicksNS();
        out << i << ',' << view.pixelWidth << ',' << view.pixelHeight << ',' << (encoded - begin) / 1e6 << ','
            << (done - encoded) / 1e6 << ',' << (done - begin) / 1e6 << ','
            << (painted ? materialStats.vertices : vertices.size());
        if (painted) {
            const auto& s = materialStats;
            const double cold = !ready && !s.pending ? double(done - coldBegin) / 1e6 : 0.;
            ready |= !s.pending;
            out << ',' << operation << ',' << editMs << ',' << s.pending << ',' << s.visible << ',' << s.draws
                << ',' << s.vertices / 3 << ',' << s.builds << ',' << s.reused << ',' << s.mapUploads << ','
                << s.meshBytes << ',' << s.textureBytes << ',' << s.targetBytes << ',' << s.indexBytes << ','
                << s.uvMs << ',' << s.layoutMs << ',' << s.decodeMs << ',' << s.uploadMs << ',' << s.encodeMs
                << ',' << s.submitMs << ',' << s.fenceMs << ',' << cold;
        }
        out << '\n';
        // Keep each asynchronous cold frame in the raw log. Begin the fixed navigation
        // workload only after the first visible painted frame, independent of machine speed.
        if (i != -1 || ready) {
            ++i;
        }
    }
}
} // namespace foundry
