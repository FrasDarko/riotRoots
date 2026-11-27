#include "lab.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace foundry {
namespace {
using riot::WorldPoint;
using riot::organic::Ring;
constexpr std::array<const char*, 9> names{"Asymmetric fork", "Cantilever column", "Open factory",
                                           "Vertical tower",  "Sloped bridge",     "Offset supports",
                                           "Reserved shaft",  "Unsupported decks", "Industrial hall"};
constexpr std::array<unsigned, 3> seeds{7, 37, 144};
struct Control {
    SDL_Keycode shortcut;
    const char* label;
    const char* help;
};
constexpr std::array<Control, 7> toolbar{
    {{SDLK_N, "Case", "Next case (N), or select A-I with keys 1-9."},
     {SDLK_S, "Seed", "S regenerates the case with seed 7, 37 or 144."},
     {SDLK_P, "Parts", "P shows individual casting outlines and their openings."},
     {SDLK_G, "Graph", "G traces each load path from its root to the deck."},
     {SDLK_M, "Mounts", "M marks all mounts, including unused candidates."},
     {SDLK_T, "Paths", "T shows authored paths. Drafts stay visible."},
     {SDLK_R, "Space", "R outlines the space construction must keep clear."}}};
constexpr int buttonWidth = 62;
void color(SDL_Renderer* renderer, SDL_Color value) {
    checkSdl(SDL_SetRenderDrawColor(renderer, value.r, value.g, value.b, value.a), "Set lab color");
}
void label(SDL_Renderer* renderer, float x, float y, const char* text) {
    checkSdl(SDL_RenderDebugText(renderer, x, y, text), "Draw lab label");
}
void fillSilhouette(SDL_Renderer* renderer, const std::vector<Ring>& rings, const riot::Camera& camera,
                    const riot::Viewport& view) {
    // Sample at pixel centers (row + 0.5). Include the upper endpoint and exclude the lower one
    // in drawable coordinates so a shared vertex contributes once when the contour crosses the row.
    std::vector<std::vector<double>> rows(view.pixelHeight);
    for (const auto& ring : rings) {
        for (size_t i = 0; i < ring.size(); ++i) {
            const auto a = camera.project(ring[i], view),
                       b = camera.project(ring[(i + 1) % ring.size()], view);
            const int first = std::max(0, int(std::ceil(std::min(a.y, b.y) - .5)));
            const int end = std::min(view.pixelHeight, int(std::ceil(std::max(a.y, b.y) - .5)));
            for (int row = first; row < end; ++row) {
                rows[row].push_back(a.x + (b.x - a.x) * (row + .5 - a.y) / (b.y - a.y));
            }
        }
    }
    // Pair all rings together by parity, so internal openings reveal the canvas.
    for (int row = 0; row < view.pixelHeight; ++row) {
        auto& edges = rows[row];
        std::sort(edges.begin(), edges.end());
        for (size_t i = 1; i < edges.size(); i += 2) {
            const double left = std::max(0., std::ceil(edges[i - 1] - .5)),
                         right = std::min(double(view.pixelWidth - 1), std::ceil(edges[i] - .5) - 1);
            if (left <= right) {
                checkSdl(SDL_RenderLine(renderer, float(left), float(row), float(right), float(row)),
                         "Fill organic silhouette");
            }
        }
    }
}
const char* reasonText(std::string_view reason) {
    if (reason == "no-anchor") {
        return "No eligible mounting point";
    }
    if (reason == "span") {
        return "Available bearings cannot span this deck";
    }
    if (reason == "reserved-deck") {
        return "Deck intersects reserved space";
    }
    if (reason == "reserved-support") {
        return "Support intersects reserved space";
    }
    if (reason == "shallow") {
        return "Insufficient height for a support";
    }
    return "Unresolved support";
}
} // namespace
OrganicLab::OrganicLab(int example, std::uint32_t seed)
    : exampleIndex(example), input(exampleInput(example, seed)), world(riot::organic::generate(input)) {}
void OrganicLab::select(int example, std::uint32_t seed) {
    if (example == exampleIndex && input.seed == seed) {
        return;
    }
    // Finish generation before replacing the input and its matching result. A failed request
    // leaves the previous selection available for inspection.
    auto next = exampleInput(example, seed);
    auto structure = riot::organic::generate(next);
    exampleIndex = example;
    input = std::move(next);
    world = std::move(structure);
}
void OrganicLab::fit(riot::Camera& camera, const riot::Viewport& view) const {
    double left = std::numeric_limits<double>::infinity(), right = -left, top = left, bottom = -left;
    auto include = [&](WorldPoint p) {
        left = std::min(left, p.x);
        right = std::max(right, p.x);
        top = std::min(top, p.y);
        bottom = std::max(bottom, p.y);
    };
    for (const auto& ring : world.contours) {
        for (auto p : ring) {
            include(p);
        }
    }
    for (const auto& path : world.gameplay) {
        for (auto p : path.points) {
            include(p);
        }
    }
    for (const auto& mount : input.anchors) {
        include(mount.position);
    }
    for (const auto& reservation : input.reservations) {
        const auto box = reservation.bounds;
        include({box.left, box.top});
        include({box.right, box.bottom});
    }
    // Drafts can have no contours. Include their authored extents and keep a margin for the toolbar.
    camera = {{(left + right) / 2, (top + bottom) / 2}, 1};
    camera.zoom = std::min(view.pixelWidth * .88 / std::max(1., right - left),
                           view.pixelHeight * .68 / std::max(1., bottom - top)) /
                  camera.pixelsPerMeter(view);
}
bool OrganicLab::key(SDL_Keycode shortcut, riot::Camera& camera, const riot::Viewport& view) {
    if (shortcut >= SDLK_1 && shortcut <= SDLK_9) {
        select(int(shortcut - SDLK_1), input.seed);
    } else if (shortcut == SDLK_N) {
        select((exampleIndex + 1) % 9, input.seed);
    } else if (shortcut == SDLK_S) {
        auto index = std::find(seeds.begin(), seeds.end(), input.seed) - seeds.begin();
        select(exampleIndex, seeds[(index + 1) % seeds.size()]);
    } else {
        switch (shortcut) {
        case SDLK_P:
            showParts = !showParts;
            return true;
        case SDLK_G:
            showGraph = !showGraph;
            return true;
        case SDLK_M:
            showMounts = !showMounts;
            return true;
        case SDLK_T:
            showPaths = !showPaths;
            return true;
        case SDLK_R:
            showReservations = !showReservations;
            return true;
        case SDLK_HOME:
            break;
        default:
            return false;
        }
    }
    fit(camera, view);
    return true;
}
SDL_Keycode OrganicLab::controlAt(riot::PixelPoint pixel, double scale) const {
    const double x = pixel.x / scale - 12, y = pixel.y / scale;
    if (x < 0 || x >= toolbar.size() * buttonWidth || y < 33 || y >= 54) {
        return 0;
    }
    return toolbar[size_t(x / buttonWidth)].shortcut;
}
void OrganicLab::draw(const Graphics& graphics, const riot::Camera& camera, const riot::Viewport& view,
                      float scale, bool help, SDL_Keycode hover) const {
    auto* renderer = graphics.drawTarget();
    color(renderer, {16, 25, 30, 255});
    checkSdl(SDL_RenderClear(renderer), "Clear organic laboratory");
    color(renderer, {148, 172, 172, 255});
    fillSilhouette(renderer, world.contours, camera, view);
    auto line = [&](WorldPoint a, WorldPoint b) {
        const auto start = camera.project(a, view), end = camera.project(b, view);
        checkSdl(SDL_RenderLine(renderer, float(start.x), float(start.y), float(end.x), float(end.y)),
                 "Draw metric overlay");
    };
    auto path = [&](const Ring& points, bool closed) {
        for (size_t i = 1; i < points.size(); ++i) {
            line(points[i - 1], points[i]);
        }
        if (closed && !points.empty()) {
            line(points.back(), points.front());
        }
    };
    if (showParts) {
        color(renderer, {245, 176, 106, 255});
        for (const auto& part : world.parts) {
            path(part.outline, true);
            for (const auto& hole : part.holes) {
                path(hole, true);
            }
        }
    }
    if (showGraph) {
        color(renderer, {102, 193, 255, 255});
        for (const auto& edge : world.graph.edges) {
            path(edge.points, false);
        }
    }
    if (showReservations) {
        color(renderer, {214, 154, 226, 255});
        for (const auto& reservation : input.reservations) {
            auto b = reservation.bounds;
            path({{b.left, b.top}, {b.right, b.top}, {b.right, b.bottom}, {b.left, b.bottom}}, true);
        }
    }
    for (size_t i = 0; i < world.gameplay.size(); ++i) {
        const auto& decision = world.decisions[i];
        if (showPaths || !decision.rejection.empty()) {
            color(renderer,
                  decision.rejection.empty() ? SDL_Color{137, 238, 178, 255} : SDL_Color{255, 134, 117, 255});
            path(world.gameplay[i].points, false);
            if (!decision.rejection.empty()) {
                const auto at = camera.project(world.gameplay[i].points.front(), view);
                label(renderer, float(at.x), float(at.y + 6), reasonText(decision.rejection));
            }
        }
    }
    if (showMounts) {
        color(renderer, {255, 207, 103, 255});
        for (const auto& mount : input.anchors) {
            const auto p = camera.project(mount.position, view);
            checkSdl(SDL_RenderLine(renderer, p.x - 5, p.y, p.x + 5, p.y) &&
                         SDL_RenderLine(renderer, p.x, p.y - 5, p.x, p.y + 5),
                     "Mark mounting point");
        }
    }
    checkSdl(SDL_SetRenderScale(renderer, scale, scale), "Scale lab interface");
    const float width = view.pixelWidth / scale, height = view.pixelHeight / scale;
    auto panel = [&](float x, float y, float w, float h) {
        SDL_FRect box{x, y, w, h};
        color(renderer, {30, 44, 51, 255});
        checkSdl(SDL_RenderFillRect(renderer, &box), "Draw lab panel");
        color(renderer, {228, 236, 234, 255});
    };
    panel(0, 0, width, 57);
    panel(0, height - 28, width, 28);
    checkSdl(SDL_RenderDebugTextFormat(renderer, 12, 12, "%c / %s   Seed %u", 'A' + exampleIndex,
                                       names[exampleIndex], input.seed),
             "Draw example name");
    label(renderer, width - 124, 12, "Controls [F1]");
    const std::array<bool, 7> active{false,      false,     showParts,       showGraph,
                                     showMounts, showPaths, showReservations};
    for (size_t i = 0; i < toolbar.size(); ++i) {
        color(renderer, active[i] ? SDL_Color{142, 236, 185, 255} : SDL_Color{222, 222, 218, 255});
        label(renderer, 12 + i * buttonWidth, 39, toolbar[i].label);
    }
    color(renderer, {214, 224, 222, 255});
    checkSdl(SDL_RenderDebugTextFormat(
                 renderer, 12, height - 19, "%zu/%zu decks built   %zu castings   %.1f px/m",
                 world.built.size(), world.gameplay.size(), world.parts.size(), camera.pixelsPerMeter(view)),
             "Draw generation status");
    if (help) {
        panel(8, 60, std::min(600.f, width - 16), 166);
        for (size_t i = 0; i < toolbar.size(); ++i) {
            label(renderer, 16, 69 + 16 * i, toolbar[i].help);
        }
        label(renderer, 16, 185, "Middle drag / arrows: pan. Wheel: zoom at pointer.");
        label(renderer, 16, 201, "Home: fit case. F1: help. Esc: close.");
    } else if (hover) {
        const auto it = std::find_if(toolbar.begin(), toolbar.end(),
                                     [&](const auto& item) { return item.shortcut == hover; });
        if (it != toolbar.end()) {
            panel(8, 60, std::min(590.f, width - 16), 26);
            label(renderer, 16, 69, it->help);
        }
    }
    checkSdl(SDL_SetRenderScale(renderer, 1, 1), "Restore drawable coordinates");
}
} // namespace foundry
