/// @file
/// @brief Edits of a preview scene as commands: what the Scene workspace's tools and Inspector send, and
/// what such an edit reaches in a run that is paused.
/// @details The Scene workspace edits a `PreviewScene` read from the scene document's working text and
/// writes it back with `writeScene` (one history entry per command, a live edit while a drag is held).
/// The commands here change the struct only; they never touch a document or the preview:
///
/// - **Items** of a scene are named by stable paths: `instances[burst]`, `obstacles[wall]`,
///   `lights[source]`, `fog`, `camera`, and `""` for the scene itself (`scenePath`, `sceneItemOf`). The
///   transport finds the instance its buttons act on by the same paths.
/// - **Adding** (05.1): `obstacleFromDrag` is what the Add Obstacle tool makes, a click giving the default
///   size centred on the click, a drag giving the bounds (the rubber band shows `solidParts` of this very
///   obstacle, so the outline is what will be added); `addObstacle`, `addInstance`, `addLight` give new
///   stable ids; `addFog` sets a controlled basic medium (visible, simulated, still air, an even density).
/// - **Group commands** (05.1 point 5) act on several items at once and are one history entry for the
///   caller: move (the delta corrected so the first item lands on the snap grid, so the group keeps its
///   shape), rotate and scale about a pivot, duplicate (new ids), delete (their tracks and events go, their
///   children are detached where they stood at t = 0), lock. Locked obstacles are not moved, turned or
///   scaled. Objects with a parent move in their parent's frame; position and rotation tracks of a moved
///   object are moved with it (the track replaces the pose when sampled).
/// - **Picking**: `pickItem` (lights and instances before obstacles, later obstacles above earlier ones),
///   `itemsInRect` (a marquee), `itemBounds`, `itemsPivot`.
///
/// **What an edit reaches** (05.4 point 5). `editReach` compares the scene before and after by the parts
/// that decide the history (`historyJson`): optical only (lights, optical roles, visibility, the fog's
/// look: the next picture shows it, nothing is replayed), geometry (colliding obstacles nothing simulated
/// hangs on: a paused run can show the new optical result over its kept state, Inspect Lighting, while
/// collisions and flow keep the old geometry until Replay Scene), or history (instances, events, the
/// medium, the camera, an obstacle an instance is attached to: only a replay shows it).
/// `pausedEditAction` turns the reach into what the preview does.
///
/// @code
///   using namespace michelsonMorley;
///   PreviewScene scene = readScene(doc.text()).scene;
///   const PreviewScene before = scene;
///   SceneObstacle wall = obstacleFromDrag(ShapeKind::SlitWall, pressed, released, true, 0.1);
///   std::string id = addObstacle(scene, wall);                       // "slit-wall"
///   doc.edit("Add Slit Wall", "obstacles[" + id + "]", writeScene(scene));
///   EditReach reach = editReach(before, scene);                      // Geometry: it collides
///   GroupEdit moved = moveItems(scene, selected, {0.5, 0}, clock.seconds(), 0.1);
/// @endcode
#pragma once
#include "studio/previewScene.hpp"

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace michelsonMorley {
/// @brief What a scene item path names.
enum class SceneItemKind { Scene, Instance, Obstacle, Light, Fog, Camera };
struct SceneItem {
    SceneItemKind kind = SceneItemKind::Scene;
    std::string id{}; ///< Instances, obstacles and lights; empty for the others.
    bool operator==(const SceneItem&) const = default;
};
/// @return "instances[burst]", "obstacles[wall]", "lights[source]", "fog", "camera", or "" (the scene).
std::string scenePath(const SceneItem& item);
/// @return The item a path names, or nothing for a path that names no scene item.
std::optional<SceneItem> sceneItemOf(std::string_view path);
/// @return Whether the scene holds the item (the scene, its fog and its camera always).
bool hasItem(const PreviewScene& scene, const SceneItem& item);
/// @return The items of paths, those the scene does not hold left out.
std::vector<SceneItem> sceneItems(const PreviewScene& scene, std::span<const std::string> paths);

/// @brief What an edit of a scene reaches (see the file comment).
enum class EditReach {
    None,     ///< Nothing changed.
    Optical,  ///< Only what is drawn: the history stays, the next picture shows it.
    Geometry, ///< Colliding obstacles changed (optical parts maybe too): Inspect Lighting can show it.
    History   ///< Something simulated changed: only a replay shows it.
};
/// @return "none", "optical", "geometry", "history".
const char* editReachName(EditReach reach);
/// @param obstaclesOn The preview's Obstacles switch (off: no obstacle is part of the history).
EditReach editReach(const PreviewScene& before, const PreviewScene& after, bool obstaclesOn = true);

/// @brief What the preview does after an edit of the scene it plays.
enum class PausedEditAction {
    Render,  ///< Nothing special: the new scenario alone shows the edit (no replay is needed or it runs).
    Inspect, ///< Render the edited scene's optical inputs over the kept state: no births, no replay.
    Replay   ///< End any inspection: the history is recomputed with the edit.
};
/// @param paused The clock is paused. @param inspecting Inspect Lighting is on now.
/// @param inspectByDefault The user's choice for paused geometry edits (Inspect Lighting, else Replay).
/// @return Playing: Replay (a playing run replays changed history anyway). Paused: a history edit
/// replays; a geometry edit inspects (or replays when the user chose so); an optical edit, or none, keeps
/// an inspection that is on up to date and otherwise only renders.
PausedEditAction pausedEditAction(EditReach reach, bool paused, bool inspecting, bool inspectByDefault);

// ---- Adding
// ------------------------------------------------------------------------------------------------

/// @return The default obstacle of a kind: its default size, centred on its position, opaque, an R-HRC
/// occluder that collides; named after the kind ("Slit wall").
SceneObstacle defaultObstacle(ShapeKind kind);
/// @brief What the Add Obstacle tool makes from a press at `from` and the pointer at `to`.
/// @details Not dragged (a click): the default obstacle centred on `from`. Dragged: the bounds from `from`
/// to `to` (snapped to `snapM` when positive). Block and Slit Wall take the box (a slit wall's slits run
/// across its longer side, three of them, 0.3 m wide or a quarter of the length shared by the slits when
/// the wall is short); a disc is centred on `from` with the distance as its radius; a segment runs from
/// `from` to `to`; a polygon is the box's four corners; a grating fills the box with bars across its
/// longer side (the spacing spread so the bars fill it). Sizes never fall below 2 cm.
SceneObstacle obstacleFromDrag(ShapeKind kind, WorldPoint from, WorldPoint to, bool dragged,
                               double snapM = 0);
/// @brief Add an obstacle under a new id made from its kind ("slit-wall", "block-2"). @return The id.
std::string addObstacle(PreviewScene& scene, SceneObstacle obstacle);
/// @brief Add an instance of an effect at a point: started at 0 s, natural end, derived seed, no
/// overrides. @return Its id (the effect's id, made unique).
std::string addInstance(PreviewScene& scene, std::string_view effectId, WorldPoint at);
/// @brief Add a small warm disc light (radius 0.1 m, intensity 8) at a point. @return Its id.
std::string addLight(PreviewScene& scene, WorldPoint at);
/// @brief Add Fog: the fog visible and simulated, still air (no wind, no swirl), an even atmosphere.
void addFog(PreviewScene& scene, double atmosphere = .3);

// ---- Group commands ---------------------------------------------------------------------------------------

/// @brief What a group command did.
struct GroupEdit {
    int changed = 0;               ///< Items changed (or made, or removed).
    int skipped = 0;               ///< Items left alone (locked obstacles; fog, camera or scene for delete).
    std::vector<std::string> made; ///< Paths of new items (duplicate).
    std::string note;              ///< For people: what else happened ("2 tracks removed").
};
/// @brief Move items by a plane delta. @param seconds The moment whose poses the delta is seen at (parents).
/// @param snapM Positive: the delta is corrected so the first moved item's position lands on this grid.
GroupEdit moveItems(PreviewScene& scene, std::span<const SceneItem> items, WorldPoint delta, double seconds,
                    double snapM = 0);
/// @brief Turn items about a plane point by `deltaDeg` (positive: clockwise on screen).
GroupEdit rotateItems(PreviewScene& scene, std::span<const SceneItem> items, WorldPoint pivot,
                      double deltaDeg, double seconds);
/// @brief Scale items about a plane point: positions, obstacles' shapes, lights' sizes, instances' scale.
/// A factor that is not positive and finite changes nothing.
GroupEdit scaleItems(PreviewScene& scene, std::span<const SceneItem> items, WorldPoint pivot, double factor,
                     double seconds);
/// @brief Copies under new ids, moved by `offset`; `made` lists them.
GroupEdit duplicateItems(PreviewScene& scene, std::span<const SceneItem> items, WorldPoint offset);
/// @brief Remove obstacles, lights and instances, their tracks and the events of removed instances;
/// objects attached to a removed one are detached and keep the world pose they had at t = 0.
GroupEdit deleteItems(PreviewScene& scene, std::span<const SceneItem> items);
/// @brief Lock or unlock obstacles (the other kinds have no lock).
GroupEdit lockItems(PreviewScene& scene, std::span<const SceneItem> items, bool locked);

/// @return The shape with every length times `factor` (counts and anchors stay).
Shape scaledShape(const Shape& shape, double factor);
/// @brief Add a vertex in the middle of the edge from vertex `after` to the next one. @return Whether the
/// polygon took it (it must stay valid).
bool insertVertex(Shape& shape, int after);
/// @brief Remove a vertex. @return False (nothing changed) below four vertices or when the polygon would
/// become invalid.
bool removeVertex(Shape& shape, int index);

// ---- Picking ----------------------------------------------------------------------------------------------

/// @return The plane rectangle an item covers at a moment (`state` of `sceneStateAt`): an obstacle's parts,
/// a light's size, a 0.5 m box around an instance's position; empty for fog, camera and the scene.
prkos::aether::PlaneRect itemBounds(const PreviewScene& scene, const SceneState& state,
                                    const SceneItem& item);
/// @return The centre of the rectangle around all the items' bounds (rotate and scale turn about it).
WorldPoint itemsPivot(const PreviewScene& scene, const SceneState& state, std::span<const SceneItem> items);
/// @return The item under a plane point: lights and instances first (they are small), then obstacles from
/// the last one (drawn on top); nothing when nothing is within `toleranceM`.
std::optional<SceneItem> pickItem(const PreviewScene& scene, const SceneState& state, WorldPoint at,
                                  double toleranceM);
/// @return The items whose bounds meet a rectangle (a marquee selection).
std::vector<SceneItem> itemsInRect(const PreviewScene& scene, const SceneState& state,
                                   const prkos::aether::PlaneRect& rect);
/// @return `value` rounded to the nearest multiple of `step` (unchanged when `step` is not positive).
double snapTo(double value, double step);
} // namespace michelsonMorley
