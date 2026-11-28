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
constexpr std::array views{"Silhouette", "Walking lines", "Diagnostics", "Neutral collision"};
constexpr std::array viewHints{
    "Show rock masses and the darker inner walls of recesses.",
    "Show only the exact open lines authored by the designer.",
    "Show walking lines, support contacts, protected space, through openings and unresolved owners.",
    "Show the exact neutral collision segments and endpoints without decorative rock."};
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
            "E: extend deep bedrock, taper branch contacts and inspect the walking surface in metres."};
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
    if (options.variation == riot::terrain::Variation::Refined) {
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
    if (changed) {
        land.update(document, options.style, options.seed, options.variation);
    }
    if (showWhy) {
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
void TerrainLab::draw(const Graphics& graphics, riot::Camera& camera, const riot::Viewport& view, float scale,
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
    if (diagnostics || options.view == TerrainView::Silhouette) {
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
    if (options.proxy && options.variation == riot::terrain::Variation::Refined &&
        (diagnostics || options.view == TerrainView::Silhouette)) {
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
    if (options.view != TerrainView::Silhouette) {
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
    ui.finish();
}
void TerrainLab::benchmark(Graphics& graphics, riot::Camera camera, const riot::Viewport&) {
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
    out << "sample,width,height,draw_ms,present_ms,total_ms,vertices\n";
    const auto origin = camera;
    for (int i = 0; i < 121; ++i) {
        // Sweep fixed world coordinates, keeping zoom and pan independent of generation and frame rate.
        camera.center.x = origin.center.x + 4. * std::sin(i * .08);
        camera.zoom = origin.zoom * (1. + .19 * std::sin(i * .11));
        const auto begin = SDL_GetTicksNS();
        checkSdl(SDL_SetRenderTarget(renderer, target.get()), "Select Full HD benchmark target");
        draw(graphics, camera, view, 1, true);
        checkSdl(SDL_SetRenderTarget(renderer, nullptr), "Restore benchmark window");
        checkSdl(SDL_RenderTexture(renderer, target.get(), nullptr, nullptr), "Composite Full HD frame");
        const auto encoded = SDL_GetTicksNS();
        checkSdl(SDL_RenderPresent(graphics.drawTarget()), "Present benchmark frame");
        const auto done = SDL_GetTicksNS();
        out << i << ',' << view.pixelWidth << ',' << view.pixelHeight << ',' << (encoded - begin) / 1e6 << ','
            << (done - encoded) / 1e6 << ',' << (done - begin) / 1e6 << ',' << vertices.size() << '\n';
    }
}
} // namespace foundry
