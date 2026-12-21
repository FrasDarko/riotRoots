#include "studio/sceneEdit.hpp"

#include "studio/previewRun.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <set>

namespace michelsonMorley {
namespace aether = prkos::aether;
namespace {
constexpr double degree = std::numbers::pi / 180;
constexpr double smallestM = .02;

WorldPoint rotated(WorldPoint p, double radians) {
    const double c = std::cos(radians), s = std::sin(radians);
    return {p.x * c - p.y * s, p.x * s + p.y * c};
}

WorldPoint toLocal(const ScenePose& parent, WorldPoint world) {
    return rotated({world.x - parent.position.x, world.y - parent.position.y}, -parent.rotationDeg * degree);
}

WorldPoint snapPoint(WorldPoint p, double step) {
    return {snapTo(p.x, step), snapTo(p.y, step)};
}

const char* listName(SceneItemKind kind) {
    switch (kind) {
    case SceneItemKind::Instance:
        return "instances";
    case SceneItemKind::Obstacle:
        return "obstacles";
    case SceneItemKind::Light:
        return "lights";
    default:
        return "";
    }
}

TrackTarget trackTargetOf(SceneItemKind kind) {
    switch (kind) {
    case SceneItemKind::Instance:
        return TrackTarget::Instance;
    case SceneItemKind::Light:
        return TrackTarget::Light;
    default:
        return TrackTarget::Obstacle;
    }
}

/// The pose and parent of an obstacle, a light or an instance; null for the other items.
struct Placed {
    ScenePose* pose = nullptr;
    std::string* parent = nullptr;
    SceneObstacle* obstacle = nullptr;
    SceneLight* light = nullptr;
    SceneInstance* instance = nullptr;
    int index = -1;
};

Placed placedOf(PreviewScene& scene, const SceneItem& item) {
    Placed p;
    switch (item.kind) {
    case SceneItemKind::Obstacle:
        if ((p.index = obstacleIndex(scene, item.id)) >= 0) {
            p.obstacle = &scene.obstacles[std::size_t(p.index)];
            p.pose = &p.obstacle->pose;
            p.parent = &p.obstacle->parent;
        }
        break;
    case SceneItemKind::Light:
        if ((p.index = lightIndex(scene, item.id)) >= 0) {
            p.light = &scene.lights[std::size_t(p.index)];
            p.pose = &p.light->pose;
            p.parent = &p.light->parent;
        }
        break;
    case SceneItemKind::Instance:
        if ((p.index = instanceIndex(scene, item.id)) >= 0) {
            p.instance = &scene.instances[std::size_t(p.index)];
            p.pose = &p.instance->pose;
            p.parent = &p.instance->parent;
        }
        break;
    default:
        break;
    }
    return p;
}

/// The world pose of an object of the scene by id at the moment of `state`.
std::optional<ScenePose> worldPoseOf(const PreviewScene& scene, const SceneState& state,
                                     std::string_view id) {
    if (const int i = obstacleIndex(scene, id); i >= 0 && std::size_t(i) < state.obstacles.size()) {
        return state.obstacles[std::size_t(i)];
    }
    if (const int i = lightIndex(scene, id); i >= 0 && std::size_t(i) < state.lights.size()) {
        return state.lights[std::size_t(i)];
    }
    if (const int i = instanceIndex(scene, id); i >= 0 && std::size_t(i) < state.instances.size()) {
        return state.instances[std::size_t(i)];
    }
    return std::nullopt;
}

std::string parentIdOf(const PreviewScene& scene, std::string_view id) {
    if (const int i = obstacleIndex(scene, id); i >= 0) {
        return scene.obstacles[std::size_t(i)].parent;
    }
    if (const int i = lightIndex(scene, id); i >= 0) {
        return scene.lights[std::size_t(i)].parent;
    }
    if (const int i = instanceIndex(scene, id); i >= 0) {
        return scene.instances[std::size_t(i)].parent;
    }
    return {};
}

/// Ids of everything an instance hangs on, through any chain of parents.
std::set<std::string> instanceAncestors(const PreviewScene& scene) {
    std::set<std::string> hung;
    for (const SceneInstance& in : scene.instances) {
        std::string id = in.parent;
        while (!id.empty() && hung.insert(id).second) {
            id = parentIdOf(scene, id);
        }
    }
    return hung;
}

/// Apply a map of plane points (and a turn) to items, their poses and their pose tracks.
template <class Map>
GroupEdit transformItems(PreviewScene& scene, std::span<const SceneItem> items, double seconds, Map&& map,
                         double addDeg, double factor) {
    GroupEdit out;
    const SceneState state = sceneStateAt(scene, seconds);
    for (const SceneItem& item : items) {
        Placed p = placedOf(scene, item);
        if (!p.pose) {
            ++out.skipped;
            continue;
        }
        if (p.obstacle && p.obstacle->locked) {
            ++out.skipped;
            continue;
        }
        const std::optional<ScenePose> parent =
            p.parent->empty() ? std::nullopt : worldPoseOf(scene, state, *p.parent);
        auto mapLocal = [&](WorldPoint local) {
            const WorldPoint world = parent ? placePoint(*parent, local) : local;
            const WorldPoint moved = map(world);
            return parent ? toLocal(*parent, moved) : moved;
        };
        p.pose->position = mapLocal(p.pose->position);
        p.pose->rotationDeg += addDeg;
        for (SceneTrack& t : scene.tracks) {
            if (t.target != trackTargetOf(item.kind) || t.object != item.id) {
                continue;
            }
            for (TrackKey& k : t.keys) {
                if (t.property == TrackProperty::Position) {
                    k.value = mapLocal(k.value);
                } else if (t.property == TrackProperty::RotationDeg) {
                    k.value.x += addDeg;
                } else if (t.property == TrackProperty::Scale && factor != 1) {
                    k.value.x *= factor;
                }
            }
        }
        if (factor != 1) {
            if (p.obstacle) {
                p.obstacle->shape = scaledShape(p.obstacle->shape, factor);
            } else if (p.light) {
                p.light->radiusM *= factor;
                p.light->halfSize = {p.light->halfSize.x * factor, p.light->halfSize.y * factor};
                p.light->to = {p.light->to.x * factor, p.light->to.y * factor};
                p.light->housingM *= factor;
            } else if (p.instance) {
                p.instance->scale *= factor;
            }
        }
        ++out.changed;
    }
    return out;
}

aether::PlaneRect around(WorldPoint p, double half) {
    return {p.x - half, p.y - half, p.x + half, p.y + half};
}

aether::PlaneRect unite(const aether::PlaneRect& a, const aether::PlaneRect& b) {
    if (a.empty()) {
        return b;
    }
    if (b.empty()) {
        return a;
    }
    return {std::min(a.left, b.left), std::min(a.top, b.top), std::max(a.right, b.right),
            std::max(a.bottom, b.bottom)};
}

bool insideRect(const aether::PlaneRect& r, WorldPoint p) {
    return p.x >= r.left && p.x <= r.right && p.y >= r.top && p.y <= r.bottom;
}
} // namespace

std::string scenePath(const SceneItem& item) {
    switch (item.kind) {
    case SceneItemKind::Scene:
        return "";
    case SceneItemKind::Fog:
        return "fog";
    case SceneItemKind::Camera:
        return "camera";
    default:
        return std::string(listName(item.kind)) + "[" + item.id + "]";
    }
}

std::optional<SceneItem> sceneItemOf(std::string_view path) {
    const std::string_view head = path.substr(0, path.find('/'));
    if (head.empty()) {
        return SceneItem{};
    }
    if (head == "fog") {
        return SceneItem{SceneItemKind::Fog, {}};
    }
    if (head == "camera") {
        return SceneItem{SceneItemKind::Camera, {}};
    }
    for (const SceneItemKind kind :
         {SceneItemKind::Instance, SceneItemKind::Obstacle, SceneItemKind::Light}) {
        const std::string prefix = std::string(listName(kind)) + "[";
        if (head.size() > prefix.size() + 1 && head.substr(0, prefix.size()) == prefix &&
            head.back() == ']') {
            return SceneItem{kind, std::string(head.substr(prefix.size(), head.size() - prefix.size() - 1))};
        }
    }
    return std::nullopt;
}

bool hasItem(const PreviewScene& scene, const SceneItem& item) {
    switch (item.kind) {
    case SceneItemKind::Obstacle:
        return obstacleIndex(scene, item.id) >= 0;
    case SceneItemKind::Light:
        return lightIndex(scene, item.id) >= 0;
    case SceneItemKind::Instance:
        return instanceIndex(scene, item.id) >= 0;
    default:
        return true;
    }
}

std::vector<SceneItem> sceneItems(const PreviewScene& scene, std::span<const std::string> paths) {
    std::vector<SceneItem> out;
    for (const std::string& path : paths) {
        if (const std::optional<SceneItem> item = sceneItemOf(path); item && hasItem(scene, *item)) {
            if (std::find(out.begin(), out.end(), *item) == out.end()) {
                out.push_back(*item);
            }
        }
    }
    return out;
}

const char* editReachName(EditReach reach) {
    switch (reach) {
    case EditReach::None:
        return "none";
    case EditReach::Optical:
        return "optical";
    case EditReach::Geometry:
        return "geometry";
    case EditReach::History:
        return "history";
    }
    return "?";
}

EditReach editReach(const PreviewScene& before, const PreviewScene& after, bool obstaclesOn) {
    if (sceneJson(before) == sceneJson(after)) {
        return EditReach::None;
    }
    if (historyJson(before, obstaclesOn) == historyJson(after, obstaclesOn)) {
        return EditReach::Optical;
    }
    // Without the obstacles nothing simulated hangs on (and their pose tracks), is the history the same?
    std::set<std::string> hung = instanceAncestors(before);
    for (const std::string& id : instanceAncestors(after)) {
        hung.insert(id);
    }
    auto strip = [&](PreviewScene s) {
        std::erase_if(s.obstacles, [&](const SceneObstacle& o) { return !hung.contains(o.id); });
        std::erase_if(s.tracks, [&](const SceneTrack& t) {
            return t.target == TrackTarget::Obstacle && !hung.contains(t.object);
        });
        return historyJson(s, obstaclesOn);
    };
    return strip(before) == strip(after) ? EditReach::Geometry : EditReach::History;
}

PausedEditAction pausedEditAction(EditReach reach, bool paused, bool inspecting, bool inspectByDefault) {
    if (!paused) {
        return PausedEditAction::Replay;
    }
    switch (reach) {
    case EditReach::History:
        return PausedEditAction::Replay;
    case EditReach::Geometry:
        return inspectByDefault ? PausedEditAction::Inspect : PausedEditAction::Replay;
    case EditReach::Optical:
    case EditReach::None:
        return inspecting ? PausedEditAction::Inspect : PausedEditAction::Render;
    }
    return PausedEditAction::Render;
}

SceneObstacle defaultObstacle(ShapeKind kind) {
    SceneObstacle o;
    o.shape = Shape{};
    o.shape.kind = kind;
    switch (kind) {
    case ShapeKind::Block:
        o.name = "Block";
        break;
    case ShapeKind::SlitWall:
        o.name = "Slit wall";
        o.shape.widthM = .4;
        o.shape.heightM = 4;
        o.shape.slits = 3;
        o.shape.gapM = .3;
        break;
    case ShapeKind::Disc:
        o.name = "Disc";
        break;
    case ShapeKind::Segment:
        o.name = "Segment";
        break;
    case ShapeKind::Polygon:
        o.name = "Polygon";
        for (int k = 0; k < 5; ++k) {
            const double a = (-90 + 72 * k) * degree;
            o.shape.vertices.push_back({.5 * std::cos(a), .5 * std::sin(a)});
        }
        break;
    case ShapeKind::Grating:
        o.name = "Grating";
        break;
    }
    return o;
}

SceneObstacle obstacleFromDrag(ShapeKind kind, WorldPoint from, WorldPoint to, bool dragged, double snapM) {
    SceneObstacle o = defaultObstacle(kind);
    if (snapM > 0) {
        from = snapPoint(from, snapM);
        to = snapPoint(to, snapM);
    }
    o.pose.position = from;
    if (!dragged) {
        return o;
    }
    const double left = std::min(from.x, to.x), right = std::max(from.x, to.x);
    const double top = std::min(from.y, to.y), bottom = std::max(from.y, to.y);
    const double w = std::max(smallestM, right - left), h = std::max(smallestM, bottom - top);
    const WorldPoint centre{(left + right) / 2, (top + bottom) / 2};
    Shape& s = o.shape;
    switch (kind) {
    case ShapeKind::Block:
        s.widthM = w;
        s.heightM = h;
        s.anchor = {.5, .5};
        o.pose.position = centre;
        break;
    case ShapeKind::SlitWall: {
        s.widthM = w;
        s.heightM = h;
        s.anchor = {.5, .5};
        s.slitOrientation = h >= w ? SlitOrientation::Horizontal : SlitOrientation::Vertical;
        const double length = h >= w ? h : w;
        s.slits = 3;
        s.gapM = std::min(.3, .25 * length / s.slits);
        o.pose.position = centre;
        break;
    }
    case ShapeKind::Disc:
        s.radiusM = std::max(smallestM, std::hypot(to.x - from.x, to.y - from.y));
        break;
    case ShapeKind::Segment: {
        const WorldPoint mid{(from.x + to.x) / 2, (from.y + to.y) / 2};
        o.pose.position = mid;
        s.from = {from.x - mid.x, from.y - mid.y};
        s.to = {to.x - mid.x, to.y - mid.y};
        if (std::hypot(s.to.x - s.from.x, s.to.y - s.from.y) < smallestM) {
            s.from = {-smallestM / 2, 0};
            s.to = {smallestM / 2, 0};
        }
        break;
    }
    case ShapeKind::Polygon:
        o.pose.position = centre;
        s.vertices = {{-w / 2, -h / 2}, {w / 2, -h / 2}, {w / 2, h / 2}, {-w / 2, h / 2}};
        break;
    case ShapeKind::Grating: {
        o.pose.position = centre;
        s.anchor = {.5, .5};
        s.frameM = 0;
        s.barDirection = w >= h ? BarDirection::Vertical : BarDirection::Horizontal;
        const double across = w >= h ? w : h, along = w >= h ? h : w;
        s.lengthM = along;
        const double t = s.barThicknessM, gap = s.spacingM;
        s.bars = std::max(1, int(std::floor((across + gap) / (t + gap))));
        if (s.bars > 1) {
            s.spacingM = std::max(1e-3, (across - s.bars * t) / (s.bars - 1));
        }
        break;
    }
    }
    return o;
}

std::string addObstacle(PreviewScene& scene, SceneObstacle obstacle) {
    const char* base =
        obstacle.shape.kind == ShapeKind::SlitWall ? "slit-wall" : shapeKindName(obstacle.shape.kind);
    obstacle.id = uniqueId(scene, obstacle.id.empty() ? base : obstacle.id);
    if (obstacle.name.empty()) {
        obstacle.name = defaultObstacle(obstacle.shape.kind).name;
    }
    std::string id = obstacle.id;
    scene.obstacles.push_back(std::move(obstacle));
    return id;
}

std::string addInstance(PreviewScene& scene, std::string_view effectId, WorldPoint at) {
    SceneInstance in;
    in.id = uniqueId(scene, effectId.empty() ? "instance" : effectId);
    in.effect = std::string(effectId);
    in.pose.position = at;
    in.startSeconds = 0.0;
    std::string id = in.id;
    scene.instances.push_back(std::move(in));
    return id;
}

std::string addLight(PreviewScene& scene, WorldPoint at) {
    SceneLight l;
    l.id = uniqueId(scene, "light");
    l.name = "Light";
    l.pose.position = at;
    l.radiusM = .1;
    l.colour = {1, .85f, .65f};
    l.intensity = 8;
    std::string id = l.id;
    scene.lights.push_back(std::move(l));
    return id;
}

void addFog(PreviewScene& scene, double atmosphere) {
    scene.fog.visible = true;
    scene.fog.simulate = true;
    scene.fog.medium.wind = {0, 0};
    scene.fog.medium.swirl = 0;
    scene.fog.medium.atmosphere = std::max(0., atmosphere);
    scene.fog.medium.atmosphereGradient = 0;
}

GroupEdit moveItems(PreviewScene& scene, std::span<const SceneItem> items, WorldPoint delta, double seconds,
                    double snapM) {
    if (snapM > 0) {
        // The first item that moves lands on the grid; the others keep their places relative to it.
        const SceneState state = sceneStateAt(scene, seconds);
        for (const SceneItem& item : items) {
            Placed p = placedOf(scene, item);
            if (!p.pose || (p.obstacle && p.obstacle->locked)) {
                continue;
            }
            if (const std::optional<ScenePose> at = worldPoseOf(scene, state, item.id)) {
                const WorldPoint target{at->position.x + delta.x, at->position.y + delta.y};
                const WorldPoint snapped = snapPoint(target, snapM);
                delta = {snapped.x - at->position.x, snapped.y - at->position.y};
            }
            break;
        }
    }
    return transformItems(
        scene, items, seconds, [&](WorldPoint p) { return WorldPoint{p.x + delta.x, p.y + delta.y}; }, 0, 1);
}

GroupEdit rotateItems(PreviewScene& scene, std::span<const SceneItem> items, WorldPoint pivot,
                      double deltaDeg, double seconds) {
    if (!std::isfinite(deltaDeg)) {
        return {};
    }
    return transformItems(
        scene, items, seconds,
        [&](WorldPoint p) {
            const WorldPoint r = rotated({p.x - pivot.x, p.y - pivot.y}, deltaDeg * degree);
            return WorldPoint{pivot.x + r.x, pivot.y + r.y};
        },
        deltaDeg, 1);
}

GroupEdit scaleItems(PreviewScene& scene, std::span<const SceneItem> items, WorldPoint pivot, double factor,
                     double seconds) {
    if (!(factor > 0) || !std::isfinite(factor)) {
        return {};
    }
    return transformItems(
        scene, items, seconds,
        [&](WorldPoint p) {
            return WorldPoint{pivot.x + (p.x - pivot.x) * factor, pivot.y + (p.y - pivot.y) * factor};
        },
        0, factor);
}

GroupEdit duplicateItems(PreviewScene& scene, std::span<const SceneItem> items, WorldPoint offset) {
    GroupEdit out;
    for (const SceneItem& item : items) {
        std::string made;
        switch (item.kind) {
        case SceneItemKind::Obstacle:
            made = duplicateObstacle(scene, item.id, offset);
            break;
        case SceneItemKind::Light:
            made = duplicateLight(scene, item.id, offset);
            break;
        case SceneItemKind::Instance:
            made = duplicateInstance(scene, item.id, offset);
            break;
        default:
            break;
        }
        if (made.empty()) {
            ++out.skipped;
            continue;
        }
        ++out.changed;
        out.made.push_back(scenePath({item.kind, made}));
    }
    return out;
}

GroupEdit deleteItems(PreviewScene& scene, std::span<const SceneItem> items) {
    GroupEdit out;
    std::set<std::string> gone;
    for (const SceneItem& item : items) {
        const bool object = item.kind == SceneItemKind::Obstacle || item.kind == SceneItemKind::Light ||
                            item.kind == SceneItemKind::Instance;
        if (object && hasItem(scene, item)) {
            gone.insert(item.id);
        } else {
            ++out.skipped;
        }
    }
    if (gone.empty()) {
        return out;
    }
    // Children of removed objects stay where they stood at t = 0.
    const SceneState start = sceneStateAt(scene, 0);
    int detached = 0;
    auto detach = [&](ScenePose& pose, std::string& parent, const ScenePose& world, const std::string& id) {
        if (!parent.empty() && gone.contains(parent) && !gone.contains(id)) {
            pose = world;
            parent.clear();
            ++detached;
        }
    };
    for (std::size_t i = 0; i < scene.obstacles.size(); ++i) {
        detach(scene.obstacles[i].pose, scene.obstacles[i].parent, start.obstacles[i], scene.obstacles[i].id);
    }
    for (std::size_t i = 0; i < scene.lights.size(); ++i) {
        detach(scene.lights[i].pose, scene.lights[i].parent, start.lights[i], scene.lights[i].id);
    }
    for (std::size_t i = 0; i < scene.instances.size(); ++i) {
        detach(scene.instances[i].pose, scene.instances[i].parent, start.instances[i], scene.instances[i].id);
    }
    out.changed =
        int(std::erase_if(scene.obstacles, [&](const SceneObstacle& o) { return gone.contains(o.id); }) +
            std::erase_if(scene.lights, [&](const SceneLight& l) { return gone.contains(l.id); }) +
            std::erase_if(scene.instances, [&](const SceneInstance& in) { return gone.contains(in.id); }));
    const auto tracks = std::erase_if(scene.tracks, [&](const SceneTrack& t) {
        return t.target != TrackTarget::Camera && t.target != TrackTarget::Fog && gone.contains(t.object);
    });
    const auto events = std::erase_if(scene.events, [&](const SceneEvent& e) {
        return e.kind != SceneEventKind::CameraCut && gone.contains(e.instance);
    });
    auto part = [&](std::size_t n, const char* what) {
        if (n > 0) {
            out.note += (out.note.empty() ? "" : ", ") + std::to_string(n) + " " + what + (n == 1 ? "" : "s");
        }
    };
    part(tracks, "track");
    part(events, "event");
    part(std::size_t(detached), "detached child");
    return out;
}

GroupEdit lockItems(PreviewScene& scene, std::span<const SceneItem> items, bool locked) {
    GroupEdit out;
    for (const SceneItem& item : items) {
        const int i = item.kind == SceneItemKind::Obstacle ? obstacleIndex(scene, item.id) : -1;
        if (i < 0) {
            ++out.skipped;
            continue;
        }
        SceneObstacle& o = scene.obstacles[std::size_t(i)];
        if (o.locked != locked) {
            o.locked = locked;
            ++out.changed;
        }
    }
    return out;
}

Shape scaledShape(const Shape& shape, double f) {
    Shape s = shape;
    s.widthM *= f;
    s.heightM *= f;
    s.radiusM *= f;
    s.from = {s.from.x * f, s.from.y * f};
    s.to = {s.to.x * f, s.to.y * f};
    s.thicknessM *= f;
    for (WorldPoint& v : s.vertices) {
        v = {v.x * f, v.y * f};
    }
    s.barThicknessM *= f;
    s.spacingM *= f;
    s.lengthM *= f;
    s.frameM *= f;
    s.gapM *= f;
    return s;
}

bool insertVertex(Shape& shape, int after) {
    const std::size_t n = shape.vertices.size();
    if (shape.kind != ShapeKind::Polygon || after < 0 || std::size_t(after) >= n) {
        return false;
    }
    const WorldPoint a = shape.vertices[std::size_t(after)], b = shape.vertices[(std::size_t(after) + 1) % n];
    const Shape before = shape;
    shape.vertices.insert(shape.vertices.begin() + after + 1, WorldPoint{(a.x + b.x) / 2, (a.y + b.y) / 2});
    if (!validShape(shape)) {
        shape = before;
        return false;
    }
    return true;
}

bool removeVertex(Shape& shape, int index) {
    if (shape.kind != ShapeKind::Polygon || shape.vertices.size() <= 3 || index < 0 ||
        std::size_t(index) >= shape.vertices.size()) {
        return false;
    }
    const Shape before = shape;
    shape.vertices.erase(shape.vertices.begin() + index);
    if (!validShape(shape)) {
        shape = before;
        return false;
    }
    return true;
}

aether::PlaneRect itemBounds(const PreviewScene& scene, const SceneState& state, const SceneItem& item) {
    switch (item.kind) {
    case SceneItemKind::Obstacle: {
        const int i = obstacleIndex(scene, item.id);
        if (i < 0 || std::size_t(i) >= state.obstacles.size()) {
            return {};
        }
        const ScenePose& pose = state.obstacles[std::size_t(i)];
        const aether::PlaneRect r = partsBounds(solidParts(scene.obstacles[std::size_t(i)].shape, pose));
        return r.empty() ? around(pose.position, .1) : r;
    }
    case SceneItemKind::Light: {
        const int i = lightIndex(scene, item.id);
        if (i < 0 || std::size_t(i) >= state.lights.size()) {
            return {};
        }
        const SceneLight& l = scene.lights[std::size_t(i)];
        const ScenePose& pose = state.lights[std::size_t(i)];
        switch (l.shape) {
        case aether::SourceShape::Segment:
            return unite(around(pose.position, std::max(l.radiusM, .05)),
                         around(placePoint(pose, l.to), std::max(l.radiusM, .05)));
        case aether::SourceShape::Box: {
            aether::PlaneRect r{};
            for (const WorldPoint c :
                 {WorldPoint{-l.halfSize.x, -l.halfSize.y}, WorldPoint{l.halfSize.x, -l.halfSize.y},
                  WorldPoint{l.halfSize.x, l.halfSize.y}, WorldPoint{-l.halfSize.x, l.halfSize.y}}) {
                r = unite(r, around(placePoint(pose, c), .01));
            }
            return r;
        }
        case aether::SourceShape::Disc:
            break;
        }
        return around(pose.position, std::max(l.radiusM, .05));
    }
    case SceneItemKind::Instance: {
        const int i = instanceIndex(scene, item.id);
        if (i < 0 || std::size_t(i) >= state.instances.size()) {
            return {};
        }
        return around(state.instances[std::size_t(i)].position, .25);
    }
    default:
        return {};
    }
}

WorldPoint itemsPivot(const PreviewScene& scene, const SceneState& state, std::span<const SceneItem> items) {
    aether::PlaneRect all{};
    for (const SceneItem& item : items) {
        all = unite(all, itemBounds(scene, state, item));
    }
    if (all.empty()) {
        return {};
    }
    return {(all.left + all.right) / 2, (all.top + all.bottom) / 2};
}

std::optional<SceneItem> pickItem(const PreviewScene& scene, const SceneState& state, WorldPoint at,
                                  double toleranceM) {
    for (std::size_t i = scene.lights.size(); i-- > 0;) {
        const SceneItem item{SceneItemKind::Light, scene.lights[i].id};
        if (insideRect(itemBounds(scene, state, item).expanded(toleranceM), at)) {
            return item;
        }
    }
    for (std::size_t i = scene.instances.size(); i-- > 0;) {
        const SceneItem item{SceneItemKind::Instance, scene.instances[i].id};
        if (insideRect(itemBounds(scene, state, item).expanded(toleranceM), at)) {
            return item;
        }
    }
    for (std::size_t i = scene.obstacles.size(); i-- > 0;) {
        if (i >= state.obstacles.size()) {
            continue;
        }
        if (hitParts(solidParts(scene.obstacles[i].shape, state.obstacles[i]), at, toleranceM)) {
            return SceneItem{SceneItemKind::Obstacle, scene.obstacles[i].id};
        }
    }
    return std::nullopt;
}

std::vector<SceneItem> itemsInRect(const PreviewScene& scene, const SceneState& state,
                                   const aether::PlaneRect& rect) {
    const aether::PlaneRect r{std::min(rect.left, rect.right), std::min(rect.top, rect.bottom),
                              std::max(rect.left, rect.right), std::max(rect.top, rect.bottom)};
    std::vector<SceneItem> out;
    auto consider = [&](SceneItem item) {
        const aether::PlaneRect b = itemBounds(scene, state, item).expanded(1e-6);
        if (b.meets(r)) {
            out.push_back(std::move(item));
        }
    };
    for (const SceneInstance& in : scene.instances) {
        consider({SceneItemKind::Instance, in.id});
    }
    for (const SceneObstacle& o : scene.obstacles) {
        consider({SceneItemKind::Obstacle, o.id});
    }
    for (const SceneLight& l : scene.lights) {
        consider({SceneItemKind::Light, l.id});
    }
    return out;
}

double snapTo(double value, double step) {
    return step > 0 && std::isfinite(value) ? std::round(value / step) * step : value;
}
} // namespace michelsonMorley
