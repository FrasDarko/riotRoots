#include "levelEditor.hpp"
#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <limits>
#include <sstream>
namespace foundry {
namespace {
using riot::WorldPoint;
using riot::organic::Ring;
struct Button {
    SDL_Keycode key;
    const char* label;
    const char* tip;
};
constexpr std::array buttons{
    Button{SDLK_V, "Select V",
           "Click a surface. Drag its line to move it or a vertex to reshape it. Delete removes it."},
    Button{SDLK_P, "Surface P",
           "Click vertices from left to right. Enter finishes the surface. Escape cancels."},
    Button{SDLK_A, "Anchor A",
           "Click the physical mounting point below a deck. Each click adds one real bearing."},
    Button{SDLK_R, "Reserve R",
           "Drag opposite corners of a space that must stay clear of decks and supports."},
    Button{SDLK_S, "Seed S", "Enter the unsigned 32-bit seed for procedural generation."},
    Button{SDLK_W, "Why? W",
           "Show the selected surface's actual decision and bearings. Tab pages retained fields."},
    Button{SDLK_Z, "Undo Z", "Restore the previous authored document and its procedural result."},
    Button{SDLK_Y, "Redo Y", "Reapply the last undone edit."},
    Button{SDLK_N, "New N", "Start an empty metric level."},
    Button{SDLK_O, "Open O", "Enter a path to a version 3 Foundry document."},
    Button{SDLK_F2, "Save F2", "Write authored data and retained fields. Shift+F2 chooses a different path."},
    Button{SDLK_F1, "Help F1", "Show shortcuts, tool instructions and camera controls."},
    Button{SDLK_M, "View M",
           "Cycle lit paint, silhouette, coverage by material, albedo, 0.1 m UV cells, world normals, "
           "height, roughness and brass mask."},
    Button{SDLK_L, "Light L", "Move the preview light between upper left, upper right and grazing left."},
    Button{SDLK_G, "Guides G",
           "Toggle construction guides (graph with Why?), deck lines, anchors and reserved spaces. Rejected "
           "paths and active edits stay visible."},
    Button{SDLK_H, "Relief H",
           "Toggle normal and height map relief. Profile steps retain their machined slopes."}};
constexpr std::array<std::array<float, 3>, 3> lights{
    {{-.65f, -.61f, .55f}, {.65f, -.61f, .55f}, {-.93f, .17f, .32f}}};
constexpr std::array lightNames{"upper left", "upper right", "grazing left"};
constexpr int buttonWidth = 80, rowHeight = 26;
int columns(const riot::Viewport& view, float scale) {
    return std::max(1, int(view.pixelWidth / scale) / buttonWidth);
}
int toolbarHeight(const riot::Viewport& view, float scale) {
    return (int(buttons.size()) + columns(view, scale) - 1) / columns(view, scale) * rowHeight;
}
int buttonAt(riot::PixelPoint p, const riot::Viewport& view, float scale) {
    if (p.x < 0 || p.y < 0 || p.y >= toolbarHeight(view, scale) * scale) {
        return -1;
    }
    int col = int(p.x / scale) / buttonWidth;
    int index = int(p.y / scale) / rowHeight * columns(view, scale) + col;
    return col < columns(view, scale) && index < int(buttons.size()) ? index : -1;
}
double distance(WorldPoint a, WorldPoint b) {
    return std::hypot(a.x - b.x, a.y - b.y);
}
double segmentDistance(WorldPoint p, WorldPoint a, WorldPoint b) {
    const auto dx = b.x - a.x, dy = b.y - a.y;
    const double t = std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / (dx * dx + dy * dy), 0., 1.);
    return distance(p, {a.x + t * dx, a.y + t * dy});
}
} // namespace
LevelEditor::LevelEditor(const char* filename) {
    if (filename) {
        file = filename;
        session.replace(riot::LevelDocument::load(file));
        message = "Opened " + file.filename().string() +
                  (session.document().retainedFields().empty() ? "" : "  |  Why? lists preserved fields");
    }
}
void LevelEditor::cancelGesture() {
    draft.clear();
    vertex.reset();
    dragging = false;
}
bool LevelEditor::confirm(std::string requested) {
    if (!session.dirty() || confirmation == requested) {
        confirmation.clear();
        return true;
    }
    confirmation = std::move(requested);
    message = "Unsaved changes. Repeat " + confirmation + " to discard them, or save first.";
    return false;
}
void LevelEditor::selectAt(WorldPoint point, double tolerance) {
    selected.clear();
    vertex.reset();
    double best = tolerance;
    for (const auto& path : session.document().authored.paths) {
        for (size_t i = 1; i < path.points.size(); ++i) {
            const auto d = segmentDistance(point, path.points[i - 1], path.points[i]);
            if (d <= best) {
                best = d;
                selected = path.id;
                draft = path.points;
            }
        }
    }
    if (selected.empty()) {
        return;
    }
    // Prefer a handle on the selected line over a translation within the same hit radius.
    best = tolerance;
    for (size_t i = 0; i < draft.size(); ++i) {
        auto d = distance(point, draft[i]);
        if (d <= best) {
            best = d;
            vertex = i;
        }
    }
    origin = point;
    dragging = true;
}
Ring LevelEditor::preview() const {
    auto points = draft;
    for (size_t i = 0; i < points.size(); ++i) {
        if (!vertex || i == *vertex) {
            points[i].x += pointer.x - origin.x;
            points[i].y += pointer.y - origin.y;
        }
    }
    return points;
}
void LevelEditor::fit(riot::Camera& camera, const riot::Viewport& view) const {
    double left = std::numeric_limits<double>::infinity(), right = -left, top = left, bottom = right;
    auto include = [&](WorldPoint p) {
        left = std::min(left, p.x);
        right = std::max(right, p.x);
        top = std::min(top, p.y);
        bottom = std::max(bottom, p.y);
    };
    for (const auto& path : session.document().authored.paths) {
        for (auto p : path.points) {
            include(p);
        }
    }
    for (const auto& a : session.document().authored.anchors) {
        include(a.position);
    }
    for (const auto& a : session.document().moduleMounts()) {
        include(a.position);
    }
    for (const auto& b : session.document().beds) {
        include({b.left, b.top});
        include({b.right, b.top});
    }
    for (const auto& r : session.document().authored.reservations) {
        include({r.bounds.left, r.bounds.top});
        include({r.bounds.right, r.bounds.bottom});
    }
    camera = {{0, 0}, .25};
    if (std::isfinite(left)) {
        camera = {{(left + right) / 2, (top + bottom) / 2}, 1};
        camera.zoom = std::min(view.pixelWidth * .85 / std::max(2., right - left),
                               view.pixelHeight * .68 / std::max(2., bottom - top)) /
                      camera.pixelsPerMeter(view);
    }
}
void LevelEditor::accept(SDL_Window* window, riot::Camera& camera, const riot::Viewport& view) {
    if (prompt == Prompt::Seed) {
        std::uint32_t seed{};
        auto [end, error] = std::from_chars(input.data(), input.data() + input.size(), seed);
        if (input.empty() || error != std::errc{} || end != input.data() + input.size()) {
            throw std::invalid_argument("Enter a whole number from 0 to 4294967295");
        }
        session.setSeed(seed);
        editName = "seed";
        message = "Seed changed";
    } else if (prompt == Prompt::Open) {
        auto loaded = riot::LevelDocument::load(input);
        session.replace(std::move(loaded));
        deferredEdit = nullptr;
        file = input;
        selected.clear();
        fit(camera, view);
        message = "Opened " + file.filename().string() +
                  (session.document().retainedFields().empty() ? "" : "  |  Why? lists preserved fields");
    } else if (prompt == Prompt::Save) {
        session.document().save(input);
        session.markSaved();
        file = input;
        message = "Saved " + file.filename().string();
    }
    prompt = Prompt::None;
    SDL_StopTextInput(window);
}
void LevelEditor::action(SDL_Keycode key, SDL_Window* window, riot::Camera& camera,
                         const riot::Viewport& view) {
    // Inspection is transient: changing a light or a diagnostic during a gesture preserves its draft.
    if (key == SDLK_M) {
        appearance.view =
            static_cast<riot::paint::View>((int(appearance.view) + 1) % int(riot::paint::View::Count));
        message = riot::paint::viewName(appearance.view);
        return;
    }
    if (key == SDLK_L) {
        lightIndex = (lightIndex + 1) % lights.size();
        appearance.light = lights[lightIndex];
        message = std::string("Preview light: ") + lightNames[lightIndex];
        return;
    }
    if (key == SDLK_G) {
        overlays = !overlays;
        message = overlays ? "Structural guides visible" : "Structural guides hidden";
        return;
    }
    if (key == SDLK_H) {
        appearance.relief = 1 - appearance.relief;
        message = appearance.relief ? "Material relief enabled" : "Material relief disabled";
        return;
    }
    if (key == SDLK_RETURN && tool == Tool::Surface) {
        selected = session.addSurface(draft);
        editName = "draw";
        cancelGesture();
        message = "Surface committed";
        return;
    }
    if (key == SDLK_ESCAPE) {
        cancelGesture();
        confirmation.clear();
        help = false;
        message = "Gesture cancelled";
        return;
    }
    if (key != SDLK_W && key != SDLK_TAB && key != SDLK_F1 && key != SDLK_HOME) {
        cancelGesture();
    }
    if (key != SDLK_N && key != SDLK_O) {
        confirmation.clear();
    }
    switch (key) {
    case SDLK_V:
        tool = Tool::Select;
        message = buttons[0].tip;
        break;
    case SDLK_P:
        tool = Tool::Surface;
        message = buttons[1].tip;
        break;
    case SDLK_A:
        tool = Tool::Anchor;
        message = buttons[2].tip;
        break;
    case SDLK_R:
        tool = Tool::Reserve;
        message = buttons[3].tip;
        break;
    case SDLK_W:
        why = !why;
        fieldPage = 0;
        break;
    case SDLK_TAB:
        ++fieldPage;
        break;
    case SDLK_F1:
        help = !help;
        break;
    case SDLK_HOME:
        fit(camera, view);
        break;
    case SDLK_DELETE:
        session.erase(selected);
        selected.clear();
        editName = "delete";
        message = "Surface removed";
        break;
    case SDLK_Z:
        if (session.undo()) {
            editName = "undo";
            message = "Edit undone";
        } else {
            message = "No earlier edit";
        }
        break;
    case SDLK_Y:
        if (session.redo()) {
            editName = "redo";
            message = "Edit restored";
        } else {
            message = "No later edit";
        }
        break;
    case SDLK_N:
        if (confirm("New")) {
            session.replace({});
            deferredEdit = nullptr;
            selected.clear();
            file.clear();
            fit(camera, view);
            message = "Empty document";
        }
        break;
    case SDLK_O:
        if (confirm("Open")) {
            prompt = Prompt::Open;
            input.clear();
        }
        break;
    case SDLK_F2:
        if (file.empty() || (SDL_GetModState() & SDL_KMOD_SHIFT)) {
            prompt = Prompt::Save;
            input = file.string();
        } else {
            session.document().save(file);
            session.markSaved();
            message = "Saved " + file.filename().string();
        }
        break;
    case SDLK_S:
        prompt = Prompt::Seed;
        input.clear();
        break;
    }
    if (prompt != Prompt::None) {
        checkSdl(SDL_StartTextInput(window), "Start text input");
    }
}
bool LevelEditor::event(const SDL_Event& e, riot::Camera& camera, const riot::Viewport& view, float scale,
                        SDL_Window* window) {
    try {
        if (e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED || e.type == SDL_EVENT_QUIT) {
            return !confirm("Close");
        }
        if (e.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
            cancelGesture();
            return false;
        }
        if (prompt != Prompt::None) {
            if (e.type == SDL_EVENT_TEXT_INPUT) {
                input += e.text.text;
            }
            if (e.type == SDL_EVENT_KEY_DOWN) {
                if (e.key.key == SDLK_RETURN) {
                    editStart = SDL_GetTicksNS();
                    accept(window, camera, view);
                } else if (e.key.key == SDLK_ESCAPE) {
                    prompt = Prompt::None;
                    SDL_StopTextInput(window);
                } else if (e.key.key == SDLK_A && (e.key.mod & SDL_KMOD_CTRL)) {
                    input.clear();
                } else if (e.key.key == SDLK_BACKSPACE && !input.empty()) {
                    // Remove a whole UTF-8 code point from the filename.
                    size_t i = input.size() - 1;
                    while (i > 0 && (static_cast<unsigned char>(input[i]) & 0xc0) == 0x80) {
                        --i;
                    }
                    input.erase(i);
                }
            }
            return true;
        }
        // An auto-repeating Escape must not count as a second request to discard unsaved work.
        if (e.type == SDL_EVENT_KEY_DOWN && e.key.repeat && e.key.key == SDLK_ESCAPE) {
            return true;
        }
        if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) {
            auto key = e.key.key;
            if ((e.key.mod & SDL_KMOD_CTRL) && key == SDLK_S) {
                key = SDLK_F2;
            }
            if ((e.key.mod & SDL_KMOD_CTRL) && (e.key.mod & SDL_KMOD_SHIFT) && key == SDLK_Z) {
                key = SDLK_Y;
            }
            if (key == SDLK_ESCAPE && draft.empty() && !help && !dragging) {
                return !confirm("Close");
            }
            if (key == SDLK_RETURN || key == SDLK_HOME || key == SDLK_DELETE || key == SDLK_ESCAPE ||
                key == SDLK_TAB ||
                std::any_of(buttons.begin(), buttons.end(), [&](const auto& b) { return b.key == key; })) {
                editStart = SDL_GetTicksNS();
                action(key, window, camera, view);
                return true;
            }
        }
        if (e.type == SDL_EVENT_MOUSE_MOTION) {
            pointer = camera.unproject(view.toPixels(e.motion.x, e.motion.y), view);
            return false;
        }
        if ((e.type != SDL_EVENT_MOUSE_BUTTON_DOWN && e.type != SDL_EVENT_MOUSE_BUTTON_UP) ||
            e.button.button != SDL_BUTTON_LEFT) {
            return false;
        }
        const auto pixel = view.toPixels(e.button.x, e.button.y);
        pointer = camera.unproject(pixel, view);
        editStart = SDL_GetTicksNS();
        if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
            int hit = buttonAt(pixel, view, scale);
            if (hit >= 0) {
                action(buttons[hit].key, window, camera, view);
                return true;
            }
            if (pixel.y < toolbarHeight(view, scale) * scale || pixel.y >= view.pixelHeight - 42 * scale) {
                return true;
            }
            confirmation.clear();
            help = false;
            switch (tool) {
            case Tool::Select:
                cancelGesture();
                selectAt(pointer, 9 * scale / camera.pixelsPerMeter(view));
                break;
            case Tool::Surface:
                if (draft.empty() || pointer.x - draft.back().x >= riot::minimumPointSpacingM) {
                    draft.push_back(pointer);
                } else {
                    message = "Place the next vertex to the right";
                }
                break;
            case Tool::Anchor:
                session.addAnchor(pointer);
                editName = "anchor";
                message = "Explicit bearing added";
                break;
            case Tool::Reserve:
                origin = pointer;
                dragging = true;
                break;
            }
        } else if (dragging) {
            dragging = false;
            if (tool == Tool::Select && distance(origin, pointer) > 1e-9) {
                session.reshape(selected, preview());
                editName = "reshape";
                message = "Surface reshaped";
            }
            if (tool == Tool::Reserve) {
                session.reserve({std::min(origin.x, pointer.x), std::max(origin.x, pointer.x),
                                 std::min(origin.y, pointer.y), std::max(origin.y, pointer.y)});
                editName = "reserve";
                message = "Space protected";
            }
            cancelGesture();
        }
        return true;
    } catch (const std::exception& error) {
        message = error.what();
        return true;
    }
}
void LevelEditor::presented(double frameMs, bool trace) {
    if (editName) {
        deferredEdit = renderStats.pending ? editName : nullptr;
        deferredStart = editStart;
    }
    if (deferredEdit && !renderStats.pending && renderStats.visible &&
        appearance.view == riot::paint::View::Lit) {
        if (trace) {
            SDL_Log("full_edit=%s total_ms=%.4f", deferredEdit,
                    double(SDL_GetTicksNS() - deferredStart) / 1e6);
        }
        deferredEdit = nullptr;
    }
    if (editName && trace) {
        const auto& s = session.stats();
        SDL_Log("edit=%s generated=%zu reused=%zu document_ms=%.4f dependency_ms=%.4f generation_ms=%.4f "
                "union_ms=%.4f visualization_ms=%.4f total_ms=%.4f paint_ready=%d",
                editName, s.generated, s.reused, session.documentMs(), s.dependencyMs, s.generationMs,
                s.unionMs, frameMs, double(SDL_GetTicksNS() - editStart) / 1e6, !renderStats.pending);
    }
    if (trace && (editName || dragging || renderStats.mapUploads)) {
        SDL_Log("material=%s mask_ms=%.4f uv_ms=%.4f decode_ms=%.4f upload_ms=%.4f submit_ms=%.4f "
                "display_ms=%.4f builds=%zu reuse=%zu visible=%zu draws=%zu texture_uploads=%zu",
                editName ? editName : (dragging ? "drag" : "maps"), renderStats.maskMs, renderStats.uvMs,
                renderStats.decodeMs, renderStats.uploadMs, renderStats.frameMs, frameMs, renderStats.builds,
                renderStats.reused, renderStats.visible, renderStats.draws, renderStats.mapUploads);
    }
    editName = nullptr;
}
void LevelEditor::draw(Graphics& graphics, const riot::Camera& camera, const riot::Viewport& view,
                       float scale, riot::PixelPoint cursor) {
    auto* renderer = graphics.drawTarget();
    color(renderer, {18, 27, 33, 255});
    checkSdl(SDL_RenderClear(renderer), "Clear canvas");
    auto line = [&](WorldPoint a, WorldPoint b) {
        const auto p = camera.project(a, view), q = camera.project(b, view);
        checkSdl(SDL_RenderLine(renderer, p.x, p.y, q.x, q.y), "Draw metric line");
    };
    auto pathLine = [&](const Ring& ring) {
        for (size_t i = 1; i < ring.size(); ++i) {
            line(ring[i - 1], ring[i]);
        }
    };
    auto rect = [&](WorldPoint a, WorldPoint b) {
        line(a, {b.x, a.y});
        line({b.x, a.y}, b);
        line(b, {a.x, b.y});
        line({a.x, b.y}, a);
    };
    auto mark = [&](WorldPoint p) {
        const double r = 5 * scale / camera.pixelsPerMeter(view);
        line({p.x - r, p.y}, {p.x + r, p.y});
        line({p.x, p.y - r}, {p.x, p.y + r});
    };
    const auto lo = camera.unproject({0, 0}, view),
               hi = camera.unproject({double(view.pixelWidth), double(view.pixelHeight)}, view);
    // Choose a metric grid decade that stays legible at any fit or zoom, including imported levels.
    const auto grid = std::pow(10., std::ceil(std::log10(36 * scale / camera.pixelsPerMeter(view))));
    color(renderer, {37, 49, 55, 255});
    for (auto x = std::ceil(lo.x / grid) * grid; x <= hi.x; x += grid) {
        line({x, lo.y}, {x, hi.y});
    }
    for (auto y = std::ceil(lo.y / grid) * grid; y <= hi.y; y += grid) {
        line({lo.x, y}, {hi.x, y});
    }
    const auto& doc = session.document();
    auto* painter = graphics.materialRenderer();
    if (painter && doc.versions.assets == "slikarski-c-1") {
        if (sceneRevision != session.currentRevision()) {
            scene.clear();
            scene.reserve(session.islands().assemblies().size());
            for (const auto& [id, assembly] : session.islands().assemblies()) {
                auto settings = doc.settings.find(id);
                scene.push_back({assembly.world, settings != doc.settings.end() && settings->second.rear});
            }
            sceneRevision = session.currentRevision();
        }
        renderStats = painter->draw(scene, camera, view, appearance);
    } else if (painter) {
        // Unsupported retained asset versions are still editable without presenting another set as theirs.
        scene.clear();
        sceneRevision.reset();
        renderStats = painter->draw({}, camera, view, appearance);
        painter = nullptr;
    }
    size_t built = 0;
    std::string decision = "Select a surface to inspect its support decision.";
    std::string bearings;
    for (const auto& [id, assembly] : session.islands().assemblies()) {
        const auto& world = *assembly.world;
        color(renderer, {110, 140, 142, 255});
        if (!painter) {
            fillSilhouette(renderer, world.contours, camera, view);
        }
        if (overlays && why) {
            color(renderer, {150, 174, 182, 255});
            for (const auto& edge : world.graph.edges) {
                pathLine(edge.points);
            }
        }
        built += world.built.size();
        for (size_t i = 0; i < world.decisions.size(); ++i) {
            const auto& d = world.decisions[i];
            const auto& path = world.gameplay[i];
            color(renderer,
                  d.rejection.empty() ? SDL_Color{143, 236, 181, 255} : SDL_Color{255, 147, 121, 255});
            if (overlays || !d.rejection.empty()) {
                pathLine(path.points);
            }
            if (!d.rejection.empty()) {
                auto at = camera.project(path.points.front(), view);
                label(renderer, at.x, at.y + 7, reasonText(d.rejection));
            }
            if (d.pathId == selected) {
                decision =
                    riot::idText(d.pathId) + "  |  " +
                    (d.rejection.empty() ? "Built with " + std::to_string(d.contacts) + " deck bearings"
                                         : std::string(reasonText(d.rejection)) + " [" + d.rejection + "]");
                for (const auto& anchor : d.anchors) {
                    if (!bearings.empty()) {
                        bearings += ", ";
                    }
                    bearings += riot::idText(anchor);
                }
            }
        }
    }
    if (overlays) {
        color(renderer, {232, 191, 102, 255});
        for (const auto& a : doc.authored.anchors) {
            mark(a.position);
        }
        for (const auto& a : doc.moduleMounts()) {
            mark(a.position);
        }
        for (const auto& bed : doc.beds) {
            line({bed.left, bed.top}, {bed.right, bed.top});
        }
        color(renderer, {194, 138, 219, 255});
        for (const auto& r : doc.authored.reservations) {
            rect({r.bounds.left, r.bounds.top}, {r.bounds.right, r.bounds.bottom});
        }
    }
    if (tool == Tool::Reserve && dragging) {
        rect(origin, pointer);
    }
    for (const auto& path : doc.authored.paths) {
        if (path.id == selected) {
            color(renderer, {255, 221, 150, 255});
            pathLine(path.points);
            for (auto q : path.points) {
                mark(q);
            }
        }
    }
    color(renderer, {160, 216, 248, 255});
    if (tool == Tool::Select && dragging) {
        pathLine(preview());
    }
    if (tool == Tool::Surface && !draft.empty()) {
        pathLine(draft);
        line(draft.back(), pointer);
        for (auto q : draft) {
            mark(q);
        }
    }
    checkSdl(SDL_SetRenderScale(renderer, scale, scale), "Scale editor interface");
    const float width = view.pixelWidth / scale, height = view.pixelHeight / scale;
    const int header = toolbarHeight(view, scale), cols = columns(view, scale);
    auto panel = [&](float x, float y, float w, float h) {
        SDL_FRect box{x, y, w, h};
        color(renderer, {30, 45, 51, 255});
        checkSdl(SDL_RenderFillRect(renderer, &box), "Draw interface panel");
        color(renderer, {224, 234, 229, 255});
    };
    panel(0, 0, width, header);
    for (size_t i = 0; i < buttons.size(); ++i) {
        color(renderer, i == size_t(tool) || (buttons[i].key == SDLK_W && why)
                            ? SDL_Color{146, 246, 184, 255}
                            : SDL_Color{222, 228, 224, 255});
        label(renderer, 6 + int(i) % cols * buttonWidth, 9 + int(i) / cols * rowHeight, buttons[i].label);
    }
    panel(0, height - 42, width, 42);
    std::ostringstream gridLabel;
    gridLabel << grid;
    const auto summary =
        std::string(session.dirty() ? "* " : "") + (file.empty() ? "Untitled" : file.filename().string()) +
        "  |  Seed " + std::to_string(doc.authored.seed) + "  |  Built " + std::to_string(built) + "/" +
        std::to_string(doc.authored.paths.size()) + "  |  Grid " + gridLabel.str() + " m  |  " +
        (painter ? (renderStats.pending ? std::string("Loading materials")
                                        : std::string(riot::paint::viewName(appearance.view))) +
                       " / " + lightNames[lightIndex]
                 : (doc.versions.assets == "slikarski-c-1" ? "Software silhouette"
                                                           : "Silhouette / unsupported material version"));
    label(renderer, 8, height - 34, summary.c_str());
    int hover = buttonAt(cursor, view, scale);
    auto textRows = [&](std::string text) {
        std::vector<std::string> rows;
        const size_t count = std::max(1, int((width - 24) / 8));
        while (text.size() > count) {
            auto split = text.rfind(' ', count);
            if (split == std::string::npos || !split) {
                split = count;
            }
            rows.push_back(text.substr(0, split));
            text.erase(0, split + (text[split] == ' '));
        }
        rows.push_back(std::move(text));
        return rows;
    };
    const auto footer = hover >= 0 ? buttons[hover].tip : message;
    if (hover >= 0 && textRows(footer).size() > 1) {
        const auto rows = textRows(footer);
        panel(0, height - 42 - rows.size() * 13, width, rows.size() * 13);
        for (size_t i = 0; i < rows.size(); ++i) {
            label(renderer, 8, height - 40 - (rows.size() - i) * 13, rows[i].c_str());
        }
    }
    label(renderer, 8, height - 17, footer.c_str());
    std::vector<std::string> rows;
    auto add = [&](const std::string& text) {
        auto wrapped = textRows(text);
        rows.insert(rows.end(), wrapped.begin(), wrapped.end());
    };
    if (prompt != Prompt::None) {
        add(prompt == Prompt::Open   ? "Open level (UTF-8 path)"
            : prompt == Prompt::Save ? "Save level as (UTF-8 path)"
                                     : "Procedural seed (0 to 4294967295)");
        add(input + "_");
        add("Enter accepts. Escape cancels. Ctrl+A clears the field.");
        add(message);
    } else if (help) {
        for (const auto& b : buttons) {
            add(std::string(b.label) + "  " + b.tip);
        }
        add("Middle drag or arrows pan. Wheel zooms at the pointer. Home fits the document.");
    } else if (why) {
        add(decision);
        if (!bearings.empty()) {
            add("Mounts: " + bearings);
        }
        if (!doc.retainedFields().empty()) {
            const size_t i = fieldPage % doc.retainedFields().size();
            add("Preserved field " + std::to_string(i + 1) + "/" +
                std::to_string(doc.retainedFields().size()) + " (Tab): " + doc.retainedFields()[i]);
        }
    }
    if (!rows.empty()) {
        panel(0, header, width, rows.size() * 13 + 12);
        for (size_t i = 0; i < rows.size(); ++i) {
            label(renderer, 8, header + 6 + i * 13, rows[i].c_str());
        }
    }
    checkSdl(SDL_SetRenderScale(renderer, 1, 1), "Restore drawable coordinates");
}
} // namespace foundry
