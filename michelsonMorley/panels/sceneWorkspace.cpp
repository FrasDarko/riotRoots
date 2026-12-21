// The Scene workspace (05, 09): the scene document's commands, the starting scenes, the Preview Scene tree
// and the library on the left; the Inspector of the selected instance, obstacle, light, fog, camera or of
// the scene on the right; the scene-level timeline at the bottom; the viewport tools (select, move, rotate,
// scale, add obstacle) with their handles and rubber band; the preview controls of the scene (Obstacles,
// R-HRC occlusion, Inspect Lighting or Replay Scene for paused edits) above the viewport.
//
// Every edit is a studio command on a copy of the scene read from the document's working text, written
// back with writeScene: one history entry per command; a drag is one live edit (Esc restores). The rules
// (what a drag makes, group moves, what an edit reaches) are in studio/sceneEdit.hpp with their tests.
#include "app/workbench.hpp"
#include "panels/panels.hpp"
#include "panels/style.hpp"
#include "studio/effectModel.hpp"
#include "studio/sceneEdit.hpp"
#include "view/fileDialogs.hpp"

#include "prkos/aether/frame.hpp"

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <set>

namespace michelsonMorley {
namespace aether = prkos::aether;
namespace {
constexpr const char* workspaceName = "Scene";
constexpr double degree = 3.14159265358979323846 / 180;

void report(Workbench& bench, const EditOutcome& outcome) {
    if (!outcome.ok && !outcome.error.empty()) {
        bench.note(outcome.error, Message::Level::Warning);
    }
}

std::string formatNumber(double v) {
    char text[32];
    std::snprintf(text, sizeof text, "%.4g", v);
    return text;
}

const char* kindLabel(SceneItemKind kind) {
    switch (kind) {
    case SceneItemKind::Scene:
        return "Scene";
    case SceneItemKind::Instance:
        return "Instance";
    case SceneItemKind::Obstacle:
        return "Obstacle";
    case SceneItemKind::Light:
        return "Light";
    case SceneItemKind::Fog:
        return "Fog";
    case SceneItemKind::Camera:
        return "Camera";
    }
    return "?";
}

const char* shapeTitle(ShapeKind kind) {
    switch (kind) {
    case ShapeKind::Block:
        return "Block";
    case ShapeKind::SlitWall:
        return "Slit Wall";
    case ShapeKind::Disc:
        return "Disc / column";
    case ShapeKind::Segment:
        return "Segment";
    case ShapeKind::Polygon:
        return "Polygon";
    case ShapeKind::Grating:
        return "Grating";
    }
    return "?";
}

constexpr ShapeKind shapeOrder[] = {ShapeKind::Block,   ShapeKind::SlitWall, ShapeKind::Disc,
                                    ShapeKind::Segment, ShapeKind::Polygon,  ShapeKind::Grating};

/// The plane point under a window position, also off the picture (a drag that leaves it goes on).
WorldPoint planeAt(const ViewportFrame& frame, ImVec2 at) {
    const aether::PlaneRect& a = frame.map.area;
    if (frame.fit.width <= 0 || frame.fit.height <= 0) {
        return {};
    }
    return {a.left + (at.x - frame.fit.left) / frame.fit.width * a.width(),
            a.top + (at.y - frame.fit.top) / frame.fit.height * a.height()};
}

float distance(ImVec2 a, ImVec2 b) {
    return std::hypot(a.x - b.x, a.y - b.y);
}

void dashedLine(ImDrawList* draw, ImVec2 a, ImVec2 b, ImU32 colour, float dash = 6) {
    const float length = distance(a, b);
    if (length < 1) {
        return;
    }
    const ImVec2 d{(b.x - a.x) / length, (b.y - a.y) / length};
    for (float t = 0; t < length; t += 2 * dash) {
        const float e = std::min(length, t + dash);
        draw->AddLine({a.x + d.x * t, a.y + d.y * t}, {a.x + d.x * e, a.y + d.y * e}, colour);
    }
}

void dashedRect(ImDrawList* draw, ImVec2 a, ImVec2 b, ImU32 colour) {
    dashedLine(draw, a, {b.x, a.y}, colour);
    dashedLine(draw, {b.x, a.y}, b, colour);
    dashedLine(draw, b, {a.x, b.y}, colour);
    dashedLine(draw, {a.x, b.y}, a, colour);
}

/// One solid part's outline (and fill, when given) over the picture.
void drawPart(const ViewportFrame& frame, const SolidPart& part, ImU32 colour, float thickness,
              ImU32 fill = 0) {
    if (part.points.empty()) {
        return;
    }
    ImDrawList* draw = frame.draw;
    const float perMetre = float(frame.unitsPerMetre());
    switch (part.kind) {
    case PartKind::Quad:
    case PartKind::Polygon: {
        std::vector<ImVec2> points;
        for (const WorldPoint& p : part.points) {
            points.push_back(frame.toPanel(p));
        }
        if (fill != 0 && part.kind == PartKind::Quad) {
            draw->AddConvexPolyFilled(points.data(), int(points.size()), fill);
        }
        draw->AddPolyline(points.data(), int(points.size()), colour, ImDrawFlags_Closed, thickness);
        break;
    }
    case PartKind::Disc: {
        const ImVec2 c = frame.toPanel(part.points[0]);
        const float r = std::max(1.f, float(part.radiusM) * perMetre);
        if (fill != 0) {
            draw->AddCircleFilled(c, r, fill);
        }
        draw->AddCircle(c, r, colour, 0, thickness);
        break;
    }
    case PartKind::Capsule: {
        if (part.points.size() < 2) {
            break;
        }
        const WorldPoint a = part.points[0], b = part.points[1];
        const double len = std::hypot(b.x - a.x, b.y - a.y);
        const WorldPoint n =
            len > 1e-9 ? WorldPoint{-(b.y - a.y) / len * part.radiusM, (b.x - a.x) / len * part.radiusM}
                       : WorldPoint{0, part.radiusM};
        const float r = std::max(1.f, float(part.radiusM) * perMetre);
        draw->AddLine(frame.toPanel({a.x + n.x, a.y + n.y}), frame.toPanel({b.x + n.x, b.y + n.y}), colour,
                      thickness);
        draw->AddLine(frame.toPanel({a.x - n.x, a.y - n.y}), frame.toPanel({b.x - n.x, b.y - n.y}), colour,
                      thickness);
        draw->AddCircle(frame.toPanel(a), r, colour, 0, thickness);
        draw->AddCircle(frame.toPanel(b), r, colour, 0, thickness);
        break;
    }
    }
}

/// The parameters' upper value a field can take (for the natural length of an effect): a number, a range
/// [low, high], or 1 for anything else.
double highOf(const Json* v) {
    if (!v) {
        return 1;
    }
    if (v->is_number()) {
        return v->get<double>();
    }
    if (v->is_array() && v->size() == 2 && (*v)[1].is_number()) {
        return (*v)[1].get<double>();
    }
    return 1;
}

/// About how long an effect shows something after its start: emission, bursts and particle life, lights
/// and medium events. For the scene timeline's pale bar only (labelled "about").
double naturalSeconds(const Json& effect) {
    double end = 0;
    auto number = [](const Json& o, const char* key, double fallback) {
        return o.is_object() && o.contains(key) && o[key].is_number() ? o[key].get<double>() : fallback;
    };
    if (effect.contains("emitters") && effect["emitters"].is_array()) {
        for (const Json& e : effect["emitters"]) {
            const double start = number(e, "start", 0);
            const Json* particle = e.contains("particle") ? &e["particle"] : nullptr;
            const double life =
                highOf(particle && particle->contains("lifetime") ? &(*particle)["lifetime"] : nullptr);
            if (e.contains("rate")) {
                end = std::max(end, start + number(e, "duration", 0) + life);
            }
            if (e.contains("bursts") && e["bursts"].is_array()) {
                for (const Json& b : e["bursts"]) {
                    end = std::max(end, start + number(b, "at", 0) + life);
                }
            }
        }
    }
    for (const char* list : {"lights", "medium"}) {
        if (effect.contains(list) && effect[list].is_array()) {
            for (const Json& l : effect[list]) {
                end = std::max(end, number(l, list[0] == 'l' ? "start" : "at", 0) + number(l, "duration", 0));
            }
        }
    }
    return end;
}

// ---- The scene being edited -------------------------------------------------------------------------------

/// The active scene document, its scene as last read, the edit commands on it, and the workspace's choices
/// (snap, the shape the Add tool makes). Panels and tools share one.
class SceneEditor {
public:
    /// @return The active scene document (the preview follows it), or null.
    Document* document(Workbench& bench) {
        Document* d = bench.store().find(bench.activeDocument(DocumentKind::Scene));
        if (d && bench.sceneDocument() != d->id()) {
            bench.setSceneDocument(d->id());
        }
        Selection& s = bench.selection(workspaceName);
        if (d && s.document != d->id()) {
            s.document = d->id();
            s.items.clear();
        }
        return d;
    }
    /// @return The document's scene as read from its working text, or null while it loads.
    const PreviewScene* scene(const Document& d) {
        if (d.flags().loading) {
            return nullptr;
        }
        if (readDoc != d.id() || readHash != d.textHash()) {
            readDoc = d.id();
            readHash = d.textHash();
            read = std::make_shared<const SceneReadResult>(readScene(d.text()));
        }
        return &read->scene;
    }
    const SceneReadResult& lastRead() const {
        return *read;
    }
    /// @return Why the scene cannot be edited now, or empty.
    std::string refusal(const Document& d) const {
        if (d.readOnly()) {
            return "read only: " + d.readOnlyReasons().front().text;
        }
        if (!read->ok()) {
            return "the scene's text has problems (" + read->problems.front().text() +
                   "): fix them in the file or Revert";
        }
        return {};
    }
    /// @brief One command: the scene written into the working text as one history entry.
    bool apply(Workbench& bench, Document& doc, const PreviewScene& next, const std::string& what,
               const std::string& target) {
        if (doc.live()) {
            doc.commitLive();
        }
        const EditOutcome e = doc.edit(what, target, writeScene(next));
        report(bench, e);
        return e.ok;
    }
    void beginLive(Workbench& bench, Document& doc, const std::string& what, const std::string& target) {
        if (!doc.live()) {
            report(bench, doc.beginLive(what, target));
        }
    }
    /// @brief During a live edit: show the scene at once, no history entry.
    void setLive(Workbench& bench, Document& doc, const PreviewScene& next) {
        std::string text = writeScene(next);
        if (doc.live() && text != doc.text()) {
            report(bench, doc.setLive(std::move(text)));
        }
    }

    std::vector<SceneItem> selected(Workbench& bench) const {
        return sceneItems(read->scene, bench.selection(workspaceName).items);
    }
    void select(Workbench& bench, std::vector<std::string> paths) {
        bench.selection(workspaceName).items = std::move(paths);
    }
    double seconds(const Workbench& bench) const {
        return bench.preview().clock().seconds();
    }
    SceneState state(const Workbench& bench) const {
        return sceneStateAt(read->scene, seconds(bench));
    }

    /// @brief A refused value of a field (an invalid shape): shown next to it for a few seconds.
    void refuse(const std::string& field, std::string message, double now) {
        refused[field] = {std::move(message), now};
    }
    const std::string* refusedText(const std::string& field, double now) const {
        const auto at = refused.find(field);
        return at != refused.end() && now - at->second.second < 5 ? &at->second.first : nullptr;
    }

    double snapM = 0;       ///< 0: off.
    double snapChoice = .1; ///< The step the Snap switch uses.
    ShapeKind addKind = ShapeKind::SlitWall;
    bool requestAddTool = false; ///< The toolbar's shape menu asks for the Add Obstacle tool.

private:
    DocumentId readDoc = 0;
    ContentHash readHash = 0;
    /// Held by pointer: a default PreviewScene member trips GCC's maybe-uninitialized on its Json extras.
    std::shared_ptr<const SceneReadResult> read = std::make_shared<const SceneReadResult>();
    std::map<std::string, std::pair<std::string, double>> refused;
};

// ---- Viewport tools ---------------------------------------------------------------------------------------

/// Select, Move, Rotate, Scale and Add Obstacle: one gesture at a time, one history entry per gesture.
class SceneTool final : public ViewportTool {
public:
    enum class Mode { Select, Move, Rotate, Scale, Add };
    SceneTool(SceneEditor& sceneEditor, Mode toolMode) : editor(sceneEditor), mode(toolMode) {}

    const char* name() const override {
        switch (mode) {
        case Mode::Select:
            return "Select";
        case Mode::Move:
            return "Move";
        case Mode::Rotate:
            return "Rotate";
        case Mode::Scale:
            return "Scale";
        case Mode::Add:
            return "Add Obstacle";
        }
        return "?";
    }
    const char* hint() const override {
        switch (mode) {
        case Mode::Select:
            return "Click selects (Shift or Ctrl adds), drag on empty space selects by a rectangle, drag a "
                   "selected object to move it, drag its handles to resize or turn it. Esc cancels a drag.";
        case Mode::Move:
            return "Drag moves the selection (one history entry); with Snap the first item lands on the grid";
        case Mode::Rotate:
            return "Drag turns the selection about its centre (with Snap in 5 degree steps)";
        case Mode::Scale:
            return "Drag scales the selection about its centre: sizes of obstacles and lights, instances' "
                   "scale";
        case Mode::Add:
            return "Click places the chosen shape at its default size, drag gives its bounds; release "
                   "confirms, "
                   "Esc cancels. Choose the shape in the toolbar.";
        }
        return "";
    }

    bool pointer(Workbench& bench, const ViewportFrame& frame, const ViewportPointer& p) override;
    void overlay(Workbench& bench, const ViewportFrame& frame) override;
    bool cancel(Workbench& bench) override;

private:
    enum class Kind { None, Pending, Move, Rotate, Scale, Handle, Add, Marquee };
    struct Gesture {
        Kind kind = Kind::None;
        WorldPoint start{}, at{};
        ImVec2 startPanel{};
        std::shared_ptr<const PreviewScene> from{}; ///< The scene when the gesture began.
        std::vector<SceneItem> items{};
        WorldPoint pivot{};
        ShapeHandle handle{};
        SceneObstacle adding{};
        bool dragged = false;
        bool additive = false;
        std::string refused{};
    };

    void press(Workbench& bench, Document& doc, const PreviewScene& scene, const ViewportFrame& frame,
               const ViewportPointer& p);
    void drag(Workbench& bench, Document& doc, const ViewportFrame& frame, ImVec2 panel);
    void release(Workbench& bench, Document& doc, const PreviewScene& scene);
    void acceptDrop(Workbench& bench, const ViewportFrame& frame);
    std::optional<ShapeHandle> handleAt(Workbench& bench, const PreviewScene& scene,
                                        const ViewportFrame& frame, ImVec2 panel) const;

    SceneEditor& editor;
    Mode mode;
    Gesture gesture{};
    int pointerFrame = -1; ///< The ImGui frame the pointer was last delivered in.
};

std::optional<ShapeHandle> SceneTool::handleAt(Workbench& bench, const PreviewScene& scene,
                                               const ViewportFrame& frame, ImVec2 panel) const {
    const std::vector<SceneItem> picked = editor.selected(bench);
    if (picked.size() != 1 || picked[0].kind != SceneItemKind::Obstacle) {
        return std::nullopt;
    }
    const int i = obstacleIndex(scene, picked[0].id);
    if (i < 0 || scene.obstacles[std::size_t(i)].locked) {
        return std::nullopt;
    }
    const SceneState state = editor.state(bench);
    const double reach = 24 / std::max(1.0, frame.unitsPerMetre());
    for (const ShapeHandle& h :
         shapeHandles(scene.obstacles[std::size_t(i)].shape, state.obstacles[std::size_t(i)], reach)) {
        if (distance(frame.toPanel(h.at), panel) <= 7) {
            return h;
        }
    }
    return std::nullopt;
}

bool SceneTool::pointer(Workbench& bench, const ViewportFrame& frame, const ViewportPointer& p) {
    pointerFrame = ImGui::GetFrameCount();
    Document* doc = editor.document(bench);
    const PreviewScene* scene = doc ? editor.scene(*doc) : nullptr;
    if (!doc || !scene || !editor.refusal(*doc).empty()) {
        return false;
    }
    if (p.pressed && p.world) {
        press(bench, *doc, *scene, frame, p);
        return true;
    }
    if (gesture.kind != Kind::None && p.down) {
        drag(bench, *doc, frame, p.panel);
        return true;
    }
    if (gesture.kind != Kind::None && p.released) {
        release(bench, *doc, *scene);
        return true;
    }
    if (p.hovered && gesture.kind == Kind::None && mode == Mode::Select &&
        handleAt(bench, *scene, frame, p.panel)) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }
    return false;
}

void SceneTool::press(Workbench& bench, Document& doc, const PreviewScene& scene, const ViewportFrame& frame,
                      const ViewportPointer& p) {
    (void)doc;
    gesture = {};
    gesture.start = gesture.at = *p.world;
    gesture.startPanel = p.panel;
    gesture.from = std::make_shared<const PreviewScene>(scene);
    const SceneState state = editor.state(bench);
    const double tolerance = 5 / std::max(1.0, frame.unitsPerMetre());
    Selection& selection = bench.selection(workspaceName);

    if (mode == Mode::Add) {
        gesture.kind = Kind::Add;
        gesture.adding = obstacleFromDrag(editor.addKind, gesture.start, gesture.start, false, editor.snapM);
        return;
    }
    if (mode == Mode::Select) {
        if (const std::optional<ShapeHandle> h = handleAt(bench, scene, frame, p.panel)) {
            gesture.items = editor.selected(bench);
            if (h->kind == HandleKind::Move) {
                gesture.kind = Kind::Pending;
            } else {
                gesture.kind = Kind::Handle;
                gesture.handle = *h;
                editor.beginLive(bench, doc, "Reshape " + gesture.items[0].id, scenePath(gesture.items[0]));
            }
            return;
        }
    }
    const std::optional<SceneItem> hit = pickItem(scene, state, *p.world, tolerance);
    if (mode == Mode::Select && !hit) {
        gesture.kind = Kind::Marquee;
        gesture.additive = p.shift || p.ctrl;
        return;
    }
    if (hit) {
        const std::string path = scenePath(*hit);
        if (mode == Mode::Select && (p.shift || p.ctrl)) {
            selection.toggle(path);
            return; // a toggle is not a drag
        }
        if (!selection.has(path)) {
            selection.only(path);
        }
    }
    gesture.items = editor.selected(bench);
    if (gesture.items.empty()) {
        return;
    }
    gesture.pivot = itemsPivot(scene, state, gesture.items);
    gesture.kind = mode == Mode::Rotate ? Kind::Rotate : mode == Mode::Scale ? Kind::Scale : Kind::Pending;
}

void SceneTool::drag(Workbench& bench, Document& doc, const ViewportFrame& frame, ImVec2 panel) {
    gesture.at = planeAt(frame, panel);
    const bool moved = distance(panel, gesture.startPanel) > 3;
    const double t = editor.seconds(bench);
    const std::size_t n = gesture.items.size();
    const std::string what = n == 1 ? gesture.items[0].id : std::to_string(n) + " items";
    switch (gesture.kind) {
    case Kind::Pending:
        if (!moved) {
            return;
        }
        gesture.kind = Kind::Move;
        editor.beginLive(bench, doc, "Move " + what, scenePath(gesture.items[0]));
        [[fallthrough]];
    case Kind::Move: {
        PreviewScene next = *gesture.from;
        moveItems(next, gesture.items, {gesture.at.x - gesture.start.x, gesture.at.y - gesture.start.y}, t,
                  editor.snapM);
        editor.setLive(bench, doc, next);
        break;
    }
    case Kind::Rotate: {
        if (!moved) {
            return;
        }
        editor.beginLive(bench, doc, "Rotate " + what, scenePath(gesture.items[0]));
        const double a0 = std::atan2(gesture.start.y - gesture.pivot.y, gesture.start.x - gesture.pivot.x);
        const double a1 = std::atan2(gesture.at.y - gesture.pivot.y, gesture.at.x - gesture.pivot.x);
        double deg = std::remainder(a1 - a0, 2 * 3.14159265358979323846) / degree;
        if (editor.snapM > 0) {
            deg = snapTo(deg, 5);
        }
        PreviewScene next = *gesture.from;
        rotateItems(next, gesture.items, gesture.pivot, deg, t);
        editor.setLive(bench, doc, next);
        break;
    }
    case Kind::Scale: {
        if (!moved) {
            return;
        }
        editor.beginLive(bench, doc, "Scale " + what, scenePath(gesture.items[0]));
        const double d0 = std::hypot(gesture.start.x - gesture.pivot.x, gesture.start.y - gesture.pivot.y);
        const double d1 = std::hypot(gesture.at.x - gesture.pivot.x, gesture.at.y - gesture.pivot.y);
        double factor = d0 > 1e-6 ? std::clamp(d1 / d0, .05, 20.0) : 1;
        if (editor.snapM > 0) {
            factor = std::max(.05, snapTo(factor, .05));
        }
        PreviewScene next = *gesture.from;
        scaleItems(next, gesture.items, gesture.pivot, factor, t);
        editor.setLive(bench, doc, next);
        break;
    }
    case Kind::Handle: {
        PreviewScene next = *gesture.from;
        const int i = obstacleIndex(next, gesture.items[0].id);
        if (i < 0) {
            return;
        }
        SceneObstacle& o = next.obstacles[std::size_t(i)];
        ScenePose world = sceneStateAt(*gesture.from, t).obstacles[std::size_t(i)];
        const double turned = world.rotationDeg;
        if (!dragHandle(o.shape, world, gesture.handle, gesture.at, editor.snapM)) {
            gesture.refused = "the shape would not be valid there: it keeps its last valid size";
            return;
        }
        gesture.refused.clear();
        if (gesture.handle.kind == HandleKind::Rotate) {
            double deg = world.rotationDeg - turned;
            if (editor.snapM > 0) {
                deg = snapTo(deg, 5);
            }
            o.shape = gesture.from->obstacles[std::size_t(i)].shape;
            rotateItems(next, gesture.items,
                        sceneStateAt(*gesture.from, t).obstacles[std::size_t(i)].position, deg, t);
        }
        editor.setLive(bench, doc, next);
        break;
    }
    case Kind::Add:
        gesture.dragged = gesture.dragged || distance(panel, gesture.startPanel) > 4;
        gesture.adding =
            obstacleFromDrag(editor.addKind, gesture.start, gesture.at, gesture.dragged, editor.snapM);
        break;
    case Kind::Marquee:
    case Kind::None:
        break;
    }
}

void SceneTool::release(Workbench& bench, Document& doc, const PreviewScene& scene) {
    Selection& selection = bench.selection(workspaceName);
    switch (gesture.kind) {
    case Kind::Move:
    case Kind::Rotate:
    case Kind::Scale:
    case Kind::Handle:
        if (doc.live()) {
            doc.commitLive();
        }
        break;
    case Kind::Add:
        if (validShape(gesture.adding.shape)) {
            PreviewScene next = scene;
            const std::string id = addObstacle(next, gesture.adding);
            if (editor.apply(bench, doc, next, std::string("Add ") + shapeTitle(editor.addKind),
                             "obstacles[" + id + "]")) {
                selection.only("obstacles[" + id + "]");
            }
        }
        break;
    case Kind::Marquee: {
        const SceneState state = editor.state(bench);
        const std::vector<SceneItem> boxed =
            itemsInRect(scene, state, {gesture.start.x, gesture.start.y, gesture.at.x, gesture.at.y});
        if (!gesture.additive) {
            selection.items.clear();
        }
        for (const SceneItem& item : boxed) {
            if (!selection.has(scenePath(item))) {
                selection.items.push_back(scenePath(item));
            }
        }
        break;
    }
    case Kind::Pending:
    case Kind::None:
        break;
    }
    gesture = {};
}

bool SceneTool::cancel(Workbench& bench) {
    if (gesture.kind == Kind::None) {
        return false;
    }
    if (Document* doc = editor.document(bench); doc && doc->live()) {
        doc->cancelLive();
    }
    gesture = {};
    return true;
}

void SceneTool::acceptDrop(Workbench& bench, const ViewportFrame& frame) {
    // The viewport's picture is the last item: effects dragged from the library become instances.
    if (!frame.picture || !ImGui::BeginDragDropTarget()) {
        return;
    }
    if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(effectPayload)) {
        const std::string effect(static_cast<const char*>(payload->Data), std::size_t(payload->DataSize));
        Document* doc = editor.document(bench);
        const PreviewScene* scene = doc ? editor.scene(*doc) : nullptr;
        if (!doc || !scene) {
            bench.note("Open or make a scene first (New Scene): an instance belongs to a scene",
                       Message::Level::Warning);
        } else if (const std::string why = editor.refusal(*doc); !why.empty()) {
            bench.note("The scene cannot take the instance: " + why, Message::Level::Warning);
        } else {
            PreviewScene next = *scene;
            WorldPoint at = planeAt(frame, ImGui::GetMousePos());
            if (editor.snapM > 0) {
                at = {snapTo(at.x, editor.snapM), snapTo(at.y, editor.snapM)};
            }
            const std::string id = addInstance(next, effect, at);
            if (editor.apply(bench, *doc, next, "Add instance of " + effect, "instances[" + id + "]")) {
                editor.select(bench, {"instances[" + id + "]"});
                bench.switchWorkspace("Scene");
            }
        }
    }
    ImGui::EndDragDropTarget();
}

void SceneTool::overlay(Workbench& bench, const ViewportFrame& frame) {
    acceptDrop(bench, frame);
    Document* doc = editor.document(bench);
    const PreviewScene* scenePtr = doc ? editor.scene(*doc) : nullptr;
    if (gesture.kind != Kind::None && pointerFrame != ImGui::GetFrameCount() &&
        !ImGui::IsMouseDown(ImGuiMouseButton_Left) && doc && scenePtr) {
        release(bench, *doc, *scenePtr); // released outside the viewport (no pointer delivered)
    }
    if (!frame.picture || !scenePtr) {
        return;
    }
    const PreviewScene& scene = *scenePtr;
    const SceneState state = editor.state(bench);
    ImDrawList* draw = frame.draw;
    const Selection& selection = bench.selection(workspaceName);
    const ImVec2 mouse = ImGui::GetMousePos();
    const bool hoverViewport = ImGui::IsMouseHoveringRect(frame.panelMin, frame.panelMax);
    std::optional<SceneItem> hovered;
    if (hoverViewport && gesture.kind == Kind::None) {
        if (const std::optional<WorldPoint> at = frame.toWorld(mouse)) {
            hovered = pickItem(scene, state, *at, 5 / std::max(1.0, frame.unitsPerMetre()));
        }
    }

    // The reference camera's view.
    const aether::PlaneRect view = aether::visibleRect(sceneView(state.camera));
    dashedRect(draw, frame.toPanel({view.left, view.top}), frame.toPanel({view.right, view.bottom}),
               IM_COL32(200, 200, 120, 90));

    // Obstacles: every outline (what blocks is what is drawn), selected ones in teal.
    for (std::size_t i = 0; i < scene.obstacles.size() && i < state.obstacles.size(); ++i) {
        const SceneObstacle& o = scene.obstacles[i];
        const std::string path = "obstacles[" + o.id + "]";
        const bool picked = selection.has(path);
        const bool over = hovered && hovered->kind == SceneItemKind::Obstacle && hovered->id == o.id;
        ImU32 colour = !o.enabled  ? IM_COL32(150, 150, 150, 70)
                       : o.visible ? IM_COL32(190, 200, 205, 120)
                                   : IM_COL32(190, 200, 205, 70);
        if (over) {
            colour = IM_COL32(220, 240, 240, 220);
        }
        if (picked) {
            colour = style::teal;
        }
        for (const SolidPart& part : solidParts(o.shape, state.obstacles[i])) {
            drawPart(frame, part, colour, picked ? 2.f : 1.f);
        }
        if (picked && o.locked) {
            draw->AddText(frame.toPanel(state.obstacles[i].position), style::warning, "locked");
        }
    }
    // Lights: a ring of their size and their beam's direction.
    for (std::size_t i = 0; i < scene.lights.size() && i < state.lights.size(); ++i) {
        const SceneLight& l = scene.lights[i];
        const bool picked = selection.has("lights[" + l.id + "]");
        const bool over = hovered && hovered->kind == SceneItemKind::Light && hovered->id == l.id;
        const ImU32 colour = picked ? style::teal
                             : over
                                 ? IM_COL32(255, 240, 200, 230)
                                 : (l.enabled ? IM_COL32(255, 220, 150, 170) : IM_COL32(160, 150, 130, 90));
        const ImVec2 c = frame.toPanel(state.lights[i].position);
        const float r = std::max(5.f, float(l.radiusM * frame.unitsPerMetre()));
        draw->AddCircle(c, r, colour, 0, picked ? 2.f : 1.f);
        draw->AddLine({c.x - r - 3, c.y}, {c.x + r + 3, c.y}, colour);
        draw->AddLine({c.x, c.y - r - 3}, {c.x, c.y + r + 3}, colour);
        if (l.directional) {
            const double a = state.lights[i].rotationDeg * degree;
            draw->AddLine(c, {c.x + float(std::cos(a)) * (r + 22), c.y + float(std::sin(a)) * (r + 22)},
                          colour, 2.f);
        }
        if (l.shape == aether::SourceShape::Segment) {
            draw->AddLine(c, frame.toPanel(placePoint(state.lights[i], l.to)), colour, 2.f);
        }
        draw->AddText({c.x + r + 4, c.y + r + 2}, colour, l.id.c_str());
    }
    // Instances: a diamond at their position with the effect's id.
    for (std::size_t i = 0; i < scene.instances.size() && i < state.instances.size(); ++i) {
        const SceneInstance& in = scene.instances[i];
        const bool picked = selection.has("instances[" + in.id + "]");
        const bool over = hovered && hovered->kind == SceneItemKind::Instance && hovered->id == in.id;
        const ImU32 colour = picked ? style::teal
                             : over ? IM_COL32(255, 255, 255, 230)
                                    : IM_COL32(230, 140, 90, 200);
        const ImVec2 c = frame.toPanel(state.instances[i].position);
        const ImVec2 diamond[] = {{c.x, c.y - 7}, {c.x + 7, c.y}, {c.x, c.y + 7}, {c.x - 7, c.y}};
        draw->AddPolyline(diamond, 4, colour, ImDrawFlags_Closed, picked ? 2.f : 1.f);
        draw->AddText({c.x + 9, c.y - 7}, colour, (in.id + " (" + in.effect + ")").c_str());
    }

    // The selection: handles of one obstacle, the box and pivot of a group.
    const std::vector<SceneItem> picked = editor.selected(bench);
    if (picked.size() == 1 && picked[0].kind == SceneItemKind::Obstacle) {
        const int i = obstacleIndex(scene, picked[0].id);
        if (i >= 0 && !scene.obstacles[std::size_t(i)].locked) {
            const ScenePose& pose = state.obstacles[std::size_t(i)];
            const double reach = 24 / std::max(1.0, frame.unitsPerMetre());
            const ImVec2 anchor = frame.toPanel(pose.position);
            for (const ShapeHandle& h : shapeHandles(scene.obstacles[std::size_t(i)].shape, pose, reach)) {
                const ImVec2 at = frame.toPanel(h.at);
                const bool near = hoverViewport && distance(at, mouse) <= 7;
                const ImU32 fill = near ? IM_COL32(255, 255, 255, 255) : style::teal;
                if (h.kind == HandleKind::Rotate) {
                    draw->AddLine(anchor, at, style::tealDim);
                    draw->AddCircleFilled(at, 5, fill);
                } else if (h.kind == HandleKind::Move) {
                    draw->AddCircle(at, 6, fill, 0, 2.f);
                } else {
                    draw->AddRectFilled({at.x - 4, at.y - 4}, {at.x + 4, at.y + 4}, fill);
                    draw->AddRect({at.x - 4, at.y - 4}, {at.x + 4, at.y + 4}, IM_COL32(0, 0, 0, 200));
                }
            }
        }
    } else if (picked.size() > 1 || mode == Mode::Rotate || mode == Mode::Scale) {
        aether::PlaneRect box{};
        for (const SceneItem& item : picked) {
            const aether::PlaneRect b = itemBounds(scene, state, item);
            box = box.empty()
                      ? b
                      : aether::PlaneRect{std::min(box.left, b.left), std::min(box.top, b.top),
                                          std::max(box.right, b.right), std::max(box.bottom, b.bottom)};
        }
        if (!box.empty()) {
            dashedRect(draw, frame.toPanel({box.left, box.top}), frame.toPanel({box.right, box.bottom}),
                       style::tealDim);
            const ImVec2 pivot = frame.toPanel(itemsPivot(scene, state, picked));
            draw->AddLine({pivot.x - 6, pivot.y}, {pivot.x + 6, pivot.y}, style::teal);
            draw->AddLine({pivot.x, pivot.y - 6}, {pivot.x, pivot.y + 6}, style::teal);
        }
    }

    // The gesture: rubber band, marquee, what a drag does.
    char text[160] = "";
    if (gesture.kind == Kind::Add) {
        for (const SolidPart& part : solidParts(gesture.adding.shape, gesture.adding.pose)) {
            drawPart(frame, part, style::teal, 2.f, IM_COL32(46, 196, 182, 50));
        }
        const Shape& s = gesture.adding.shape;
        if (s.kind == ShapeKind::SlitWall) {
            std::snprintf(text, sizeof text, "Slit Wall %.2f x %.2f m, %d slits of %.2f m%s", s.widthM,
                          s.heightM, s.slits, s.gapM, gesture.dragged ? "" : " (default size)");
        } else {
            const aether::PlaneRect b = partsBounds(solidParts(s, gesture.adding.pose));
            std::snprintf(text, sizeof text, "%s %.2f x %.2f m%s", shapeTitle(s.kind), b.width(), b.height(),
                          gesture.dragged ? "" : " (default size)");
        }
    } else if (gesture.kind == Kind::Marquee) {
        const ImVec2 a = frame.toPanel(gesture.start), b = frame.toPanel(gesture.at);
        draw->AddRectFilled({std::min(a.x, b.x), std::min(a.y, b.y)},
                            {std::max(a.x, b.x), std::max(a.y, b.y)}, IM_COL32(46, 196, 182, 30));
        draw->AddRect({std::min(a.x, b.x), std::min(a.y, b.y)}, {std::max(a.x, b.x), std::max(a.y, b.y)},
                      style::teal);
    } else if (gesture.kind == Kind::Move) {
        std::snprintf(text, sizeof text, "move %+.2f, %+.2f m%s", gesture.at.x - gesture.start.x,
                      gesture.at.y - gesture.start.y, editor.snapM > 0 ? "  (snap)" : "");
    } else if (!gesture.refused.empty()) {
        std::snprintf(text, sizeof text, "%s", gesture.refused.c_str());
    }
    if (text[0] != 0) {
        const ImVec2 at{mouse.x + 14, mouse.y + 14};
        const ImVec2 size = ImGui::CalcTextSize(text);
        draw->AddRectFilled({at.x - 3, at.y - 2}, {at.x + size.x + 3, at.y + size.y + 2},
                            IM_COL32(0, 0, 0, 170), 3);
        draw->AddText(at, gesture.refused.empty() ? style::teal : style::warning, text);
    }
    if (hovered && gesture.kind == Kind::None) {
        ImGui::SetTooltip("%s %s", kindLabel(hovered->kind), hovered->id.c_str());
    }
}

// ---- The Inspector's fields
// --------------------------------------------------------------------------------

/// The Inspector's edits of one item: each widget edits a copy of the scene; a drag is one live edit, a
/// toggle one command; a refused value (an invalid shape) is not sent, and says why next to its field.
struct Fields {
    Workbench& bench;
    SceneEditor& editor;
    Document& doc;
    const PreviewScene& scene;
    std::string target;

    void live(const std::string& what, const std::optional<PreviewScene>& next) {
        if (ImGui::IsItemActivated() && !doc.live()) {
            editor.beginLive(bench, doc, what, target);
        }
        if (next) {
            editor.beginLive(bench, doc, what, target);
            editor.setLive(bench, doc, *next);
            if (!ImGui::IsItemActive()) {
                doc.commitLive();
            }
        }
        if (ImGui::IsItemActive() && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            doc.cancelLive();
            ImGui::ClearActiveID();
        } else if (ImGui::IsItemDeactivated() && doc.live()) {
            doc.commitLive();
        }
    }
    void once(const std::string& what, const PreviewScene& next) {
        editor.apply(bench, doc, next, what, target);
    }

    /// A label column and the widget's column.
    void row(const char* label, const std::string& tip = {}) {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(label);
        if (!tip.empty()) {
            style::tip(tip);
        }
        ImGui::TableNextColumn();
        ImGui::SetNextItemWidth(-FLT_MIN);
    }

    /// A number: drag it, or Ctrl+click (double click) to type it. `apply` returns false to refuse.
    void number(const char* label, double value, float speed, double lo, double hi, const char* format,
                const std::string& what, const std::function<bool(PreviewScene&, double)>& apply,
                const std::string& tip = {}) {
        row(label, tip);
        double v = value;
        const std::string id = std::string("##") + label;
        const bool changed = ImGui::DragScalar(id.c_str(), ImGuiDataType_Double, &v, speed, &lo, &hi, format,
                                               ImGuiSliderFlags_AlwaysClamp);
        std::optional<PreviewScene> next;
        if (changed && std::isfinite(v)) {
            next = scene;
            if (!apply(*next, v)) {
                next.reset();
            }
        }
        live(what, next);
    }
    void integer(const char* label, int value, int lo, int hi, const std::string& what,
                 const std::function<bool(PreviewScene&, int)>& apply, const std::string& tip = {}) {
        row(label, tip);
        int v = value;
        const std::string id = std::string("##") + label;
        const bool changed = ImGui::DragInt(id.c_str(), &v, .1f, lo, hi, "%d", ImGuiSliderFlags_AlwaysClamp);
        std::optional<PreviewScene> next;
        if (changed) {
            next = scene;
            if (!apply(*next, v)) {
                next.reset();
            }
        }
        live(what, next);
    }
    void toggle(const char* label, bool value, const std::string& what,
                const std::function<void(PreviewScene&, bool)>& apply, const std::string& tip = {}) {
        row(label, tip);
        bool v = value;
        const std::string id = std::string("##") + label;
        if (ImGui::Checkbox(id.c_str(), &v)) {
            PreviewScene next = scene;
            apply(next, v);
            once(what, next);
        }
        if (!tip.empty()) {
            style::tip(tip);
        }
    }
    void colour(const char* label, aether::Rgb value, const std::string& what,
                const std::function<void(PreviewScene&, aether::Rgb)>& apply, const std::string& tip = {}) {
        row(label, tip);
        float c[3] = {value.r, value.g, value.b};
        const std::string id = std::string("##") + label;
        const bool changed =
            ImGui::ColorEdit3(id.c_str(), c, ImGuiColorEditFlags_Float | ImGuiColorEditFlags_HDR);
        std::optional<PreviewScene> next;
        if (changed) {
            next = scene;
            apply(*next, {std::max(0.f, c[0]), std::max(0.f, c[1]), std::max(0.f, c[2])});
        }
        live(what, next);
    }
    void text(const char* label, const std::string& value, const std::string& what,
              const std::function<void(PreviewScene&, const std::string&)>& apply) {
        row(label);
        const std::string id = std::string("##") + label;
        const ImGuiID key = ImGui::GetID(id.c_str());
        std::string& buffer = buffers[key];
        if (ImGui::GetActiveID() != key) {
            buffer = value;
        }
        style::inputString(id.c_str(), buffer);
        if (ImGui::IsItemDeactivatedAfterEdit() && buffer != value) {
            PreviewScene next = scene;
            apply(next, buffer);
            once(what, next);
        }
    }

    static std::map<ImGuiID, std::string> buffers;
};
std::map<ImGuiID, std::string> Fields::buffers;

bool beginFields(const char* id) {
    if (!ImGui::BeginTable(id, 2, ImGuiTableFlags_SizingStretchProp)) {
        return false;
    }
    ImGui::TableSetupColumn("field", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 7.5f);
    ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch);
    return true;
}

// ---- The workspace ----------------------------------------------------------------------------------------

/// @return Why an instance's effect cannot play, or empty. The scene runs without such an instance (13.1):
/// the other instances, the obstacles and the documents stay usable.
std::string missingEffect(Workbench& bench, const std::string& id) {
    for (const DocumentId open : bench.store().documents()) {
        const Document* d = bench.store().find(open);
        if (d && d->kind() == DocumentKind::Effect && d->stableId() == id && d->active()) {
            return {}; // an open document plays its active revision, saved or not
        }
    }
    if (bench.catalog().scanning()) {
        return {};
    }
    const CatalogEntry* entry = bench.catalog().findEffect(id);
    if (!entry) {
        return "no effect file has the id " + id;
    }
    if (!entry->valid()) {
        return entry->relativePath + " has problems (" + std::to_string(entry->problemCount) +
               "): Aether refuses it";
    }
    return {};
}

class SceneWorkspace final : public Workspace {
public:
    SceneWorkspace() {
        tools.push_back(std::make_unique<SceneTool>(editor, SceneTool::Mode::Select));
        tools.push_back(std::make_unique<SceneTool>(editor, SceneTool::Mode::Move));
        tools.push_back(std::make_unique<SceneTool>(editor, SceneTool::Mode::Rotate));
        tools.push_back(std::make_unique<SceneTool>(editor, SceneTool::Mode::Scale));
        tools.push_back(std::make_unique<SceneTool>(editor, SceneTool::Mode::Add));
    }
    const char* name() const override {
        return workspaceName;
    }
    DocumentKind saves() const override {
        return DocumentKind::Scene;
    }
    const char* inspectorLabel(const Workbench& bench) const override {
        (void)bench;
        return inspectorText.c_str();
    }
    void left(Workbench& bench) override;
    void right(Workbench& bench) override;
    void bottom(Workbench& bench) override;
    void toolbar(Workbench& bench) override;
    void viewportBar(Workbench& bench) override;
    void dialogs(Workbench& bench) override;
    void shortcuts(Workbench& bench) override;

    SceneEditor editor;

private:
    void header(Workbench& bench, Document* doc);
    void tree(Workbench& bench, Document& doc, const PreviewScene& scene);
    void treeRow(Workbench& bench, Document& doc, const PreviewScene& scene, const SceneItem& item,
                 const std::string& text);
    void obstacleInspector(Workbench& bench, Document& doc, const PreviewScene& scene, int index);
    void lightInspector(Workbench& bench, Document& doc, const PreviewScene& scene, int index);
    void instanceInspector(Workbench& bench, Document& doc, const PreviewScene& scene, int index);
    void fogInspector(Workbench& bench, Document& doc, const PreviewScene& scene);
    void cameraInspector(Workbench& bench, Document& doc, const PreviewScene& scene);
    void sceneInspector(Workbench& bench, Document& doc, const PreviewScene& scene);
    void groupInspector(Workbench& bench, Document& doc, const PreviewScene& scene,
                        const std::vector<SceneItem>& items);
    void openingCells(Workbench& bench, const Shape& shape);
    void timeline(Workbench& bench, Document& doc, const PreviewScene& scene);

    void duplicateSelected(Workbench& bench);
    void deleteSelected(Workbench& bench);
    void lockSelected(Workbench& bench, bool locked);
    void addEffect(Workbench& bench, const std::string& effect);
    void openScene(Workbench& bench, const std::string& relative);
    void newScene(Workbench& bench);
    void promote(Workbench& bench, const std::string& effect, const std::string& instance,
                 const std::string& parameter, double value);
    const Json* effectJson(Workbench& bench, const std::string& id);
    Document* effectDocument(Workbench& bench, const std::string& id);
    WorldPoint viewCentre(Workbench& bench) const;

    std::string inspectorText = "Scene";
    bool triedBaseScene = false;
    std::map<ContentHash, Json> parsedEffects;
    struct PendingPromote {
        std::string effect, instance, parameter;
        double value = 0;
    };
    std::optional<PendingPromote> pending;
    DocumentId savingEffect = 0, destinationScene = 0;
    double timelineSpan = 0;
    struct TimeDrag {
        std::string key;
        double from = 0;
    } timeDrag;

public:
    /// For the demo: select the Add Obstacle tool with a shape.
    void chooseAddTool(ShapeKind kind) {
        editor.addKind = kind;
        activeTool = 4;
    }
};

WorldPoint SceneWorkspace::viewCentre(Workbench& bench) const {
    const PreviewScene& played = bench.preview().scene();
    return played.camera.centre;
}

Document* SceneWorkspace::effectDocument(Workbench& bench, const std::string& id) {
    for (const DocumentId d : bench.store().documents()) {
        Document* doc = bench.store().find(d);
        if (doc && doc->kind() == DocumentKind::Effect && doc->stableId() == id && !doc->recovered()) {
            return doc;
        }
    }
    return nullptr;
}

const Json* SceneWorkspace::effectJson(Workbench& bench, const std::string& id) {
    if (const Document* doc = effectDocument(bench, id); doc && doc->json()) {
        return &doc->json()->value();
    }
    for (const EffectText& e : bench.preview().collected().effects) {
        if (e.id != id) {
            continue;
        }
        const ContentHash key = e.revision != 0 ? e.revision : contentHash(e.text);
        auto at = parsedEffects.find(key);
        if (at == parsedEffects.end()) {
            if (parsedEffects.size() > 32) {
                parsedEffects.clear();
            }
            at = parsedEffects.emplace(key, Json::parse(e.text, nullptr, false)).first;
        }
        return at->second.is_discarded() ? nullptr : &at->second;
    }
    return nullptr;
}

void SceneWorkspace::openScene(Workbench& bench, const std::string& relative) {
    bench.open(relative);
}

void SceneWorkspace::newScene(Workbench& bench) {
    PreviewScene fresh = michelsonMorley::newScene("new-scene", "New scene");
    fresh.fog.medium.atmosphere = 0;
    const DocumentId id = bench.store().create(DocumentKind::Scene, writeScene(fresh));
    bench.focus(id);
    bench.note("A new scene: a camera at the origin, the default fog off, no objects. Save Scene proposes "
               "michelsonMorley/scenes/<id>.scene.json");
}

// ---- Left: the scene's commands, the tree, the library ----------------------------------------------------

void SceneWorkspace::header(Workbench& bench, Document* doc) {
    style::heading("Scene");
    ImGui::SameLine();
    style::faintText(doc ? documentLabel(*doc) : "none open");
    // One row of buttons, wrapped when the panel is narrow.
    auto next = [](const char* label) {
        const ImGuiStyle& st = ImGui::GetStyle();
        ImGui::SameLine();
        if (ImGui::GetContentRegionAvail().x < ImGui::CalcTextSize(label).x + st.FramePadding.x * 2) {
            ImGui::NewLine();
        }
    };
    if (ImGui::Button("New")) {
        newScene(bench);
    }
    style::tip("New Scene: an empty scene with a camera, the origin and a 1 m grid; it needs no game");
    next("Open");
    if (ImGui::Button("Open")) {
        SDL_Window* window = bench.renderer() ? SDL_GetRenderWindow(bench.renderer()) : nullptr;
        view::askOpenFile(window, bench.contentRoot() / "michelsonMorley" / "scenes", "open");
    }
    style::tip("Open Scene: a michelson-morley.scene/1 file (it becomes the scene the preview plays)");
    next("Save");
    const bool canSave = doc && !doc->readOnly() && !doc->flags().loading;
    if (style::buttonOr("Save", canSave, doc ? "read only or loading" : "No scene open")) {
        bench.save(doc->id());
    }
    style::tip("Save Scene: only this scene; effect definitions are never written by it");
    next("Duplicate");
    if (style::buttonOr("Duplicate", doc != nullptr, "No scene open")) {
        if (const DocumentId copy = bench.duplicate(doc->id())) {
            bench.setSceneDocument(copy);
        }
    }
    style::tip("Duplicate Scene: a copy with a new id and file name");
    next("Revert");
    if (style::buttonOr("Revert", doc && doc->base().exists && doc->modified(), "Nothing to revert")) {
        bench.store().revert(doc->id());
    }
    style::tip("Back to the saved scene (one history entry: Undo brings your edits back). Reset Scene in the "
               "transport starts the run from step 0");

    // The starting scenes of the content folder.
    CatalogQuery query;
    query.kind = DocumentKind::Scene;
    const std::vector<const CatalogEntry*> scenes = bench.catalog().search(query);
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::BeginCombo("##scenes", "Open a starting scene...")) {
        for (const CatalogEntry* e : scenes) {
            const std::string text = (e->name.empty() ? e->id : e->name) + "  (" + e->relativePath + ")";
            if (ImGui::Selectable(text.c_str())) {
                openScene(bench, e->relativePath);
            }
            if (!e->effects.empty() && ImGui::IsItemHovered()) {
                std::string plays;
                for (const std::string& id : e->effects) {
                    plays += (plays.empty() ? "" : ", ") + id;
                }
                ImGui::SetTooltip("plays %s", plays.c_str());
            }
        }
        if (scenes.empty()) {
            ImGui::TextDisabled("no scenes in michelsonMorley/scenes");
        }
        ImGui::EndCombo();
    }
    style::tip(
        "The starting scenes of 09.4 (assets/michelsonMorley/scenes): Neutral, Fog Chamber, Moving Gate, "
        "Crawler Beam, Night Sequence, Camera Edge");
}

void SceneWorkspace::left(Workbench& bench) {
    Document* doc = editor.document(bench);
    Preview& preview = bench.preview();
    // The Scene workspace edits the scene the preview plays: open its file when it came from one.
    if (!doc && !triedBaseScene) {
        const std::string& source = preview.baseSource();
        if (source.size() > 11 && source.ends_with(".scene.json")) {
            triedBaseScene = true;
            bench.open(source);
            doc = editor.document(bench);
        }
    }
    Layout& layout = bench.layout();
    const float total = ImGui::GetContentRegionAvail().y;
    const float treeHeight = std::floor(total * (1 - layout.libraryShare * .7f));
    if (ImGui::BeginChild("scene-tree", {0, treeHeight}, ImGuiChildFlags_None)) {
        header(bench, doc);
        ImGui::Separator();
        if (!doc) {
            style::note("No scene open. New Scene, Open, or a starting scene above; the preview plays "
                        "the neutral scene meanwhile.");
        } else if (const PreviewScene* scene = editor.scene(*doc)) {
            tree(bench, *doc, *scene);
        } else {
            style::faintText("reading " + doc->relativePath() + "...");
        }
    }
    ImGui::EndChild();
    const ImVec2 at = ImGui::GetCursorScreenPos();
    float share = 1 - layout.libraryShare * .7f;
    if (style::splitter("##split-scene", false, at, 5, ImGui::GetContentRegionAvail().x, share, total, .2f,
                        .9f)) {
        layout.libraryShare = std::clamp((1 - share) / .7f, .15f, .85f);
    }
    ImGui::SetCursorScreenPos({at.x, at.y + 6});
    if (ImGui::BeginChild("scene-library", {0, 0}, ImGuiChildFlags_None)) {
        drawLibrary(bench);
    }
    ImGui::EndChild();
}

void SceneWorkspace::treeRow(Workbench& bench, Document& doc, const PreviewScene& scene,
                             const SceneItem& item, const std::string& text) {
    Selection& selection = bench.selection(workspaceName);
    const std::string path = scenePath(item);
    ImGui::PushID(path.c_str());
    const bool editable = editor.refusal(doc).empty();
    const int o = item.kind == SceneItemKind::Obstacle ? obstacleIndex(scene, item.id) : -1;
    const int l = item.kind == SceneItemKind::Light ? lightIndex(scene, item.id) : -1;
    // Obstacles: the eye (its silhouette), active (in the scene at all), then its masks.
    auto flag = [&](const char* id, const char* on, const char* off, bool value, const std::string& tip,
                    const std::function<void(PreviewScene&)>& flip, const std::string& what) {
        ImGui::PushStyleColor(ImGuiCol_Text, style::toVec(value ? style::teal : style::faint));
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {3, 0});
        ImGui::BeginDisabled(!editable);
        const bool clicked = ImGui::SmallButton((std::string(value ? on : off) + "##" + id).c_str());
        ImGui::EndDisabled();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();
        style::tip(tip + (value ? " (on)" : " (off)"));
        if (clicked) {
            PreviewScene next = scene;
            flip(next);
            editor.apply(bench, doc, next, what, path);
        }
        ImGui::SameLine(0, 2);
    };
    if (o >= 0) {
        const SceneObstacle& ob = scene.obstacles[std::size_t(o)];
        flag(
            "eye", "o", "-", ob.visible,
            "Eye: its silhouette is drawn in the stand-in scene. It says nothing about its roles",
            [o](PreviewScene& s) {
                s.obstacles[std::size_t(o)].visible = !s.obstacles[std::size_t(o)].visible;
            },
            (ob.visible ? "Hide " : "Show ") + item.id);
        flag(
            "active", "on", "off", ob.enabled,
            "Active: it takes part in the scene at all (every mask and its silhouette)",
            [o](PreviewScene& s) {
                s.obstacles[std::size_t(o)].enabled = !s.obstacles[std::size_t(o)].enabled;
            },
            (ob.enabled ? "Deactivate " : "Activate ") + item.id);
    } else if (l >= 0) {
        const SceneLight& li = scene.lights[std::size_t(l)];
        flag(
            "active", "on", "off", li.enabled, "Active: the light shines",
            [l](PreviewScene& s) { s.lights[std::size_t(l)].enabled = !s.lights[std::size_t(l)].enabled; },
            (li.enabled ? "Switch off " : "Switch on ") + item.id);
    } else if (item.kind == SceneItemKind::Fog) {
        flag(
            "eye", "o", "-", scene.fog.visible,
            "Eye: the fog is seen (off: no fog drawn; the medium still runs)",
            [](PreviewScene& s) { s.fog.visible = !s.fog.visible; },
            scene.fog.visible ? "Hide fog" : "Show fog");
    }
    const bool picked = selection.has(path);
    std::string shown = text;
    if (o >= 0 && scene.obstacles[std::size_t(o)].locked) {
        shown += "  [locked]";
    }
    if (ImGui::Selectable(shown.c_str(), picked)) {
        if (ImGui::GetIO().KeyCtrl || ImGui::GetIO().KeyShift) {
            selection.toggle(path);
        } else {
            selection.only(path);
        }
    }
    const std::string name = o >= 0   ? scene.obstacles[std::size_t(o)].name
                             : l >= 0 ? scene.lights[std::size_t(l)].name
                                      : std::string();
    style::tip(std::string(kindLabel(item.kind)) + "  " + (path.empty() ? "(the scene)" : path) +
               (name.empty() ? "" : "\n\"" + name + "\"") +
               "\nCtrl or Shift + click: several; the viewport selects the same");
    if (ImGui::BeginPopupContextItem("row")) {
        if (!picked) {
            selection.only(path);
        }
        if (ImGui::MenuItem("Copy path")) {
            ImGui::SetClipboardText(path.c_str());
        }
        const bool object = o >= 0 || l >= 0 || item.kind == SceneItemKind::Instance;
        if (ImGui::MenuItem("Duplicate", "Ctrl+D", false, object && editable)) {
            duplicateSelected(bench);
        }
        if (ImGui::MenuItem("Delete", "Delete", false, object && editable)) {
            deleteSelected(bench);
        }
        if (o >= 0) {
            const bool locked = scene.obstacles[std::size_t(o)].locked;
            if (ImGui::MenuItem(locked ? "Unlock" : "Lock", nullptr, false, editable)) {
                lockSelected(bench, !locked);
            }
        }
        ImGui::EndPopup();
    }
    // Obstacles' masks after the name: L (R-HRC occluder), C (collision), F (front mask).
    if (o >= 0) {
        const SceneObstacle& ob = scene.obstacles[std::size_t(o)];
        ImGui::SameLine(std::max(ImGui::GetCursorPosX(), ImGui::GetContentRegionMax().x - 66));
        flag(
            "light", "L", "l", ob.roles.rhrcOccluder, "R-HRC Occluder: its optical silhouette blocks light",
            [o](PreviewScene& s) {
                s.obstacles[std::size_t(o)].roles.rhrcOccluder =
                    !s.obstacles[std::size_t(o)].roles.rhrcOccluder;
            },
            "Toggle R-HRC occluder of " + item.id);
        flag(
            "collision", "C", "c", ob.roles.collision,
            "Collision: particles bounce off it and the medium does not enter it (one mask in Aether)",
            [o](PreviewScene& s) {
                s.obstacles[std::size_t(o)].roles.collision = !s.obstacles[std::size_t(o)].roles.collision;
            },
            "Toggle collision of " + item.id);
        flag(
            "front", "F", "f", ob.roles.frontMask, "Front Mask: it stands in front of the fog for the camera",
            [o](PreviewScene& s) {
                s.obstacles[std::size_t(o)].roles.frontMask = !s.obstacles[std::size_t(o)].roles.frontMask;
            },
            "Toggle front mask of " + item.id);
        ImGui::NewLine();
    }
    ImGui::PopID();
}

void SceneWorkspace::tree(Workbench& bench, Document& doc, const PreviewScene& scene) {
    Preview& preview = bench.preview();
    const SceneReadResult& read = editor.lastRead();
    if (!doc.readOnlyReasons().empty()) {
        style::badge("o", "read only: " + doc.readOnlyReasons().front().text, style::warning);
    }
    for (const ReadProblem& p : read.problems) {
        style::badge("x", p.path + ": " + p.text(), style::error);
    }
    if (!read.problems.empty()) {
        style::note("The preview plays the last valid scene; edits wait until the text reads again.");
    }
    const std::string title = "Preview Scene: " + (scene.name.empty() ? scene.id : scene.name);
    treeRow(bench, doc, scene, {}, title);
    ImGui::Indent(10);

    style::heading(("Instances (" + std::to_string(scene.instances.size()) + ")").c_str());
    bool anyMissing = false;
    for (const SceneInstance& in : scene.instances) {
        std::string text = in.id + "  " + in.effect;
        if (!in.startSeconds) {
            text += "  (by events)";
        } else if (*in.startSeconds > 0) {
            text += "  @" + formatNumber(*in.startSeconds) + " s";
        }
        const std::string missing = missingEffect(bench, in.effect);
        if (!missing.empty()) {
            text += "  ! not playing";
            anyMissing = true;
        }
        treeRow(bench, doc, scene, {SceneItemKind::Instance, in.id}, text);
        if (!missing.empty()) {
            style::tip((missing + "; the scene runs without " + in.id +
                        ". Its Inspector links it to another effect; Reload Library reads the files again")
                           .c_str());
        }
    }
    if (anyMissing && ImGui::SmallButton("Reload Library")) {
        bench.catalog().rescan();
    }
    style::heading(("Obstacles (" + std::to_string(scene.obstacles.size()) + ")").c_str());
    ImGui::SameLine();
    bool obstaclesOn = preview.obstacles();
    if (ImGui::Checkbox("Obstacles##master", &obstaclesOn)) {
        preview.setObstacles(obstaclesOn);
    }
    style::tip("Master switch (preview only, never saved): off, no obstacle reaches any mask; each one's own "
               "settings stay. It changes the history (collisions): the run replays");
    ImGui::SameLine();
    ImGui::Checkbox("R-HRC##occlusion", &preview.view.rhrcOcclusion);
    style::tip("R-HRC occlusion (preview only): off, obstacles block no light; collisions stay. For the "
               "optical experiment: compare with and without at the same step");
    for (const SceneObstacle& o : scene.obstacles) {
        treeRow(bench, doc, scene, {SceneItemKind::Obstacle, o.id}, o.id + "  " + shapeTitle(o.shape.kind));
    }
    style::heading(("Lights (" + std::to_string(scene.lights.size()) + ")").c_str());
    for (const SceneLight& l : scene.lights) {
        treeRow(bench, doc, scene, {SceneItemKind::Light, l.id},
                l.id + "  intensity " + formatNumber(l.intensity));
    }
    style::heading("Environment");
    treeRow(bench, doc, scene, {SceneItemKind::Fog, ""},
            std::string("Fog  ") + (scene.fog.simulate ? "simulated" : "not simulated") + ", atmosphere " +
                formatNumber(scene.fog.medium.atmosphere));
    treeRow(bench, doc, scene, {SceneItemKind::Camera, ""},
            "Camera  " + formatNumber(scene.camera.centre.x) + ", " + formatNumber(scene.camera.centre.y) +
                "  x" + formatNumber(scene.camera.zoom));
    ImGui::Unindent(10);
    style::note(
        "o: silhouette shown   on: active   L C F: R-HRC occluder, collision, front mask. Every switch "
        "is one history entry of the scene.");
}

// ---- Right: the Inspector
// -----------------------------------------------------------------------------------

void SceneWorkspace::openingCells(Workbench& bench, const Shape& shape) {
    const std::optional<double> gap = narrowestOpening(shape);
    if (!gap) {
        return;
    }
    const auto& result = bench.preview().result();
    if (!result || !result->frame) {
        style::note("The opening in cells of the R-HRC grid shows with the first preview picture.");
        return;
    }
    const aether::TargetPlan& plan = result->frame->plan;
    if (!plan.transferOn || plan.transferCellM <= 0) {
        style::badge("~",
                     "the transfer did not run for this picture" +
                         (plan.transferOff.empty() ? std::string() : " (" + plan.transferOff + ")"),
                     style::warning);
        return;
    }
    const double cells = gapCells(*gap, plan.transferCellM);
    char line[200];
    std::snprintf(line, sizeof line,
                  "opening %.3f m = %.1f cells of the R-HRC grid (%.3f m/cell, %s, %d x %d)", *gap, cells,
                  plan.transferCellM, aether::profileName(plan.profile), plan.light.map.size.width,
                  plan.light.map.size.height);
    if (cells < 1) {
        style::badge("!", line, style::warning);
        style::note(
            "Under one cell the transfer cannot resolve the opening: the slit may close in the light. "
            "The geometry stays as it is; a finer profile or a wider gap shows it.");
    } else {
        style::faintText(line);
    }
    if (result->frame->maskMap.size.width > 0) {
        style::faintText("obstacle masks: " + formatNumber(result->frame->maskMap.cellWidth()) +
                         " m/cell (half the transfer's cell); " +
                         formatNumber(*gap / result->frame->maskMap.cellWidth()) +
                         " cells across the opening");
    }
}

void SceneWorkspace::obstacleInspector(Workbench& bench, Document& doc, const PreviewScene& scene,
                                       int index) {
    const SceneObstacle& o = scene.obstacles[std::size_t(index)];
    const std::size_t i = std::size_t(index);
    Fields f{bench, editor, doc, scene, "obstacles[" + o.id + "]"};
    const double now = bench.seconds();
    style::heading((std::string(shapeTitle(o.shape.kind)) + "  " + o.id).c_str());
    style::copyable("id", "obstacles[" + o.id + "]");
    if (!bench.preview().obstacles()) {
        style::badge("!", "Obstacles switch off: no role below reaches Aether now (preview only)",
                     style::warning);
    }
    if (!bench.preview().view.rhrcOcclusion) {
        style::badge("!", "R-HRC occlusion off: no obstacle blocks light now; collisions stay",
                     style::warning);
    }
    const std::vector<ShapeIssue> issues = checkShape(o.shape);
    auto fieldIssues = [&](const std::string& key) {
        for (const ShapeIssue& issue : issues) {
            if (issue.field == key || issue.field.rfind(key + "/", 0) == 0) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TableNextColumn();
                style::badge(issue.error ? "x" : "!", issue.message,
                             issue.error ? style::error : style::warning);
            }
        }
        if (const std::string* refused = editor.refusedText(o.id + "/" + key, now)) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TableNextColumn();
            style::badge("x", "not taken: " + *refused, style::error);
        }
    };
    // A shape field: the value is sent only when the shape stays valid.
    auto shapeNumber = [&](const char* label, const char* key, double value, float speed, double lo,
                           double hi, const char* format, const std::function<void(Shape&, double)>& set,
                           const std::string& tip = {}) {
        f.number(
            label, value, speed, lo, hi, format, std::string("Set ") + key + " of " + o.id,
            [&](PreviewScene& s, double v) {
                Shape shape = s.obstacles[i].shape;
                set(shape, v);
                for (const ShapeIssue& issue : checkShape(shape)) {
                    if (issue.error) {
                        editor.refuse(o.id + "/" + issue.field, issue.message, now);
                        editor.refuse(o.id + "/" + key, issue.message, now);
                        return false;
                    }
                }
                s.obstacles[i].shape = shape;
                return true;
            },
            tip);
        fieldIssues(key);
    };

    if (beginFields("obstacle")) {
        f.text("Name", o.name, "Rename " + o.id,
               [i](PreviewScene& s, const std::string& v) { s.obstacles[i].name = v; });
        f.toggle(
            "Active", o.enabled, (o.enabled ? "Deactivate " : "Activate ") + o.id,
            [i](PreviewScene& s, bool v) { s.obstacles[i].enabled = v; },
            "Takes part in the scene at all: every mask and its silhouette");
        f.toggle(
            "Locked", o.locked, (o.locked ? "Unlock " : "Lock ") + o.id,
            [i](PreviewScene& s, bool v) { s.obstacles[i].locked = v; }, "Not movable in the viewport");
        f.number(
            "Position x", o.pose.position.x, .01f, -1e4, 1e4, "%.3f m", "Move " + o.id,
            [i](PreviewScene& s, double v) {
                s.obstacles[i].pose.position.x = v;
                return true;
            },
            o.parent.empty() ? "metres, x right" : "metres, in the frame of " + o.parent);
        f.number(
            "Position y", o.pose.position.y, .01f, -1e4, 1e4, "%.3f m", "Move " + o.id,
            [i](PreviewScene& s, double v) {
                s.obstacles[i].pose.position.y = v;
                return true;
            },
            "metres, y down");
        f.number(
            "Rotation", o.pose.rotationDeg, .5f, -3600, 3600, "%.2f deg", "Rotate " + o.id,
            [i](PreviewScene& s, double v) {
                s.obstacles[i].pose.rotationDeg = v;
                return true;
            },
            "degrees, positive turns clockwise on screen (x towards y), about the anchor");
        ImGui::EndTable();
    }

    ImGui::SeparatorText("Shape");
    if (beginFields("shape")) {
        const Shape& s = o.shape;
        const bool box = s.kind == ShapeKind::Block || s.kind == ShapeKind::SlitWall;
        if (box) {
            shapeNumber("Width", "widthM", s.widthM, .01f, .001, 1e4, "%.3f m",
                        [](Shape& sh, double v) { sh.widthM = v; });
            shapeNumber("Height", "heightM", s.heightM, .01f, .001, 1e4, "%.3f m",
                        [](Shape& sh, double v) { sh.heightM = v; });
        }
        if (s.kind == ShapeKind::SlitWall) {
            f.integer(
                "Slits", s.slits, 0, 100, "Set slits of " + o.id,
                [&](PreviewScene& sc, int v) {
                    Shape shape = sc.obstacles[i].shape;
                    shape.slits = v;
                    if (!validShape(shape)) {
                        for (const ShapeIssue& issue : checkShape(shape)) {
                            if (issue.error) {
                                editor.refuse(o.id + "/slits", issue.message, now);
                            }
                        }
                        return false;
                    }
                    sc.obstacles[i].shape = shape;
                    return true;
                },
                "n slits leave n + 1 solid parts; 0 is a full wall");
            fieldIssues("slits");
            shapeNumber(
                "Gap", "gapM", s.gapM, .005f, 0, 1e3, "%.3f m", [](Shape& sh, double v) { sh.gapM = v; },
                "The width of each opening along the stacking direction; n x gap must stay below the "
                "length");
            f.row("Slits run", "Horizontal slits stack the parts along y (an upright wall)");
            int orientation = s.slitOrientation == SlitOrientation::Horizontal ? 0 : 1;
            const char* names[] = {"horizontal", "vertical"};
            if (ImGui::Combo("##orientation", &orientation, names, 2)) {
                PreviewScene next = scene;
                next.obstacles[i].shape.slitOrientation =
                    orientation == 0 ? SlitOrientation::Horizontal : SlitOrientation::Vertical;
                if (validShape(next.obstacles[i].shape)) {
                    f.once("Turn the slits of " + o.id, next);
                } else {
                    editor.refuse(o.id + "/orientation", "the slits do not fit along the other side", now);
                }
            }
            fieldIssues("orientation");
            const bool vertical = s.slitOrientation == SlitOrientation::Vertical;
            if (const std::optional<SlitLayout> layout =
                    slitLayout(vertical ? s.widthM : s.heightM, s.slits, s.gapM, nullptr, vertical)) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TableNextColumn();
                style::faintText(std::to_string(layout->parts.size()) + " parts of " +
                                 formatNumber(layout->partM) + " m, " +
                                 std::to_string(layout->openings.size()) + " openings of " +
                                 formatNumber(s.gapM) + " m");
            }
        }
        if (s.kind == ShapeKind::Disc) {
            shapeNumber(
                "Radius", "radiusM", s.radiusM, .01f, .001, 1e4, "%.3f m",
                [](Shape& sh, double v) { sh.radiusM = v; }, "Centred on the position");
        }
        if (s.kind == ShapeKind::Segment) {
            shapeNumber("From x", "from", s.from.x, .01f, -1e4, 1e4, "%.3f m",
                        [](Shape& sh, double v) { sh.from.x = v; });
            shapeNumber("From y", "from", s.from.y, .01f, -1e4, 1e4, "%.3f m",
                        [](Shape& sh, double v) { sh.from.y = v; });
            shapeNumber("To x", "to", s.to.x, .01f, -1e4, 1e4, "%.3f m",
                        [](Shape& sh, double v) { sh.to.x = v; });
            shapeNumber("To y", "to", s.to.y, .01f, -1e4, 1e4, "%.3f m",
                        [](Shape& sh, double v) { sh.to.y = v; });
            shapeNumber(
                "Thickness", "thicknessM", s.thicknessM, .005f, .001, 1e3, "%.3f m",
                [](Shape& sh, double v) { sh.thicknessM = v; }, "Round ends, like Aether's own segment");
        }
        if (s.kind == ShapeKind::Grating) {
            f.integer("Bars", s.bars, 1, 1000, "Set bars of " + o.id, [&](PreviewScene& sc, int v) {
                Shape shape = sc.obstacles[i].shape;
                shape.bars = v;
                if (!validShape(shape)) {
                    editor.refuse(o.id + "/bars", "the grating would not be valid", now);
                    return false;
                }
                sc.obstacles[i].shape = shape;
                return true;
            });
            fieldIssues("bars");
            shapeNumber("Bar thickness", "barThicknessM", s.barThicknessM, .002f, .001, 1e3, "%.3f m",
                        [](Shape& sh, double v) { sh.barThicknessM = v; });
            shapeNumber(
                "Spacing", "spacingM", s.spacingM, .002f, .001, 1e3, "%.3f m",
                [](Shape& sh, double v) { sh.spacingM = v; }, "The open gap between neighbouring bars");
            shapeNumber("Bar length", "lengthM", s.lengthM, .01f, .001, 1e4, "%.3f m",
                        [](Shape& sh, double v) { sh.lengthM = v; });
            shapeNumber(
                "Frame", "frameM", s.frameM, .002f, 0, 1e3, "%.3f m",
                [](Shape& sh, double v) { sh.frameM = v; }, "Width of a frame around the bars; 0: none");
            f.row("Bars run");
            int direction = s.barDirection == BarDirection::Vertical ? 0 : 1;
            const char* names[] = {"vertical", "horizontal"};
            if (ImGui::Combo("##direction", &direction, names, 2)) {
                PreviewScene next = scene;
                next.obstacles[i].shape.barDirection =
                    direction == 0 ? BarDirection::Vertical : BarDirection::Horizontal;
                f.once("Turn the bars of " + o.id, next);
            }
        }
        if (box || s.kind == ShapeKind::Grating) {
            shapeNumber(
                "Anchor x", "anchor", s.anchor.x, .01f, 0, 1, "%.2f",
                [](Shape& sh, double v) { sh.anchor.x = v; },
                "Which point of the box the position holds: 0 left, 1 right; the shape turns about it");
            shapeNumber(
                "Anchor y", "anchor", s.anchor.y, .01f, 0, 1, "%.2f",
                [](Shape& sh, double v) { sh.anchor.y = v; }, "0 top, 1 bottom");
        }
        ImGui::EndTable();
    }
    if (o.shape.kind == ShapeKind::Polygon) {
        const Shape& s = o.shape;
        for (std::size_t v = 0; v < s.vertices.size(); ++v) {
            ImGui::PushID(int(v));
            ImGui::AlignTextToFramePadding();
            ImGui::Text("%zu", v);
            ImGui::SameLine(30);
            double xy[2] = {s.vertices[v].x, s.vertices[v].y};
            ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - 70);
            const bool changed =
                ImGui::DragScalarN("##vertex", ImGuiDataType_Double, xy, 2, .01f, nullptr, nullptr, "%.3f");
            std::optional<PreviewScene> next;
            if (changed) {
                Shape shape = s;
                shape.vertices[v] = {xy[0], xy[1]};
                if (validShape(shape)) {
                    next = scene;
                    next->obstacles[i].shape = shape;
                } else {
                    editor.refuse(o.id + "/vertices",
                                  "vertex " + std::to_string(v) +
                                      " there would make the polygon cross itself or lose its area",
                                  now);
                }
            }
            f.live("Move vertex " + std::to_string(v) + " of " + o.id, next);
            ImGui::SameLine();
            if (ImGui::SmallButton("+")) {
                PreviewScene nextScene = scene;
                if (insertVertex(nextScene.obstacles[i].shape, int(v))) {
                    f.once("Add a vertex to " + o.id, nextScene);
                }
            }
            style::tip("Add a vertex in the middle of the edge to the next one");
            ImGui::SameLine();
            if (style::buttonOr("-", s.vertices.size() > 3, "A polygon keeps at least three vertices")) {
                PreviewScene nextScene = scene;
                if (removeVertex(nextScene.obstacles[i].shape, int(v))) {
                    f.once("Remove a vertex of " + o.id, nextScene);
                } else {
                    editor.refuse(o.id + "/vertices",
                                  "without vertex " + std::to_string(v) + " the polygon would not be valid",
                                  now);
                }
            }
            ImGui::PopID();
        }
        for (const ShapeIssue& issue : issues) {
            style::badge(issue.error ? "x" : "!", issue.field + ": " + issue.message,
                         issue.error ? style::error : style::warning);
        }
        if (const std::string* refused = editor.refusedText(o.id + "/vertices", now)) {
            style::badge("x", "not taken: " + *refused, style::error);
        }
        style::note(
            "Drag the vertex handles in the viewport (Select tool) or type them here; the outline closes "
            "by itself. A move that would make it cross itself is refused.");
    }
    openingCells(bench, o.shape);

    ImGui::SeparatorText("Roles (05.3)");
    if (ImGui::BeginTable("roles", 2, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg)) {
        ImGui::TableSetupColumn("role", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 9.5f);
        ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch);
        f.toggle(
            "Visible", o.visible, (o.visible ? "Hide " : "Show ") + o.id,
            [i](PreviewScene& s, bool v) { s.obstacles[i].visible = v; },
            "Its silhouette in the stand-in scene (the eye). It does not decide its optical role");
        f.toggle(
            "R-HRC Occluder", o.roles.rhrcOccluder, "Set R-HRC occluder of " + o.id,
            [i](PreviewScene& s, bool v) { s.obstacles[i].roles.rhrcOccluder = v; },
            "Its optical silhouette goes to Aether's light mask in the gameplay plane");
        f.number(
            "Transmission", o.roles.transmission * 100, .5f, 0, 100, "%.0f %%", "Set transmission of " + o.id,
            [i](PreviewScene& s, double v) {
                s.obstacles[i].roles.transmission = std::clamp(v / 100, 0.0, 1.0);
                return true;
            },
            "Share of light the covered part lets through: 0 % opaque, 100 % free. The mask gets the blocked "
            "share c (1 - t) of a covered share c; Aether adds the medium's own attenuation");
        f.toggle(
            "Collision", o.roles.collision, "Set collision of " + o.id,
            [i](PreviewScene& s, bool v) { s.obstacles[i].roles.collision = v; },
            "Particle Collision and Blocks Flow are one role in Aether: one collision mask serves the "
            "particles' contacts and the medium's walls, so they cannot be set apart");
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TableNextColumn();
        style::faintText("Particle Collision + Blocks Flow: one mask in Aether");
        f.toggle(
            "Front Mask", o.roles.frontMask, "Set front mask of " + o.id,
            [i](PreviewScene& s, bool v) { s.obstacles[i].roles.frontMask = v; },
            "It stands in front of the medium for the camera: the visible fog is cut where it is");
        f.row("Cast 3D Shadows");
        bool shadows = o.roles.cast3DShadows;
        ImGui::BeginDisabled();
        ImGui::Checkbox("##shadows", &shadows);
        ImGui::EndDisabled();
        style::tip(
            "Unavailable: no 3D renderer is connected to MichelsonMorley (the value is kept in the file)");
        ImGui::SameLine();
        style::faintText("unavailable: no 3D renderer link");
        f.colour(
            "Material", o.colour, "Set the colour of " + o.id,
            [i](PreviewScene& s, aether::Rgb v) { s.obstacles[i].colour = v; },
            "Linear colour of its silhouette in the stand-in scene. Absorption, coloured transmission and "
            "reflection: unavailable (the R-HRC transfer carries direct light only; no material model)");
        f.text("Note", o.note, "Note on " + o.id,
               [i](PreviewScene& s, const std::string& v) { s.obstacles[i].note = v; });
        ImGui::EndTable();
    }
    if (!o.parent.empty()) {
        style::note("Attached to " + o.parent + ": its position is in that object's frame.");
    }
}

void SceneWorkspace::lightInspector(Workbench& bench, Document& doc, const PreviewScene& scene, int index) {
    const std::size_t i = std::size_t(index);
    const SceneLight& l = scene.lights[i];
    Fields f{bench, editor, doc, scene, "lights[" + l.id + "]"};
    style::heading(("Light  " + l.id).c_str());
    style::copyable("id", "lights[" + l.id + "]");
    if (!bench.preview().view.sceneLights) {
        style::badge("!", "Scene lights are switched off in the preview (Lighting)", style::warning);
    }
    if (!beginFields("light")) {
        return;
    }
    f.text("Name", l.name, "Rename " + l.id,
           [i](PreviewScene& s, const std::string& v) { s.lights[i].name = v; });
    f.toggle("Active", l.enabled, (l.enabled ? "Switch off " : "Switch on ") + l.id,
             [i](PreviewScene& s, bool v) { s.lights[i].enabled = v; });
    f.row("Shape", "A light has a finite size, never a point");
    int shape = int(l.shape);
    const char* shapes[] = {"disc", "segment", "box"};
    if (ImGui::Combo("##shape", &shape, shapes, 3)) {
        PreviewScene next = scene;
        next.lights[i].shape = aether::SourceShape(shape);
        f.once("Set the shape of " + l.id, next);
    }
    f.number("Position x", l.pose.position.x, .01f, -1e4, 1e4, "%.3f m", "Move " + l.id,
             [i](PreviewScene& s, double v) {
                 s.lights[i].pose.position.x = v;
                 return true;
             });
    f.number("Position y", l.pose.position.y, .01f, -1e4, 1e4, "%.3f m", "Move " + l.id,
             [i](PreviewScene& s, double v) {
                 s.lights[i].pose.position.y = v;
                 return true;
             });
    f.number(
        "Direction", l.pose.rotationDeg, .5f, -3600, 3600, "%.1f deg", "Turn " + l.id,
        [i](PreviewScene& s, double v) {
            s.lights[i].pose.rotationDeg = v;
            return true;
        },
        "The beam's direction of a directional light (and the turn of a segment or a box)");
    if (l.shape == aether::SourceShape::Box) {
        f.number("Half width", l.halfSize.x, .005f, .001, 1e3, "%.3f m", "Size " + l.id,
                 [i](PreviewScene& s, double v) {
                     s.lights[i].halfSize.x = v;
                     return true;
                 });
        f.number("Half height", l.halfSize.y, .005f, .001, 1e3, "%.3f m", "Size " + l.id,
                 [i](PreviewScene& s, double v) {
                     s.lights[i].halfSize.y = v;
                     return true;
                 });
    } else {
        f.number("Radius", l.radiusM, .002f, .001, 1e3, "%.3f m", "Size " + l.id,
                 [i](PreviewScene& s, double v) {
                     s.lights[i].radiusM = v;
                     return true;
                 });
    }
    if (l.shape == aether::SourceShape::Segment) {
        f.number("End x", l.to.x, .01f, -1e4, 1e4, "%.3f m", "Set the end of " + l.id,
                 [i](PreviewScene& s, double v) {
                     s.lights[i].to.x = v;
                     return true;
                 });
        f.number("End y", l.to.y, .01f, -1e4, 1e4, "%.3f m", "Set the end of " + l.id,
                 [i](PreviewScene& s, double v) {
                     s.lights[i].to.y = v;
                     return true;
                 });
    }
    f.colour(
        "Colour", l.colour, "Set the colour of " + l.id,
        [i](PreviewScene& s, aether::Rgb v) { s.lights[i].colour = v; }, "Linear RGB");
    f.number(
        "Intensity", l.intensity, .05f, 0, 1e6, "%.3g", "Set the intensity of " + l.id,
        [i](PreviewScene& s, double v) {
            s.lights[i].intensity = v;
            return true;
        },
        "A receiver 1 m away in open space gets intensity / (2 pi)");
    f.toggle("Directional", l.directional, "Set directional of " + l.id,
             [i](PreviewScene& s, bool v) { s.lights[i].directional = v; });
    if (l.directional) {
        f.number(
            "Aperture", l.apertureDeg, .5f, 1, 360, "%.1f deg", "Set the aperture of " + l.id,
            [i](PreviewScene& s, double v) {
                s.lights[i].apertureDeg = v;
                return true;
            },
            "Full opening of the beam");
    }
    f.number(
        "Housing", l.housingM, .005f, 0, 1e3, "%.3f m", "Set the housing of " + l.id,
        [i](PreviewScene& s, double v) {
            s.lights[i].housingM = v;
            return true;
        },
        "Size of the lamp's housing: its own silhouette does not close its opening");
    f.toggle(
        "Opaque", l.opaque, "Set opaque of " + l.id, [i](PreviewScene& s, bool v) { s.lights[i].opaque = v; },
        "The housing blocks light from behind");
    ImGui::EndTable();
    style::note(
        "3D lamps (alsoIn3D): unavailable, no 3D renderer link. A light edit while paused shows at once "
        "(lights never change the history).");
}

void SceneWorkspace::fogInspector(Workbench& bench, Document& doc, const PreviewScene& scene) {
    Fields f{bench, editor, doc, scene, "fog"};
    const SceneFog& fog = scene.fog;
    style::heading("Fog");
    if (!beginFields("fog")) {
        return;
    }
    f.toggle(
        "Visible", fog.visible, fog.visible ? "Hide fog" : "Show fog",
        [](PreviewScene& s, bool v) { s.fog.visible = v; },
        "The fog is seen (off: Aether's FogMode None for the preview; the medium still runs and moves "
        "particles)");
    f.toggle(
        "Simulate", fog.simulate, "Set fog simulation", [](PreviewScene& s, bool v) { s.fog.simulate = v; },
        "The CPU medium is stepped (off: particles follow wind and swirl only). Changes the history: "
        "replays");
    using Set = std::function<void(aether::MediumSettings&, double)>;
    auto medium = [&](const char* label, double value, float speed, double lo, double hi, const char* format,
                      const Set& set, const std::string& tip) {
        f.number(
            label, value, speed, lo, hi, format, std::string("Set fog ") + label,
            [&](PreviewScene& s, double v) {
                set(s.fog.medium, v);
                return true;
            },
            tip + " (history: replays)");
    };
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    style::heading("Medium");
    medium(
        "Atmosphere", fog.medium.atmosphere, .005f, 0, 100, "%.3f",
        [](auto& m, double v) { m.atmosphere = v; }, "Density of the air everywhere");
    medium(
        "Gradient", fog.medium.atmosphereGradient, .005f, -100, 100, "%.3f /m",
        [](auto& m, double v) { m.atmosphereGradient = v; },
        "Change of it per metre downwards (low fog: positive)");
    medium(
        "Reference y", fog.medium.atmosphereReferenceY, .05f, -1e4, 1e4, "%.2f m",
        [](auto& m, double v) { m.atmosphereReferenceY = v; }, "Where the atmosphere has its base value");
    medium(
        "Wind x", fog.medium.wind.x, .01f, -100, 100, "%.2f m/s", [](auto& m, double v) { m.wind.x = v; },
        "Wind");
    medium(
        "Wind y", fog.medium.wind.y, .01f, -100, 100, "%.2f m/s", [](auto& m, double v) { m.wind.y = v; },
        "Wind");
    medium(
        "Swirl", fog.medium.swirl, .01f, 0, 100, "%.2f m/s", [](auto& m, double v) { m.swirl = v; },
        "Typical speed of the turbulence");
    medium(
        "Swirl size", fog.medium.swirlSizeM, .05f, .01, 1e3, "%.2f m",
        [](auto& m, double v) { m.swirlSizeM = v; }, "Size of its eddies");
    medium(
        "Swirl time", fog.medium.swirlSeconds, .05f, .01, 1e3, "%.2f s",
        [](auto& m, double v) { m.swirlSeconds = v; }, "Time for its pattern to change");
    medium(
        "Push fade", fog.medium.pushFade, .01f, 0, 100, "%.2f /s", [](auto& m, double v) { m.pushFade = v; },
        "How fast pushes fade");
    medium(
        "Decay", fog.medium.decay, .005f, 0, 100, "%.3f /s", [](auto& m, double v) { m.decay = v; },
        "Share of dynamic density lost per second");
    medium(
        "Max density", fog.medium.maxDensity, .5f, 0, 1e4, "%.1f",
        [](auto& m, double v) { m.maxDensity = v; }, "Upper bound of dynamic density");
    f.integer(
        "Seed", int(fog.medium.seed), 0, 1 << 30, "Set the fog's seed",
        [](PreviewScene& s, int v) {
            s.fog.medium.seed = std::uint32_t(v);
            return true;
        },
        "The medium's own seed (history)");
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    style::heading("Look");
    using SetLook = std::function<void(aether::FogLook&, float)>;
    auto look = [&](const char* label, float value, float speed, double lo, double hi, const char* format,
                    const SetLook& set, const std::string& tip) {
        f.number(
            label, double(value), speed, lo, hi, format, std::string("Set fog ") + label,
            [&](PreviewScene& s, double v) {
                set(s.fog.look, float(v));
                return true;
            },
            tip + " (look: shows at once)");
    };
    look(
        "Sigma view", fog.look.sigmaView, .01f, 0, 100, "%.3f", [](auto& l, float v) { l.sigmaView = v; },
        "Extinction towards the camera, per unit of density per metre");
    look(
        "Depth", fog.look.depthM, .01f, 0, 100, "%.2f m", [](auto& l, float v) { l.depthM = v; },
        "Effective depth of the layer (an artistic value)");
    look(
        "Sigma plane", fog.look.sigmaPlane, .01f, 0, 100, "%.3f", [](auto& l, float v) { l.sigmaPlane = v; },
        "Extinction along the plane, for the transfer's transmittance");
    look(
        "Scatter gain", fog.look.scatterGain, .01f, 0, 100, "%.3f",
        [](auto& l, float v) { l.scatterGain = v; }, "Gain of the scattered light");
    look(
        "Bloom share", fog.look.bloomScale, .01f, 0, 1, "%.3f", [](auto& l, float v) { l.bloomScale = v; },
        "Share of the lit fog handed to the bloom; 0: fog does not bloom");
    f.colour(
        "Ambient", fog.look.ambient, "Set fog ambient",
        [](PreviewScene& s, aether::Rgb v) { s.fog.look.ambient = v; },
        "Light every bit of fog scatters regardless of sources (linear)");
    f.colour(
        "Scatter colour", fog.look.scatterColour, "Set fog scatter colour",
        [](PreviewScene& s, aether::Rgb v) { s.fog.look.scatterColour = v; }, "Linear");
    ImGui::EndTable();
    style::buttonOr(
        "Add local fog region", false,
        "Unavailable: Aether's medium has one global atmosphere (MediumSettings::atmosphere and its "
        "gradient); local regions need a density map input Aether does not take");
    style::faintText("local fog regions: unavailable (one global atmosphere in Aether)");
}

void SceneWorkspace::cameraInspector(Workbench& bench, Document& doc, const PreviewScene& scene) {
    Fields f{bench, editor, doc, scene, "camera"};
    style::heading("Camera");
    if (!beginFields("camera")) {
        return;
    }
    f.number("Centre x", scene.camera.centre.x, .02f, -1e4, 1e4, "%.2f m", "Move the camera",
             [](PreviewScene& s, double v) {
                 s.camera.centre.x = v;
                 return true;
             });
    f.number("Centre y", scene.camera.centre.y, .02f, -1e4, 1e4, "%.2f m", "Move the camera",
             [](PreviewScene& s, double v) {
                 s.camera.centre.y = v;
                 return true;
             });
    f.number(
        "Zoom", scene.camera.zoom, .01f, .05, 50, "%.3f", "Zoom the camera",
        [](PreviewScene& s, double v) {
            s.camera.zoom = v;
            return true;
        },
        "1 fits a 16 x 10 m working area (prkos::Camera)");
    f.integer(
        "Viewport w", scene.camera.viewportWidth, 16, 8192, "Set the reference viewport",
        [](PreviewScene& s, int v) {
            s.camera.viewportWidth = v;
            return true;
        },
        "The reference viewport the simulation sees, whatever the preview's size");
    f.integer("Viewport h", scene.camera.viewportHeight, 16, 8192, "Set the reference viewport",
              [](PreviewScene& s, int v) {
                  s.camera.viewportHeight = v;
                  return true;
              });
    ImGui::EndTable();
    style::note("The camera belongs to the history (it places the simulated area): an edit replays. Its path "
                "keys and cuts are tracks and events (the timeline). The viewport's own zoom and pan never "
                "move it.");
}

void SceneWorkspace::sceneInspector(Workbench& bench, Document& doc, const PreviewScene& scene) {
    Fields f{bench, editor, doc, scene, ""};
    style::heading(("Scene  " + scene.id).c_str());
    style::faintText(doc.relativePath());
    if (beginFields("scene")) {
        f.text("Name", scene.name, "Rename the scene",
               [](PreviewScene& s, const std::string& v) { s.name = v; });
        f.integer(
            "Seed", int(scene.seed), 0, 1 << 30, "Set the scenario seed",
            [](PreviewScene& s, int v) {
                s.seed = std::uint32_t(v);
                return true;
            },
            "The scenario seed the file keeps; instances derive theirs from it and their id. The transport's "
            "seed is the preview's (it replays with its own)");
        f.row("Step", "dt of the run; 1/120 s is the game's step");
        const double dt = scene.stepSeconds;
        const char* stepText = std::abs(dt - 1.0 / 60) < 1e-12    ? "1/60 s"
                               : std::abs(dt - 1.0 / 120) < 1e-12 ? "1/120 s (the game's)"
                                                                  : "custom";
        if (ImGui::BeginCombo("##step", stepText)) {
            for (const auto& [text, value] :
                 {std::pair{"1/60 s", 1.0 / 60}, std::pair{"1/120 s (the game's)", 1.0 / 120}}) {
                if (ImGui::Selectable(text, std::abs(dt - value) < 1e-12)) {
                    PreviewScene next = scene;
                    next.stepSeconds = value;
                    f.once("Set the step", next);
                }
            }
            ImGui::EndCombo();
        }
        f.number(
            "Duration", scene.durationSeconds, .05f, .1, 3600, "%.2f s", "Set the duration",
            [](PreviewScene& s, double v) {
                s.durationSeconds = v;
                return true;
            },
            "Length of the timeline (the default loop's out point)");
        f.number(
            "Margin", scene.marginM, .05f, 0, 100, "%.2f m", "Set the margin",
            [](PreviewScene& s, double v) {
                s.marginM = v;
                return true;
            },
            "Sources and obstacles this far outside the view still count");
        f.colour(
            "Background", scene.background, "Set the background",
            [](PreviewScene& s, aether::Rgb v) { s.background = v; }, "Linear colour of the stand-in scene");
        f.text("Scale note", scene.scaleNote, "Set the scale note",
               [](PreviewScene& s, const std::string& v) { s.scaleNote = v; });
        ImGui::EndTable();
    }
    ImGui::Text("%zu instances, %zu obstacles, %zu lights, %zu tracks, %zu events", scene.instances.size(),
                scene.obstacles.size(), scene.lights.size(), scene.tracks.size(), scene.events.size());
    if (!editor.lastRead().unknownFields.empty()) {
        ImGui::SeparatorText("Fields this version keeps without reading");
        for (const std::string& p : editor.lastRead().unknownFields) {
            ImGui::BulletText("%s", p.c_str());
        }
    }
}

void SceneWorkspace::instanceInspector(Workbench& bench, Document& doc, const PreviewScene& scene,
                                       int index) {
    const std::size_t i = std::size_t(index);
    const SceneInstance& in = scene.instances[i];
    Preview& preview = bench.preview();
    Fields f{bench, editor, doc, scene, "instances[" + in.id + "]"};
    style::heading(("Instance  " + in.id).c_str());
    style::copyable("id", "instances[" + in.id + "]");
    if (preview.mode() == PreviewMode::Solo) {
        style::badge("~",
                     "Preview Solo plays " + preview.soloEffect() + " alone: Play Scene shows the instances",
                     style::warning);
    }
    if (beginFields("instance")) {
        f.row("Effect", "The definition it plays, by id: the effect file stays Aether's own");
        if (ImGui::BeginCombo("##effect", in.effect.c_str())) {
            for (const std::string& id : bench.catalog().effectIds()) {
                if (ImGui::Selectable(id.c_str(), id == in.effect)) {
                    PreviewScene next = scene;
                    next.instances[i].effect = id;
                    next.instances[i].parameters.clear();
                    f.once("Play " + id + " in " + in.id, next);
                }
            }
            ImGui::EndCombo();
        }
        if (const std::string missing = missingEffect(bench, in.effect); !missing.empty()) {
            style::badge("!", missing + ": the scene runs without this instance. Pick another effect above",
                         style::warning);
            if (ImGui::SmallButton("Reload Library##instance")) {
                bench.catalog().rescan();
            }
            style::tip("Read the effect files again (after the file was added or fixed outside)");
        }
        f.number("Position x", in.pose.position.x, .01f, -1e4, 1e4, "%.3f m", "Move " + in.id,
                 [i](PreviewScene& s, double v) {
                     s.instances[i].pose.position.x = v;
                     return true;
                 });
        f.number("Position y", in.pose.position.y, .01f, -1e4, 1e4, "%.3f m", "Move " + in.id,
                 [i](PreviewScene& s, double v) {
                     s.instances[i].pose.position.y = v;
                     return true;
                 });
        f.number("Rotation", in.pose.rotationDeg, .5f, -3600, 3600, "%.1f deg", "Rotate " + in.id,
                 [i](PreviewScene& s, double v) {
                     s.instances[i].pose.rotationDeg = v;
                     return true;
                 });
        f.number("Scale", in.scale, .01f, .01, 100, "%.3f", "Scale " + in.id, [i](PreviewScene& s, double v) {
            s.instances[i].scale = v;
            return true;
        });
        f.toggle(
            "Starts by time", in.startSeconds.has_value(), "Set how " + in.id + " starts",
            [i](PreviewScene& s, bool v) {
                s.instances[i].startSeconds = v ? std::optional<double>(0.0) : std::nullopt;
            },
            "On: at a time of the scene; off: only by start events");
        if (in.startSeconds) {
            f.number(
                "Start", *in.startSeconds, .005f, 0, 3600, "%.3f s", "Move the start of " + in.id,
                [i](PreviewScene& s, double v) {
                    s.instances[i].startSeconds = v;
                    return true;
                },
                "Scene seconds; the effect's own timing never changes (that is the effect's timeline)");
        }
        f.row("End rule");
        int rule = int(in.end);
        const char* rules[] = {"natural (ends by itself)", "stop at (gentle)", "kill at (at once)"};
        if (ImGui::Combo("##end", &rule, rules, 3)) {
            PreviewScene next = scene;
            next.instances[i].end = EndRule(rule);
            if (next.instances[i].end != EndRule::Natural && next.instances[i].endSeconds <= 0) {
                next.instances[i].endSeconds = 1;
            }
            f.once("Set the end rule of " + in.id, next);
        }
        if (in.end != EndRule::Natural) {
            f.number(
                "End after", in.endSeconds, .005f, 0, 3600, "%.3f s", "Set the end of " + in.id,
                [i](PreviewScene& s, double v) {
                    s.instances[i].endSeconds = v;
                    return true;
                },
                in.end == EndRule::StopAt ? "No new emission from then; what lives finishes"
                                          : "Removed at once; smoke it made stays in the medium");
        }
        f.toggle(
            "Explicit seed", in.seed.has_value(), "Set the seed of " + in.id,
            [&](PreviewScene& s, bool v) {
                s.instances[i].seed =
                    v ? std::optional<std::uint32_t>(instanceSeed(scene, in)) : std::nullopt;
            },
            "Off: derived from the scenario seed and the instance's id, so reordering never changes it");
        if (in.seed) {
            f.integer("Seed", int(*in.seed), 0, 1 << 30, "Set the seed of " + in.id,
                      [i](PreviewScene& s, int v) {
                          s.instances[i].seed = std::uint32_t(v);
                          return true;
                      });
        } else {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TableNextColumn();
            style::faintText("derived seed " + std::to_string(instanceSeed(scene, in)));
        }
        f.row("Attached to", "An obstacle, a light or an instance it moves with");
        if (ImGui::BeginCombo("##parent", in.parent.empty() ? "(nothing)" : in.parent.c_str())) {
            std::vector<std::string> ids{""};
            for (const SceneObstacle& o : scene.obstacles) {
                ids.push_back(o.id);
            }
            for (const SceneLight& l : scene.lights) {
                ids.push_back(l.id);
            }
            for (const SceneInstance& other : scene.instances) {
                if (other.id != in.id) {
                    ids.push_back(other.id);
                }
            }
            for (const std::string& id : ids) {
                if (ImGui::Selectable(id.empty() ? "(nothing)" : id.c_str(), id == in.parent)) {
                    PreviewScene next = scene;
                    next.instances[i].parent = id;
                    if (checkScene(next).empty()) {
                        f.once("Attach " + in.id + " to " + (id.empty() ? "nothing" : id), next);
                    } else {
                        bench.note("Attaching " + in.id + " to " + id +
                                       " is refused: " + checkScene(next).front().text(),
                                   Message::Level::Warning);
                    }
                }
            }
            ImGui::EndCombo();
        }
        if (!in.parent.empty()) {
            f.row("When it ends");
            int detach = int(in.onParentEnd);
            const char* rulesDetach[] = {"stay", "stop", "kill"};
            if (ImGui::Combo("##detach", &detach, rulesDetach, 3)) {
                PreviewScene next = scene;
                next.instances[i].onParentEnd = DetachRule(detach);
                f.once("Set what " + in.id + " does when its parent ends", next);
            }
        }
        f.integer(
            "Repeats", in.repeat.count, 1, maxRepeats, "Set the repeats of " + in.id,
            [i](PreviewScene& s, int v) {
                s.instances[i].repeat.count = v;
                return true;
            },
            "Activations at a fixed interval (a sequence of explosions); at most 1000");
        if (in.repeat.count > 1) {
            f.number("Interval", in.repeat.intervalSeconds, .005f, .001, 3600, "%.3f s",
                     "Set the interval of " + in.id, [i](PreviewScene& s, double v) {
                         s.instances[i].repeat.intervalSeconds = v;
                         return true;
                     });
            f.number(
                "Offset x", in.repeat.offset.x, .01f, -1e3, 1e3, "%.3f m", "Set the offset of " + in.id,
                [i](PreviewScene& s, double v) {
                    s.instances[i].repeat.offset.x = v;
                    return true;
                },
                "Added to the position per activation");
            f.number("Offset y", in.repeat.offset.y, .01f, -1e3, 1e3, "%.3f m", "Set the offset of " + in.id,
                     [i](PreviewScene& s, double v) {
                         s.instances[i].repeat.offset.y = v;
                         return true;
                     });
        }
        ImGui::EndTable();
    }
    const int users = instancesUsing(scene, in.effect);
    if (ImGui::Button("Edit Definition")) {
        if (const CatalogEntry* e = bench.catalog().findEffect(in.effect)) {
            bench.switchWorkspace("Scene");
            bench.load(e->relativePath);
            bench.showWorkspace("Effect");
            bench.note("Editing the definition of " + in.effect + ": used by " + std::to_string(users) +
                       (users == 1 ? " instance" : " instances") + " in " + scene.id +
                       "; a change reaches every one of them");
        } else {
            bench.note("No effect file has the id " + in.effect, Message::Level::Warning);
        }
    }
    ImGui::SameLine();
    style::faintText("used by " + std::to_string(users) + (users == 1 ? " instance" : " instances") +
                     " here");

    // Parameters: definition -> instance override -> preview override.
    ImGui::SeparatorText("Parameters (value chain)");
    const Json* effect = effectJson(bench, in.effect);
    if (!effect) {
        style::note("The effect " + in.effect +
                    " is not loaded (no open document, no file read yet): its "
                    "parameters show when it is.");
        return;
    }
    const std::vector<ArtistParameter> params = artistParameters(*effect);
    if (params.empty()) {
        style::note(in.effect + " has no parameters.");
    }
    for (std::size_t k = 0; k < params.size(); ++k) {
        const ArtistParameter& p = params[k];
        ImGui::PushID(int(k));
        std::optional<double> own;
        for (const auto& [name, value] : in.parameters) {
            if (name == p.name) {
                own = value;
            }
        }
        const std::optional<double> temporary = preview.overrideOf(in.id, p.name);
        const ValueChain chain = parameterValueChain(*effect, p.name, own, temporary);
        ImGui::TextUnformatted(p.name.c_str());
        ImGui::SameLine();
        style::faintText((p.unit.empty() ? "" : "(" + p.unit + ")  ") + valueSourceName(chain.source));
        style::tip(chain.resetText);
        double v = chain.value && chain.value->is_number() ? chain.value->get<double>() : p.defaultValue;
        ImGui::SetNextItemWidth(-120);
        ImGui::BeginDisabled(!p.tunable);
        const bool changed = ImGui::SliderScalar("##value", ImGuiDataType_Double, &v, &p.minimum, &p.maximum,
                                                 "%.4g", ImGuiSliderFlags_AlwaysClamp);
        ImGui::EndDisabled();
        if (!p.tunable) {
            style::tip("Not tunable on instances (tunable: false): only the definition sets it");
        } else {
            style::tip("The instance's override (saved in the scene). Ctrl+click types a number; Esc while "
                       "dragging restores");
        }
        std::optional<PreviewScene> next;
        if (changed && p.tunable) {
            next = scene;
            auto& list = next->instances[i].parameters;
            const auto at = std::find_if(list.begin(), list.end(),
                                         [&](const auto& entry) { return entry.first == p.name; });
            if (at != list.end()) {
                at->second = v;
            } else {
                list.emplace_back(p.name, v);
            }
        }
        f.live("Override " + p.name + " of " + in.id, next);
        ImGui::SameLine();
        const bool canReset =
            chain.source == ValueSource::InstanceOverride || chain.source == ValueSource::PreviewOverride;
        if (style::buttonOr("Reset", canReset, "The definition's value is in effect")) {
            if (chain.source == ValueSource::PreviewOverride) {
                preview.setOverride(in.id, p.name, std::nullopt);
            } else {
                PreviewScene nextScene = scene;
                std::erase_if(nextScene.instances[i].parameters,
                              [&](const auto& entry) { return entry.first == p.name; });
                f.once("Reset " + p.name + " of " + in.id, nextScene);
            }
        }
        if (canReset) {
            style::tip(chain.resetText);
        }
        ImGui::SameLine();
        if (style::buttonOr("Promote", own.has_value(), "No instance override to promote")) {
            promote(bench, in.effect, in.id, p.name, *own);
        }
        style::tip(
            "Promote to Definition: write this instance's value into the effect as the parameter's default "
            "(an explicit command: one history entry in the effect, one in the scene; both undoable)");
        ImGui::PopID();
    }
}

void SceneWorkspace::groupInspector(Workbench& bench, Document& doc, const PreviewScene& scene,
                                    const std::vector<SceneItem>& items) {
    style::heading((std::to_string(items.size()) + " items").c_str());
    std::vector<int> obstacles;
    for (const SceneItem& item : items) {
        ImGui::BulletText("%s %s", kindLabel(item.kind), item.id.c_str());
        if (item.kind == SceneItemKind::Obstacle) {
            obstacles.push_back(obstacleIndex(scene, item.id));
        }
    }
    style::note(
        "Move, rotate and scale them together in the viewport; Duplicate, Delete and Lock act on all of "
        "them as one history entry.");
    if (obstacles.empty()) {
        return;
    }
    ImGui::SeparatorText("Roles of the selected obstacles");
    auto all = [&](const char* label, auto get, auto set, const char* tip) {
        int on = 0;
        for (const int o : obstacles) {
            on += get(scene.obstacles[std::size_t(o)]) ? 1 : 0;
        }
        const bool mixed = on != 0 && on != int(obstacles.size());
        bool v = on == int(obstacles.size());
        if (mixed) {
            ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, true);
        }
        if (ImGui::Checkbox(label, &v)) {
            PreviewScene next = scene;
            for (const int o : obstacles) {
                set(next.obstacles[std::size_t(o)], v);
            }
            editor.apply(bench, doc, next,
                         std::string("Set ") + label + " of " + std::to_string(obstacles.size()) +
                             " obstacles",
                         "obstacles");
        }
        if (mixed) {
            ImGui::PopItemFlag();
        }
        style::tip(std::string(tip) + (mixed ? " (mixed)" : ""));
    };
    all(
        "Visible", [](const SceneObstacle& o) { return o.visible; },
        [](SceneObstacle& o, bool v) { o.visible = v; }, "Their silhouettes");
    all(
        "Active", [](const SceneObstacle& o) { return o.enabled; },
        [](SceneObstacle& o, bool v) { o.enabled = v; }, "In the scene at all");
    all(
        "R-HRC Occluder", [](const SceneObstacle& o) { return o.roles.rhrcOccluder; },
        [](SceneObstacle& o, bool v) { o.roles.rhrcOccluder = v; }, "They block light");
    all(
        "Collision", [](const SceneObstacle& o) { return o.roles.collision; },
        [](SceneObstacle& o, bool v) { o.roles.collision = v; }, "Particles and flow (one mask in Aether)");
    all(
        "Front Mask", [](const SceneObstacle& o) { return o.roles.frontMask; },
        [](SceneObstacle& o, bool v) { o.roles.frontMask = v; }, "They cut the visible fog");
    all(
        "Locked", [](const SceneObstacle& o) { return o.locked; },
        [](SceneObstacle& o, bool v) { o.locked = v; }, "Not movable in the viewport");
}

void SceneWorkspace::promote(Workbench& bench, const std::string& effect, const std::string& instance,
                             const std::string& parameter, double value) {
    Document* effectDoc = effectDocument(bench, effect);
    if (!effectDoc) {
        const CatalogEntry* e = bench.catalog().findEffect(effect);
        if (!e) {
            bench.note("No effect file has the id " + effect, Message::Level::Warning);
            return;
        }
        bench.load(e->relativePath);
        pending = PendingPromote{effect, instance, parameter, value};
        bench.note("Opening " + e->relativePath + " to promote " + parameter + " into it");
        return;
    }
    if (!effectDoc->json()) {
        pending = PendingPromote{effect, instance, parameter, value};
        return;
    }
    pending.reset();
    const ModelEdit e = promoteToDefinition(*effectDoc->json(), parameter, value);
    if (!e) {
        bench.note(e.error, Message::Level::Warning);
        return;
    }
    const EditOutcome done = effectDoc->edit(e.description, e.target, e.text);
    report(bench, done);
    if (!done.ok) {
        return;
    }
    Document* sceneDoc = editor.document(bench);
    const PreviewScene* scene = sceneDoc ? editor.scene(*sceneDoc) : nullptr;
    if (sceneDoc && scene) {
        PreviewScene next = *scene;
        if (const int i = instanceIndex(next, instance); i >= 0) {
            std::erase_if(next.instances[std::size_t(i)].parameters,
                          [&](const auto& entry) { return entry.first == parameter; });
            editor.apply(bench, *sceneDoc, next,
                         "Promote " + parameter + " of " + instance + " to the definition",
                         "instances[" + instance + "]");
        }
    }
    bench.note(
        "Promoted " + parameter + " = " + formatNumber(value) + " into " + effect +
        " (Save Effect keeps it; Undo in each document takes it back); the instance's override is gone");
}

void SceneWorkspace::right(Workbench& bench) {
    Document* doc = editor.document(bench);
    if (!doc) {
        style::note(
            "No scene open. The Inspector shows the selected instance, obstacle, light, fog, camera, or "
            "the scene itself.");
        return;
    }
    const PreviewScene* scene = editor.scene(*doc);
    if (!scene) {
        style::faintText("reading...");
        return;
    }
    if (pending) {
        const PendingPromote p = *pending;
        if (Document* e = effectDocument(bench, p.effect); e && e->json()) {
            promote(bench, p.effect, p.instance, p.parameter, p.value);
        }
    }
    const std::string why = editor.refusal(*doc);
    if (!why.empty()) {
        style::badge("o", why, style::warning);
    }
    const std::vector<SceneItem> items = editor.selected(bench);
    if (ImGui::BeginChild("scene-inspector", {0, 0}, ImGuiChildFlags_None)) {
        ImGui::BeginDisabled(!why.empty());
        if (items.size() > 1) {
            groupInspector(bench, *doc, *scene, items);
        } else if (items.empty() || items[0].kind == SceneItemKind::Scene) {
            sceneInspector(bench, *doc, *scene);
        } else {
            const SceneItem& item = items[0];
            switch (item.kind) {
            case SceneItemKind::Obstacle:
                obstacleInspector(bench, *doc, *scene, obstacleIndex(*scene, item.id));
                break;
            case SceneItemKind::Light:
                lightInspector(bench, *doc, *scene, lightIndex(*scene, item.id));
                break;
            case SceneItemKind::Instance:
                instanceInspector(bench, *doc, *scene, instanceIndex(*scene, item.id));
                break;
            case SceneItemKind::Fog:
                fogInspector(bench, *doc, *scene);
                break;
            case SceneItemKind::Camera:
                cameraInspector(bench, *doc, *scene);
                break;
            case SceneItemKind::Scene:
                break;
            }
        }
        ImGui::EndDisabled();
    }
    ImGui::EndChild();
}

// ---- Bottom: the scene-level timeline
// ----------------------------------------------------------------------

void SceneWorkspace::bottom(Workbench& bench) {
    Document* doc = editor.document(bench);
    const PreviewScene* scene = doc ? editor.scene(*doc) : nullptr;
    if (!doc || !scene) {
        style::note(
            "No scene open: the scene-level timeline shows its instances' starts and ends, its events "
            "and its tracks.");
        return;
    }
    if (ImGui::BeginTabBar("scene-bottom")) {
        if (ImGui::BeginTabItem("Timeline (scene level)")) {
            timeline(bench, *doc, *scene);
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
}

void SceneWorkspace::timeline(Workbench& bench, Document& doc, const PreviewScene& scene) {
    PreviewClock& clock = bench.preview().clock();
    const double dt = clock.stepSeconds();
    Selection& selection = bench.selection(workspaceName);
    const bool editable = editor.refusal(doc).empty();
    auto snapped = [&](double t) { return std::max(0.0, std::round(t / dt) * dt); };

    double end = std::max(1.0, scene.durationSeconds);
    std::vector<double> natural(scene.instances.size(), 0);
    for (std::size_t i = 0; i < scene.instances.size(); ++i) {
        const SceneInstance& in = scene.instances[i];
        const Json* effect = effectJson(bench, in.effect);
        natural[i] = effect ? naturalSeconds(*effect) : 0;
        const double start = in.startSeconds.value_or(0);
        const double last = start + (in.repeat.count - 1) * in.repeat.intervalSeconds;
        end = std::max(end, last + (in.end == EndRule::Natural ? natural[i] : in.endSeconds));
    }
    for (const SceneEvent& e : scene.events) {
        end = std::max(end, e.atSeconds);
    }
    for (const SceneTrack& t : scene.tracks) {
        if (!t.keys.empty()) {
            end = std::max(end, t.keys.back().atSeconds);
        }
    }
    const double span = timelineSpan > 0 ? timelineSpan : std::clamp(end * 1.05, 1.0, 600.0);

    ImGui::TextDisabled(
        "Scene level of %s  |  scene seconds  |  moving an instance's start changes only this scene, "
        "never the effect's own timing  |  snap %s s",
        scene.id.c_str(), formatNumber(dt).c_str());
    ImGui::SameLine();
    if (ImGui::SmallButton("Fit")) {
        timelineSpan = 0;
    }
    style::tip(
        "Ctrl+wheel zooms; click the ruler to move the time; drag a start or an end, an event or a key "
        "(Esc while dragging restores; one history entry per drag); double click a mark to go there. Bars: "
        "activations (pale: an effect ending by itself, its length estimated from emission and particle "
        "life); ticks under them: what the run applied (x: refused).");

    const float labelWidth = 150;
    const float rowHeight = std::round(ImGui::GetFontSize() + 4);
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float width = std::max(50.f, ImGui::GetContentRegionAvail().x - labelWidth - 8);
    const float x0 = origin.x + labelWidth;
    auto xOf = [&](double t) { return x0 + float(t / span) * width; };
    ImDrawList* draw = ImGui::GetWindowDrawList();

    // Ruler.
    const float rulerHeight = 16;
    ImGui::SetCursorScreenPos({x0, origin.y});
    ImGui::InvisibleButton("ruler", {width, rulerHeight});
    if (ImGui::IsItemActive()) {
        const double t = std::clamp(double(ImGui::GetIO().MousePos.x - x0) / width * span, 0.0, span);
        clock.pause();
        clock.seekSeconds(t);
    }
    if (ImGui::IsItemHovered() && ImGui::GetIO().KeyCtrl && ImGui::GetIO().MouseWheel != 0) {
        timelineSpan = std::clamp(span * (ImGui::GetIO().MouseWheel > 0 ? .8 : 1.25), .1, 600.0);
    }
    double tick = 0.1;
    while (span / tick > 12) {
        tick *= tick * 10 < span / 6 ? 5 : 2;
    }
    for (double t = 0; t <= span + 1e-9; t += tick) {
        const float x = xOf(t);
        draw->AddLine({x, origin.y}, {x, origin.y + rulerHeight}, style::separator);
        draw->AddText({x + 3, origin.y}, style::faint, formatNumber(t).c_str());
    }
    float y = origin.y + rulerHeight + 2;

    // A draggable time: a live edit of the scene; one entry on release; Esc restores.
    auto dragTime = [&](const char* id, ImVec2 at, ImVec2 size, const std::string& key, double value,
                        const std::string& what, const std::string& target,
                        const std::function<void(PreviewScene&, double)>& set) {
        ImGui::SetCursorScreenPos(at);
        ImGui::InvisibleButton(id, {std::max(size.x, 4.f), size.y});
        if (ImGui::IsItemHovered() || ImGui::IsItemActive()) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
        }
        if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
            clock.pause();
            clock.seekSeconds(value);
        }
        if (!editable) {
            return;
        }
        if (ImGui::IsItemActivated()) {
            timeDrag = {key, value};
            editor.beginLive(bench, doc, what, target);
        }
        if (ImGui::IsItemActive() && timeDrag.key == key) {
            if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
                doc.cancelLive();
                ImGui::ClearActiveID();
                timeDrag = {};
                return;
            }
            const double delta = double(ImGui::GetMouseDragDelta(ImGuiMouseButton_Left, 0).x) / width * span;
            const double next = snapped(timeDrag.from + delta);
            if (doc.live() && std::abs(next - value) > 1e-9) {
                PreviewScene changed = scene;
                set(changed, next);
                editor.setLive(bench, doc, changed);
            }
        }
        if (ImGui::IsItemDeactivated() && timeDrag.key == key) {
            doc.commitLive();
            timeDrag = {};
        }
    };
    auto rowLabel = [&](const std::string& text, const std::string& path, std::size_t row) {
        ImGui::PushID(int(row));
        const bool picked = !path.empty() && selection.has(path);
        if (picked) {
            draw->AddRectFilled({origin.x, y}, {x0 + width, y + rowHeight - 1}, IM_COL32(46, 196, 182, 30));
        }
        ImGui::SetCursorScreenPos({origin.x, y});
        if (ImGui::Selectable(text.c_str(), picked, 0, {labelWidth - 6, rowHeight - 2}) && !path.empty()) {
            selection.only(path);
        }
        ImGui::PopID();
    };
    const auto& result = bench.preview().result();
    std::size_t row = 0;

    for (std::size_t i = 0; i < scene.instances.size(); ++i, ++row) {
        const SceneInstance& in = scene.instances[i];
        const std::string path = "instances[" + in.id + "]";
        rowLabel(in.id + "  " + in.effect, path, row);
        ImGui::PushID(int(row));
        const float top = y + 2, bottomY = y + rowHeight - 3;
        if (!in.startSeconds) {
            draw->AddText({x0 + 4, top - 1}, style::faint, "started by events only");
        }
        for (int a = 0; in.startSeconds && a < in.repeat.count && a < 200; ++a) {
            const double s = *in.startSeconds + a * in.repeat.intervalSeconds;
            const bool naturalEnd = in.end == EndRule::Natural;
            const double length = naturalEnd ? natural[i] : in.endSeconds;
            const float xa = xOf(s), xe = xOf(s + std::max(length, dt));
            draw->AddRectFilled({xa, top}, {std::max(xe, xa + 3), bottomY},
                                naturalEnd ? IM_COL32(230, 140, 90, 90) : IM_COL32(230, 140, 90, 200), 2);
            draw->AddLine({xa, top - 1}, {xa, bottomY + 1}, IM_COL32(255, 200, 160, 255), 2);
            if (a == 0) {
                if (naturalEnd && xe - xa > 120) {
                    draw->AddText({xa + 6, top - 2}, IM_COL32(20, 30, 36, 255),
                                  ("ends by itself, about " + formatNumber(length) + " s").c_str());
                }
                dragTime("start", {xa - 4, top}, {8, bottomY - top}, path + "/start", s,
                         "Move the start of " + in.id, path,
                         [i](PreviewScene& sc, double v) { sc.instances[i].startSeconds = v; });
                if (!naturalEnd) {
                    dragTime("end", {xe - 4, top}, {8, bottomY - top}, path + "/end", in.endSeconds,
                             "Move the end of " + in.id, path, [i, s](PreviewScene& sc, double v) {
                                 (void)s;
                                 sc.instances[i].endSeconds = std::max(v, 1e-3);
                             });
                }
            }
        }
        // What the run applied to it (planned vs done).
        if (result) {
            for (const AppliedAction& act : result->applied) {
                if (act.instance != in.id) {
                    continue;
                }
                const float x = xOf(double(act.step) * dt);
                const ImU32 colour = !act.done                                  ? style::error
                                     : act.kind == ScheduledAction::Kind::Start ? style::teal
                                                                                : style::warning;
                draw->AddTriangleFilled({x, bottomY - 4}, {x - 3, bottomY + 1}, {x + 3, bottomY + 1}, colour);
                if (!act.done) {
                    draw->AddText({x + 3, top - 2}, style::error, "x");
                }
            }
        }
        ImGui::PopID();
        y += rowHeight;
    }

    if (!scene.events.empty()) {
        rowLabel("Scene events", "", row);
        ImGui::PushID("events");
        for (std::size_t e = 0; e < scene.events.size(); ++e) {
            const SceneEvent& ev = scene.events[e];
            const float x = xOf(ev.atSeconds);
            const char* glyph = ev.kind == SceneEventKind::Start  ? "S"
                                : ev.kind == SceneEventKind::Stop ? "St"
                                : ev.kind == SceneEventKind::Kill ? "K"
                                                                  : "Cut";
            draw->AddLine({x, y + 1}, {x, y + rowHeight - 2}, IM_COL32(150, 150, 220, 255), 2);
            draw->AddText({x + 3, y}, IM_COL32(180, 180, 240, 255),
                          (std::string(glyph) + " " + ev.instance).c_str());
            ImGui::PushID(int(e));
            dragTime("event", {x - 4, y}, {8, rowHeight - 2}, "event/" + ev.id, ev.atSeconds,
                     "Move event " + ev.id, "",
                     [e](PreviewScene& sc, double v) { sc.events[e].atSeconds = v; });
            ImGui::PopID();
        }
        ImGui::PopID();
        y += rowHeight;
        ++row;
    }

    for (std::size_t t = 0; t < scene.tracks.size(); ++t, ++row) {
        const SceneTrack& track = scene.tracks[t];
        static const char* properties[] = {"position", "rotation",   "scale", "intensity",
                                           "zoom",     "atmosphere", "wind",  "parameter"};
        const std::string object =
            track.object.empty() ? (track.target == TrackTarget::Camera ? "camera" : "fog") : track.object;
        std::string path;
        if (track.target == TrackTarget::Obstacle) {
            path = "obstacles[" + track.object + "]";
        } else if (track.target == TrackTarget::Light) {
            path = "lights[" + track.object + "]";
        } else if (track.target == TrackTarget::Instance) {
            path = "instances[" + track.object + "]";
        } else {
            path = track.target == TrackTarget::Camera ? "camera" : "fog";
        }
        rowLabel(object + " " + properties[int(track.property)], path, row);
        ImGui::PushID(("track" + track.id).c_str());
        for (std::size_t k = 0; k < track.keys.size(); ++k) {
            const TrackKey& key = track.keys[k];
            const float x = xOf(key.atSeconds), cy = y + rowHeight / 2;
            const ImVec2 diamond[] = {{x, cy - 5}, {x + 5, cy}, {x, cy + 5}, {x - 5, cy}};
            draw->AddConvexPolyFilled(diamond, 4, key.jump ? style::warning : IM_COL32(127, 176, 200, 230));
            if (k + 1 < track.keys.size()) {
                draw->AddLine({x + 5, cy}, {xOf(track.keys[k + 1].atSeconds) - 5, cy},
                              IM_COL32(127, 176, 200, 90));
            }
            const double lo = k > 0 ? track.keys[k - 1].atSeconds + dt : 0;
            const double hi = k + 1 < track.keys.size() ? track.keys[k + 1].atSeconds - dt : 1e9;
            ImGui::PushID(int(k));
            dragTime("key", {x - 5, y}, {10, rowHeight - 2}, "track/" + track.id + "/" + std::to_string(k),
                     key.atSeconds, "Move a key of track " + track.id, path,
                     [t, k, lo, hi](PreviewScene& sc, double v) {
                         sc.tracks[t].keys[k].atSeconds = std::clamp(v, lo, hi);
                     });
            ImGui::PopID();
        }
        ImGui::PopID();
        y += rowHeight;
    }
    if (row == 0) {
        draw->AddText({x0 + 4, y}, style::faint,
                      "No instances, events or tracks yet: Add Effect, or drag an effect "
                      "from the library onto the viewport");
        y += rowHeight;
    }

    // The clock.
    const float xc = xOf(clock.seconds());
    draw->AddLine({xc, origin.y}, {xc, y}, style::teal, 2);
    ImGui::SetCursorScreenPos({origin.x, y + 2});
    ImGui::Dummy({1, 1});
}

// ---- Toolbar, the viewport's bar, popups, shortcuts
// --------------------------------------------------------

void SceneWorkspace::toolbar(Workbench& bench) {
    Document* doc = editor.document(bench);
    if (savingEffect) {
        const Document* effect = bench.store().find(savingEffect);
        if (!effect || !effect->flags().saving) {
            savingEffect = 0;
            if (doc && doc->id() == destinationScene && effect && !effect->modified() && effect->lastSave() &&
                effect->lastSave()->status == SaveReport::Status::Saved) {
                addEffect(bench, effect->stableId());
            }
        }
    }
    const PreviewScene* scene = doc ? editor.scene(*doc) : nullptr;
    // The Inspector's label follows the selection.
    const std::vector<SceneItem> items = scene ? editor.selected(bench) : std::vector<SceneItem>{};
    inspectorText = items.size() > 1 ? std::to_string(items.size()) + " items"
                    : items.empty()  ? "Scene"
                                     : kindLabel(items[0].kind);
    if (editor.requestAddTool) {
        editor.requestAddTool = false;
        activeTool = 4;
    }
    const bool editable = doc && scene && editor.refusal(*doc).empty();
    const char* noScene =
        doc ? "The scene cannot be edited now (see the tree)" : "Open or make a scene first";

    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 7);
    if (ImGui::BeginCombo("##shape", shapeTitle(editor.addKind))) {
        for (const ShapeKind kind : shapeOrder) {
            if (ImGui::Selectable(shapeTitle(kind), editor.addKind == kind)) {
                editor.addKind = kind;
                editor.requestAddTool = true;
            }
        }
        ImGui::EndCombo();
    }
    style::tip(
        "Add Obstacle: the shape the Add Obstacle tool makes (Block and Slit Wall first). Click: default "
        "size; drag: bounds");
    ImGui::SameLine();
    bool snap = editor.snapM > 0;
    if (ImGui::Checkbox("Snap", &snap)) {
        editor.snapM = snap ? editor.snapChoice : 0;
    }
    ImGui::SameLine(0, 2);
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 4);
    const std::string snapText = formatNumber(editor.snapChoice) + " m";
    if (ImGui::BeginCombo("##snap", snapText.c_str())) {
        for (const double s : {.05, .1, .25, .5, 1.0}) {
            if (ImGui::Selectable((formatNumber(s) + " m").c_str(), editor.snapChoice == s)) {
                editor.snapChoice = s;
                editor.snapM = snap ? s : 0;
            }
        }
        ImGui::EndCombo();
    }
    style::tip("Grid snap of positions and sizes (turns in 5 degree steps, scales in 5 % steps)");
    ImGui::SameLine(0, 12);
    if (style::buttonOr("Add Effect", editable, noScene)) {
        ImGui::OpenPopup("add-effect");
    }
    style::tip(
        "An instance of an effect at the camera's centre (or drag one from the library onto the viewport)");
    if (ImGui::BeginPopup("add-effect")) {
        for (const DocumentId id : bench.store().documents()) {
            const Document* effect = bench.store().find(id);
            if (effect && effect->kind() == DocumentKind::Effect && !effect->base().exists &&
                !effect->flags().loading && !effect->stableId().empty() && doc) {
                const std::string label = "Save and add " + effect->stableId();
                if (ImGui::Selectable(label.c_str(), false,
                                      savingEffect || !editable ? ImGuiSelectableFlags_Disabled : 0)) {
                    bench.save(id);
                    savingEffect = id;
                    destinationScene = doc->id();
                }
            }
        }
        for (const std::string& id : bench.catalog().effectIds()) {
            if (ImGui::Selectable(id.c_str())) {
                addEffect(bench, id);
            }
        }
        ImGui::EndPopup();
    }
    ImGui::SameLine();
    if (style::buttonOr("Add Light", editable, noScene)) {
        PreviewScene next = *scene;
        const std::string id = addLight(next, viewCentre(bench));
        if (editor.apply(bench, *doc, next, "Add light", "lights[" + id + "]")) {
            editor.select(bench, {"lights[" + id + "]"});
        }
    }
    style::tip(
        "A small light of known colour, intensity and finite size at the camera's centre: light can be "
        "tested without an explosion");
    ImGui::SameLine();
    if (style::buttonOr("Add Fog", editable, noScene)) {
        PreviewScene next = *scene;
        addFog(next);
        if (editor.apply(bench, *doc, next, "Add fog", "fog")) {
            editor.select(bench, {"fog"});
        }
    }
    style::tip("A controlled basic medium: fog visible and simulated, still air, an even atmosphere of 0.3");
    ImGui::SameLine(0, 12);
    const bool anyObject = std::any_of(items.begin(), items.end(), [](const SceneItem& it) {
        return it.kind == SceneItemKind::Obstacle || it.kind == SceneItemKind::Light ||
               it.kind == SceneItemKind::Instance;
    });
    if (style::buttonOr("Duplicate", editable && anyObject, "Select obstacles, lights or instances")) {
        duplicateSelected(bench);
    }
    style::tip("Ctrl+D: copies with new ids, beside the originals (one history entry)");
    ImGui::SameLine();
    if (style::buttonOr("Delete", editable && anyObject, "Select obstacles, lights or instances")) {
        deleteSelected(bench);
    }
    style::tip(
        "Delete: their tracks and events go with them; attached objects are detached (one history entry)");
    ImGui::SameLine();
    const bool anyObstacle = std::any_of(
        items.begin(), items.end(), [](const SceneItem& it) { return it.kind == SceneItemKind::Obstacle; });
    bool allLocked = anyObstacle && scene;
    for (const SceneItem& it : items) {
        if (it.kind == SceneItemKind::Obstacle && scene) {
            allLocked = allLocked && scene->obstacles[std::size_t(obstacleIndex(*scene, it.id))].locked;
        }
    }
    if (style::buttonOr(allLocked ? "Unlock" : "Lock", editable && anyObstacle, "Select obstacles")) {
        lockSelected(bench, !allLocked);
    }
    style::tip("Locked obstacles are not moved, turned or scaled in the viewport");
}

void SceneWorkspace::viewportBar(Workbench& bench) {
    Preview& preview = bench.preview();
    ImGui::AlignTextToFramePadding();
    if (preview.mode() == PreviewMode::Scene) {
        style::badge("*", "Plays the scene", style::teal);
        ImGui::SameLine();
        std::string selectedEffect;
        Document* doc = editor.document(bench);
        if (doc && editor.scene(*doc)) {
            for (const SceneItem& item : editor.selected(bench)) {
                if (item.kind == SceneItemKind::Instance) {
                    selectedEffect =
                        editor.lastRead()
                            .scene.instances[std::size_t(instanceIndex(editor.lastRead().scene, item.id))]
                            .effect;
                }
            }
        }
        if (style::buttonOr("Solo", !selectedEffect.empty(),
                            "Select an instance to preview its effect alone")) {
            if (const auto* e = bench.catalog().findEffect(selectedEffect)) {
                bench.open(e->relativePath);
                bench.showWorkspace("Scene");
            } else {
                bench.note("Cannot preview missing effect " + selectedEffect, Message::Level::Warning);
            }
        }
        style::tip("Preview Solo: the selected instance's effect alone at the origin of this scene");
    } else {
        style::badge("~",
                     preview.mode() == PreviewMode::Solo ? "Preview Solo: " + preview.soloEffect()
                                                         : "Nothing plays",
                     style::warning);
        ImGui::SameLine();
        if (ImGui::Button("Play Scene")) {
            bench.switchWorkspace("Scene");
        }
        style::tip(
            "Play the scene's own instances (Solo keeps the scene's obstacles, lights and fog around one "
            "effect at the origin)");
    }
    ImGui::SameLine(0, 14);
    bool obstaclesOn = preview.obstacles();
    if (ImGui::Checkbox("Obstacles", &obstaclesOn)) {
        preview.setObstacles(obstaclesOn);
    }
    style::tip(
        "Preview only, never saved: off, no obstacle reaches any mask (their own settings stay). Changes "
        "collisions, so the history replays");
    ImGui::SameLine();
    ImGui::Checkbox("R-HRC occlusion", &preview.view.rhrcOcclusion);
    style::tip("Preview only: off, obstacles block no light; collisions stay. Never replays");
    ImGui::SameLine(0, 14);
    ImGui::TextUnformatted("Paused edits:");
    ImGui::SameLine();
    int choice = preview.pausedEdits() == PausedEdits::InspectLighting ? 0 : 1;
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8.5f);
    const char* choices[] = {"Inspect Lighting", "Replay Scene"};
    if (ImGui::Combo("##paused", &choice, choices, 2)) {
        preview.setPausedEdits(choice == 0 ? PausedEdits::InspectLighting : PausedEdits::ReplayScene);
    }
    style::tip(
        "What moving an obstacle while paused does. Inspect Lighting: the new optical result over the kept "
        "state at once, no births, no replay (collisions and flow keep the old geometry). Replay Scene: the "
        "history is recomputed with the new geometry (a replay from step 0)");
    ImGui::SameLine();
    if (style::buttonOr("Replay Scene", preview.inspecting(), "The history already matches the scene")) {
        preview.replayScene();
    }
    style::tip(
        "Recompute the history (collisions and flow) with the scene as it is now: a replay to this step");
    ImGui::SameLine();
    if (preview.inspecting()) {
        style::badge("~",
                     "Inspect Lighting at step " + std::to_string(preview.inspectedStep()) +
                         ": new optics over the kept state, no births",
                     style::warning);
    } else if (preview.clock().playing()) {
        style::faintText("playing: edits enter the history");
    } else {
        style::faintText(std::string("history up to date (last edit: ") +
                         editReachName(preview.lastEditReach()) + ")");
    }
}

void SceneWorkspace::dialogs(Workbench& bench) {
    (void)bench;
}

void SceneWorkspace::shortcuts(Workbench& bench) {
    if (ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)) {
        return;
    }
    if (ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_D, false)) {
        duplicateSelected(bench);
    } else if (!ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Delete, false)) {
        deleteSelected(bench);
    }
}

void SceneWorkspace::duplicateSelected(Workbench& bench) {
    Document* doc = editor.document(bench);
    const PreviewScene* scene = doc ? editor.scene(*doc) : nullptr;
    if (!scene || !editor.refusal(*doc).empty()) {
        return;
    }
    const std::vector<SceneItem> items = editor.selected(bench);
    PreviewScene next = *scene;
    const GroupEdit made = duplicateItems(next, items, {.5, .5});
    if (made.changed > 0 &&
        editor.apply(bench, *doc, next, "Duplicate " + std::to_string(made.changed) + " items",
                     made.made.front())) {
        editor.select(bench, made.made);
    }
}

void SceneWorkspace::deleteSelected(Workbench& bench) {
    Document* doc = editor.document(bench);
    const PreviewScene* scene = doc ? editor.scene(*doc) : nullptr;
    if (!scene || !editor.refusal(*doc).empty()) {
        return;
    }
    const std::vector<SceneItem> items = editor.selected(bench);
    PreviewScene next = *scene;
    const GroupEdit gone = deleteItems(next, items);
    if (gone.changed > 0 &&
        editor.apply(bench, *doc, next, "Delete " + std::to_string(gone.changed) + " items",
                     scenePath(items.front()))) {
        editor.select(bench, {});
        if (!gone.note.empty()) {
            bench.note("Deleted " + std::to_string(gone.changed) + " items: " + gone.note);
        }
    }
}

void SceneWorkspace::lockSelected(Workbench& bench, bool locked) {
    Document* doc = editor.document(bench);
    const PreviewScene* scene = doc ? editor.scene(*doc) : nullptr;
    if (!scene || !editor.refusal(*doc).empty()) {
        return;
    }
    const std::vector<SceneItem> items = editor.selected(bench);
    PreviewScene next = *scene;
    const GroupEdit changed = lockItems(next, items, locked);
    if (changed.changed > 0) {
        editor.apply(bench, *doc, next,
                     std::string(locked ? "Lock " : "Unlock ") + std::to_string(changed.changed) +
                         " obstacles",
                     scenePath(items.front()));
    }
}

void SceneWorkspace::addEffect(Workbench& bench, const std::string& effect) {
    Document* doc = editor.document(bench);
    const PreviewScene* scene = doc ? editor.scene(*doc) : nullptr;
    if (!scene || !editor.refusal(*doc).empty()) {
        return;
    }
    PreviewScene next = *scene;
    const std::string id = addInstance(next, effect, viewCentre(bench));
    if (editor.apply(bench, *doc, next, "Add instance of " + effect, "instances[" + id + "]")) {
        editor.select(bench, {"instances[" + id + "]"});
        bench.switchWorkspace("Scene");
    }
}
} // namespace

std::unique_ptr<Workspace> makeSceneWorkspace() {
    return std::make_unique<SceneWorkspace>();
}

void chooseSceneAddTool(Workspace& workspace, ShapeKind kind) {
    if (auto* scene = dynamic_cast<SceneWorkspace*>(&workspace)) {
        scene->chooseAddTool(kind);
    }
}
} // namespace michelsonMorley
