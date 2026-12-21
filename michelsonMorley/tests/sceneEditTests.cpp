// The Scene workspace's commands (work order MM_05, MM_09): adding obstacles by click or drag, group moves,
// turns and scales, duplicate and delete, polygon vertices, picking, and what an edit reaches in a paused
// run (Inspect Lighting or Replay Scene).
#include "studio/sceneEdit.hpp"
#include "tests/testing.hpp"

#include <cmath>
#include <string>
#include <vector>

using namespace michelsonMorley;
using namespace michelsonMorley::testing;
namespace aether = prkos::aether;

namespace {
/// The experiment of 06.3: an explosion, a lamp, a full wall and a floor the explosion stands on.
PreviewScene chamber() {
    PreviewScene s = newScene("chamber", "Chamber");
    SceneInstance boom;
    boom.id = "boom";
    boom.effect = "explosion";
    boom.pose.position = {-5, 0};
    s.instances.push_back(boom);
    SceneObstacle wall = defaultObstacle(ShapeKind::Block);
    wall.id = "wall";
    wall.shape.heightM = 20;
    s.obstacles.push_back(wall);
    SceneObstacle stand = defaultObstacle(ShapeKind::Block);
    stand.id = "stand";
    stand.pose.position = {-5, 1};
    s.obstacles.push_back(stand);
    s.instances[0].parent = "stand";
    s.instances[0].pose.position = {0, -1};
    s.lights.push_back({.id = "lamp", .pose = {{-3, 0}, 0}, .intensity = 8});
    return s;
}

std::vector<SceneItem> items(std::initializer_list<const char*> paths) {
    std::vector<SceneItem> out;
    for (const char* p : paths) {
        out.push_back(*sceneItemOf(p));
    }
    return out;
}
} // namespace

MM_TEST(sceneItemPathsRoundTrip) {
    for (const SceneItem& item :
         {SceneItem{SceneItemKind::Obstacle, "wall"}, SceneItem{SceneItemKind::Light, "lamp"},
          SceneItem{SceneItemKind::Instance, "boom"}, SceneItem{SceneItemKind::Fog, ""},
          SceneItem{SceneItemKind::Camera, ""}, SceneItem{}}) {
        require(sceneItemOf(scenePath(item)) == item, "path " + scenePath(item) + " names its item again");
    }
    require(sceneItemOf("obstacles[wall]/shape/gapM")->id == "wall", "a field path names its item");
    require(!sceneItemOf("emitters[fire]"), "an effect's path names no scene item");
    const std::vector<std::string> paths{"obstacles[wall]", "obstacles[gone]", "lights[lamp]",
                                         "obstacles[wall]"};
    require(sceneItems(chamber(), paths).size() == 2, "missing and repeated items are left out");
}

MM_TEST(editReachSeparatesOpticalGeometryAndHistory) {
    const PreviewScene base = chamber();
    require(editReach(base, base) == EditReach::None, "no change");

    PreviewScene lamp = base;
    lamp.lights[0].pose.position = {-2, 0};
    lamp.lights[0].intensity = 20;
    require(editReach(base, lamp) == EditReach::Optical, "a light is optical only");

    PreviewScene roles = base;
    roles.obstacles[0].roles.rhrcOccluder = false;
    roles.obstacles[0].roles.transmission = .5;
    roles.obstacles[0].visible = false;
    roles.obstacles[0].colour = {1, 0, 0};
    require(editReach(base, roles) == EditReach::Optical, "optical roles and the silhouette are optical");

    PreviewScene moved = base;
    moved.obstacles[0].pose.position = {1, 0};
    require(editReach(base, moved) == EditReach::Geometry, "a colliding wall moved: geometry");
    moved.lights[0].intensity = 2;
    require(editReach(base, moved) == EditReach::Geometry, "geometry with an optical change is geometry");

    PreviewScene added = base;
    addObstacle(added, obstacleFromDrag(ShapeKind::SlitWall, {-2, -5}, {-1.6, 5}, true));
    require(editReach(base, added) == EditReach::Geometry, "a new slit wall is geometry");

    PreviewScene opticalWall = base;
    SceneObstacle glass = defaultObstacle(ShapeKind::Block);
    glass.roles.collision = false;
    addObstacle(opticalWall, glass);
    require(editReach(base, opticalWall) == EditReach::Optical, "a wall that does not collide is optical");
    require(editReach(base, moved, false) == EditReach::Optical,
            "with the Obstacles switch off no obstacle is part of the history");

    PreviewScene stand = base;
    stand.obstacles[1].pose.position = {-4, 1};
    require(editReach(base, stand) == EditReach::History, "the explosion hangs on the stand: history");

    PreviewScene start = base;
    start.instances[0].startSeconds = .5;
    require(editReach(base, start) == EditReach::History, "an instance's start is history");

    PreviewScene fog = base;
    fog.fog.medium.atmosphere = .4;
    require(editReach(base, fog) == EditReach::History, "the medium is history");
    PreviewScene look = base;
    look.fog.look.scatterGain = 2;
    require(editReach(base, look) == EditReach::Optical, "the fog's look is optical");
}

MM_TEST(pausedEditsInspectGeometryAndReplayHistory) {
    require(pausedEditAction(EditReach::Geometry, true, false, true) == PausedEditAction::Inspect,
            "paused: a moved wall is inspected by default");
    require(pausedEditAction(EditReach::Geometry, true, false, false) == PausedEditAction::Replay,
            "the user may choose Replay Scene for geometry");
    require(pausedEditAction(EditReach::History, true, true, true) == PausedEditAction::Replay,
            "a history edit ends the inspection");
    require(pausedEditAction(EditReach::Optical, true, true, true) == PausedEditAction::Inspect,
            "an optical edit keeps an inspection up to date");
    require(pausedEditAction(EditReach::Optical, true, false, true) == PausedEditAction::Render,
            "an optical edit alone needs no inspection");
    require(pausedEditAction(EditReach::Geometry, false, false, true) == PausedEditAction::Replay,
            "playing never inspects");
}

MM_TEST(addObstacleByClickOrDrag) {
    const SceneObstacle clicked = obstacleFromDrag(ShapeKind::SlitWall, {2, 1}, {2, 1}, false);
    require(clicked.pose.position == WorldPoint{2, 1}, "a click places the default size at the click");
    require(validShape(clicked.shape) && clicked.shape.slits == 3, "the default slit wall is valid");

    const SceneObstacle wall = obstacleFromDrag(ShapeKind::SlitWall, {-2.03, 5.02}, {-1.58, -4.97}, true, .1);
    requireNear(wall.shape.widthM, .4, 1e-9, "the drag's width, snapped");
    requireNear(wall.shape.heightM, 10, 1e-9, "the drag's height, snapped");
    requireNear(wall.pose.position.x, -1.8, 1e-9, "centred on the bounds");
    require(wall.shape.slitOrientation == SlitOrientation::Horizontal, "a tall wall has horizontal slits");
    require(validShape(wall.shape), "valid");
    const std::vector<SolidPart> parts = solidParts(wall.shape, wall.pose);
    require(parts.size() == 4, "three slits, four parts: the rubber band shows what will be added");
    const aether::PlaneRect bounds = partsBounds(parts);
    requireNear(bounds.top, -5, 1e-9, "the outline spans the drag");
    requireNear(bounds.bottom, 5, 1e-9, "the outline spans the drag");

    const SceneObstacle shortWall = obstacleFromDrag(ShapeKind::SlitWall, {0, 0}, {.1, .3}, true);
    require(validShape(shortWall.shape), "a short wall keeps its slits narrower than its length");

    for (const ShapeKind kind : {ShapeKind::Block, ShapeKind::Disc, ShapeKind::Segment, ShapeKind::Polygon,
                                 ShapeKind::Grating, ShapeKind::SlitWall}) {
        const SceneObstacle a = obstacleFromDrag(kind, {0, 0}, {1.3, .7}, true);
        const SceneObstacle b = obstacleFromDrag(kind, {0, 0}, {0, 0}, false);
        require(validShape(a.shape) && validShape(b.shape),
                std::string("dragged and clicked shapes are valid: ") + shapeKindName(kind));
        require(!solidParts(a.shape, a.pose).empty(), "and have parts");
    }
    const SceneObstacle grating = obstacleFromDrag(ShapeKind::Grating, {0, 0}, {2, 1}, true);
    requireNear(partsBounds(solidParts(grating.shape, grating.pose)).width(), 2, 1e-6,
                "the bars fill the grating's box");

    PreviewScene scene = chamber();
    const std::string id = addObstacle(scene, wall);
    const std::string again = addObstacle(scene, wall);
    require(id == "slit-wall" && again == "slit-wall-2", "new ids from the kind: " + id + ", " + again);
    require(scene.obstacles.back().name == "Slit wall", "named after its kind");
    const SceneReadResult read = readScene(writeScene(scene));
    require(read.ok(), "the scene with the new walls reads back");
    require(read.scene.obstacles.back().shape == scene.obstacles.back().shape, "the shape comes back");
}

MM_TEST(groupMoveRotateScaleAndLock) {
    PreviewScene scene = chamber();
    const std::vector<SceneItem> both = items({"obstacles[wall]", "lights[lamp]"});
    GroupEdit moved = moveItems(scene, both, {.33, .12}, 0, .25);
    require(moved.changed == 2, "both moved");
    requireNear(scene.obstacles[0].pose.position.x, .25, 1e-9, "the first item lands on the snap grid");
    requireNear(scene.obstacles[0].pose.position.y, 0, 1e-9, "the first item lands on the snap grid");
    requireNear(scene.lights[0].pose.position.x, -2.75, 1e-9, "the others keep their place relative to it");

    // An obstacle attached to a turned parent moves in the parent's frame: its world place follows the drag.
    PreviewScene attached = chamber();
    attached.obstacles[1].pose.rotationDeg = 90;
    SceneObstacle plate = defaultObstacle(ShapeKind::Block);
    plate.id = "plate";
    plate.parent = "stand";
    attached.obstacles.push_back(plate);
    const WorldPoint before = sceneStateAt(attached, 0).obstacles[2].position;
    const std::vector<SceneItem> plateOnly = items({"obstacles[plate]"});
    moveItems(attached, plateOnly, {1, 0}, 0);
    const WorldPoint after = sceneStateAt(attached, 0).obstacles[2].position;
    requireNear(after.x - before.x, 1, 1e-9, "world x moved by the drag");
    requireNear(after.y - before.y, 0, 1e-9, "world y stayed");

    PreviewScene turned = chamber();
    const std::vector<SceneItem> wallOnly = items({"obstacles[wall]"});
    rotateItems(turned, wallOnly, {1, 0}, 90, 0);
    requireNear(turned.obstacles[0].pose.position.x, 1, 1e-9, "turned about the pivot");
    requireNear(turned.obstacles[0].pose.position.y, -1, 1e-9, "x towards y is clockwise on screen");
    requireNear(turned.obstacles[0].pose.rotationDeg, 90, 1e-9, "and itself turned");

    PreviewScene scaled = chamber();
    scaleItems(scaled, wallOnly, {1, 0}, 2, 0);
    requireNear(scaled.obstacles[0].pose.position.x, -1, 1e-9, "scaled about the pivot");
    requireNear(scaled.obstacles[0].shape.heightM, 40, 1e-9, "the shape grew");
    require(scaleItems(scaled, wallOnly, {0, 0}, 0, 0).changed == 0, "a zero factor changes nothing");

    PreviewScene locked = chamber();
    require(lockItems(locked, both, true).changed == 1, "only obstacles have a lock");
    const GroupEdit refused = moveItems(locked, both, {1, 0}, 0);
    require(refused.changed == 1 && refused.skipped == 1, "a locked obstacle stays");
    requireNear(locked.obstacles[0].pose.position.x, 0, 1e-12, "the wall did not move");

    // A moved object with a position track moves its track (the track replaces the pose).
    PreviewScene animated = chamber();
    SceneTrack slide{.id = "slide", .target = TrackTarget::Obstacle, .object = "wall"};
    slide.keys = {{.atSeconds = 0, .value = {0, 0}}, {.atSeconds = 1, .value = {2, 0}}};
    animated.tracks.push_back(slide);
    moveItems(animated, wallOnly, {0, 1}, .5);
    requireNear(sceneStateAt(animated, .5).obstacles[0].position.y, 1, 1e-9, "the track moved with it");
}

MM_TEST(duplicateAndDeleteKeepReferencesSound) {
    PreviewScene scene = chamber();
    const std::vector<SceneItem> pair = items({"obstacles[wall]", "instances[boom]"});
    const GroupEdit copies = duplicateItems(scene, pair, {.5, 0});
    require(copies.made.size() == 2, "two copies");
    require(copies.made[0] == "obstacles[wall-2]" && copies.made[1] == "instances[boom-2]",
            "new ids: " + copies.made[0] + ", " + copies.made[1]);
    require(!scene.instances[1].seed, "the copy of an instance gets its own derived seed");

    SceneTrack slide{.id = "slide", .target = TrackTarget::Instance, .object = "boom"};
    slide.keys = {{.atSeconds = 0, .value = {0, 0}}};
    scene.tracks.push_back(slide);
    scene.events.push_back(
        {.id = "again", .atSeconds = 1, .kind = SceneEventKind::Start, .instance = "boom"});
    const WorldPoint boomAt = sceneStateAt(scene, 0).instances[0].position;
    const std::vector<SceneItem> stand = items({"obstacles[stand]", "camera"});
    const GroupEdit gone = deleteItems(scene, stand);
    require(gone.changed == 1 && gone.skipped == 1, "the stand removed; the camera cannot be");
    require(scene.instances[0].parent.empty(), "the explosion is detached");
    requireNear(scene.instances[0].pose.position.x, boomAt.x, 1e-9, "and stays where it stood");
    const std::vector<SceneItem> boom = items({"instances[boom]"});
    const GroupEdit removed = deleteItems(scene, boom);
    require(removed.changed == 1 && scene.tracks.empty() && scene.events.empty(),
            "its track and events go with it: " + removed.note);
    require(checkScene(scene).empty(), "nothing dangles");
}

MM_TEST(polygonVerticesStayValid) {
    Shape square = obstacleFromDrag(ShapeKind::Polygon, {0, 0}, {1, 1}, true).shape;
    require(square.vertices.size() == 4, "a dragged polygon is the box's corners");
    require(insertVertex(square, 1) && square.vertices.size() == 5, "a vertex in the middle of an edge");
    requireNear(square.vertices[2].x, .5, 1e-12, "the edge's midpoint");
    require(removeVertex(square, 2) && square.vertices.size() == 4, "removed again");
    require(removeVertex(square, 0) && square.vertices.size() == 3, "down to a triangle");
    require(!removeVertex(square, 0), "never below three vertices");
    require(!insertVertex(square, 7), "no such edge");
}

MM_TEST(pickingPrefersSmallThingsAndLaterObstacles) {
    PreviewScene scene = chamber();
    SceneObstacle front = defaultObstacle(ShapeKind::Block);
    front.id = "front";
    scene.obstacles.push_back(front);
    const SceneState state = sceneStateAt(scene, 0);
    require(pickItem(scene, state, {0, 0}, .05)->id == "front", "the later obstacle is on top");
    require(pickItem(scene, state, {-3.02, 0}, .05)->kind == SceneItemKind::Light, "the lamp is picked");
    require(pickItem(scene, state, {-5, 0}, .05)->kind == SceneItemKind::Instance, "the instance is picked");
    require(!pickItem(scene, state, {6, 6}, .05), "nothing far away");
    const std::vector<SceneItem> boxed = itemsInRect(scene, state, {-3.5, -.5, .1, .5});
    require(boxed.size() == 3,
            "the marquee meets the wall, the front block and the lamp: " + std::to_string(boxed.size()));
    const std::vector<SceneItem> all = items({"obstacles[wall]", "lights[lamp]"});
    requireNear(itemsPivot(scene, state, all).x, -1.425, 1e-9, "the pivot is the middle of their bounds");
}
