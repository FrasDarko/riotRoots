/// @file
/// @brief The preview scene: MichelsonMorley's own document of where, when and in what surroundings effects
/// play (`michelson-morley.scene/1`), and what it says at a moment of scene time.
/// @details A scene holds no effect: instances name effects by id (the effect documents stay Aether's own
/// files). It holds the scenario seed, the fixed step, the camera (a reference viewport of 1920 x 1080, so
/// the preview's own resolution never changes what the simulation sees), instances, obstacles with their
/// roles, light sources, the fog (Aether's `MediumSettings` and `FogLook`), tracks that animate them over
/// scene seconds, and scene events. Every object has a stable id in its scene; references use ids, never row
/// numbers, so reordering changes nothing (instance seeds are `derivedSeed(scene.seed, id)` unless explicit).
///
/// Units and frames: metres, seconds, y down, angles in degrees in the file and in these structs (Aether's
/// radians appear only where the run hands values to Aether), linear colours.
///
/// Reading never throws on content: problems come with JSON pointers, the rest of the scene still reads.
/// Fields this version does not know are kept as they are (shown read-only) and written back. Writing is
/// deterministic: two-space indentation, a fixed key order, numbers in their shortest exact form.
///
/// Times become steps by Aether's rule for bursts: something at `t` seconds happens in the step whose
/// half-open interval [k dt, (k + 1) dt) holds it, `k = floor(t / dt)` (within 1e-9 of a step). Within one
/// step, scene actions are ordered by time, then by the instance's id, then by activation, never by row.
///
/// @code
///   using namespace michelsonMorley;
///   SceneReadResult read = readScene(text);
///   if (!read.ok()) { for (const ReadProblem& p : read.problems) { show(p.path, p.text()); } }
///   PreviewScene scene = std::move(read.scene);
///   std::string id = duplicateObstacle(scene, "wall", {0.5, 0});   // "wall-2", right after the original
///   SceneState now = sceneStateAt(scene, 25 * scene.stepSeconds);    // poses, lights, camera, fog at step
///   25 std::string saved = writeScene(scene);                           // Save Scene writes this text
/// @endcode
#pragma once
#include "studio/obstacles.hpp"
#include "studio/readFields.hpp"

#include "prkos/aether/composite.hpp"
#include "prkos/aether/definition.hpp"
#include "prkos/aether/medium.hpp"
#include "prkos/aether/system.hpp"

#include <nlohmann/json.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace michelsonMorley {
/// The schema this version reads and writes.
inline constexpr std::string_view sceneSchema = "michelson-morley.scene/1";
/// Most activations one instance may repeat (a bound on the future events of a sequence or a loop).
inline constexpr int maxRepeats = 1000;

/// @brief The camera of the scene: what the gameplay view shows at the reference viewport.
struct SceneCamera {
    WorldPoint centre{};
    double zoom = 1; ///< 1 fits a 16 x 10 m working area (prkos::Camera).
    int viewportWidth = 1920, viewportHeight = 1080;
    bool operator==(const SceneCamera&) const = default;
};

/// @brief What ends an instance's activation.
enum class EndRule {
    Natural, ///< It ends by itself when its emitters, lights and particles are done (Aether's release).
    StopAt,  ///< `endSeconds` after its start: a gentle stop (no new emission, what lives finishes).
    KillAt   ///< `endSeconds` after its start: removed at once (smoke it made stays in the medium).
};
/// @brief What an attached instance does when its parent instance has ended.
enum class DetachRule { Stay, Stop, Kill };

/// @brief Activations of one instance at a fixed interval (a sequence of explosions).
struct InstanceRepeat {
    int count = 1;              ///< 1: once.
    double intervalSeconds = 1; ///< Between consecutive starts.
    WorldPoint offset{};        ///< Added to the position per activation, in the parent's frame.
    bool operator==(const InstanceRepeat&) const = default;
};

/// @brief One effect placed in the scene.
struct SceneInstance {
    std::string id{};     ///< Stable within the scene.
    std::string effect{}; ///< The effect's id (`EffectDefinition::id`).
    ScenePose pose{};
    double scale = 1;
    /// Seconds of scene time at which it is created and started; empty: only by "start" events.
    std::optional<double> startSeconds = 0.0;
    EndRule end = EndRule::Natural;
    double endSeconds = 0;               ///< After its start, for StopAt and KillAt.
    std::optional<std::uint32_t> seed{}; ///< Explicit; otherwise `derivedSeed(scene.seed, id)`.
    std::vector<std::pair<std::string, double>> parameters{}; ///< Overrides of the effect's parameters.
    std::string parent{}; ///< Id of an obstacle, a light or an instance it is attached to.
    DetachRule onParentEnd = DetachRule::Stay;
    InstanceRepeat repeat{};
    nlohmann::ordered_json extras = nlohmann::ordered_json::object(); ///< Unknown fields, kept.
};

/// @brief What an obstacle takes part in (work order 05.3).
struct ObstacleRoles {
    bool rhrcOccluder = true; ///< Its optical silhouette blocks light in the plane (Aether's light mask).
    double transmission = 0;  ///< 0..1: share of light the covered part lets through (0: opaque).
    /// Particles bounce off it and the medium does not enter it. Aether has one mask for both, so
    /// "Particle Collision" and "Blocks Flow" are one switch here.
    bool collision = true;
    bool frontMask = false;     ///< Stands in front of the medium for the camera (cuts the visible fog).
    bool cast3DShadows = false; ///< Kept in the file; unavailable: no 3D renderer is connected.
    bool operator==(const ObstacleRoles&) const = default;
};

/// @brief A piece of test geometry.
struct SceneObstacle {
    std::string id{}, name{};
    Shape shape{};
    ScenePose pose{};
    std::string parent{};
    bool visible = true; ///< Drawn as a silhouette in the preview; says nothing about its roles.
    bool enabled = true; ///< Takes part in the scene at all.
    bool locked = false; ///< Not movable in the viewport.
    ObstacleRoles roles{};
    prkos::aether::Rgb colour{.32f, .33f, .35f}; ///< Material colour of its silhouette, linear.
    std::string note{};                          ///< E.g. "stand-in shape of the Crawler".
    /// Unknown fields, kept. Unknown members of nested objects (shape, roles) sit under the same key here
    /// ({"shape": {"future": 1}}) and are merged back into them when writing.
    nlohmann::ordered_json extras = nlohmann::ordered_json::object();
};

/// @brief A light source of the scene (not part of an effect): `aether::LightSource` in scene terms.
struct SceneLight {
    std::string id{}, name{};
    prkos::aether::SourceShape shape = prkos::aether::SourceShape::Disc;
    ScenePose pose{};     ///< For a directional light the rotation is its beam's direction.
    WorldPoint to{1, 0};  ///< Segment: second end, local.
    double radiusM = .05; ///< Disc: finite, never a point.
    WorldPoint halfSize{.05, .05};
    prkos::aether::Rgb colour{1, 1, 1};
    double intensity = 4; ///< A receiver 1 m away in open space gets intensity / (2 pi).
    bool directional = false;
    double apertureDeg = 180; ///< Full opening of a directional light.
    double housingM = .12;
    bool opaque = false;
    bool enabled = true;
    std::string parent{};
    nlohmann::ordered_json extras = nlohmann::ordered_json::object();
};

/// @brief The medium and how it looks.
struct SceneFog {
    /// The fog is seen (off: Aether's FogMode::None for the preview; the simulation runs on).
    bool visible = true;
    /// The CPU medium is stepped (off: particles follow wind and swirl only). Changes the history.
    bool simulate = true;
    prkos::aether::MediumSettings medium{};
    prkos::aether::FogLook look{};
    nlohmann::ordered_json extras = nlohmann::ordered_json::object();
};

/// @brief What a track animates.
enum class TrackTarget { Obstacle, Light, Instance, Camera, Fog };
enum class TrackProperty {
    Position,    ///< [x, y] of an obstacle, light or instance, or the camera's centre.
    RotationDeg, ///< Of an obstacle, a light (its direction) or an instance.
    Scale,       ///< Of an instance.
    Intensity,   ///< Of a light.
    Zoom,        ///< Of the camera.
    Atmosphere,  ///< Of the fog (MediumSettings::atmosphere).
    Wind,        ///< [x, y] of the fog (MediumSettings::wind).
    Parameter    ///< One effect parameter of an instance (`SceneTrack::parameter`).
};
/// @brief How a track goes from one key to the next.
enum class TrackEase { Linear, Step, Smooth };
struct TrackKey {
    double atSeconds = 0;
    WorldPoint value{};                 ///< Scalars use `x`.
    TrackEase ease = TrackEase::Linear; ///< Towards the next key.
    /// Reaching this key is a jump, not a motion: trails break, and a camera key marks a cut.
    bool jump = false;
    nlohmann::ordered_json extras = nlohmann::ordered_json::object();
};
struct SceneTrack {
    std::string id{};
    TrackTarget target = TrackTarget::Obstacle;
    std::string object{}; ///< Id of the animated object (empty for the camera and the fog).
    TrackProperty property = TrackProperty::Position;
    std::string parameter{};      ///< For Parameter.
    std::vector<TrackKey> keys{}; ///< In time order.
    double loopSeconds = 0;       ///< Positive: the keys repeat with this period (sampling only).
    nlohmann::ordered_json extras = nlohmann::ordered_json::object();
};

enum class SceneEventKind {
    Start,    ///< Start an instance (again): a new activation.
    Stop,     ///< Stop every live activation of an instance gently.
    Kill,     ///< Remove them at once.
    CameraCut ///< The view jumps: Aether drops history held in screen-fixed images.
};
struct SceneEvent {
    std::string id{};
    double atSeconds = 0;
    SceneEventKind kind = SceneEventKind::Start;
    std::string instance{}; ///< For Start, Stop, Kill.
    nlohmann::ordered_json extras = nlohmann::ordered_json::object();
};

/// @brief The whole scene document.
struct PreviewScene {
    std::string schema{sceneSchema};
    std::string id{}, name{};
    std::uint32_t seed = 1;                                           ///< The scenario seed.
    double stepSeconds = prkos::aether::SystemSettings{}.stepSeconds; ///< dt; the game's step is 1/120.
    double durationSeconds = 4; ///< Length of the timeline (the default loop's out point).
    double marginM = 2;         ///< Sources and obstacles this far outside the view still count.
    prkos::aether::Rgb background{.045f, .05f, .06f};
    std::string scaleNote{}; ///< For people: what gives the scale ("the protagonist is 1.7 m tall").
    SceneCamera camera{};
    std::vector<SceneInstance> instances{};
    std::vector<SceneObstacle> obstacles{};
    std::vector<SceneLight> lights{};
    SceneFog fog{};
    std::vector<SceneTrack> tracks{};
    std::vector<SceneEvent> events{};
    nlohmann::ordered_json extras = nlohmann::ordered_json::object();
};

/// @brief What reading a scene gave.
struct SceneReadResult {
    PreviewScene scene;                       ///< What could be read; defaults where a field was broken.
    std::vector<ReadProblem> problems{};      ///< Empty when the scene is valid.
    std::vector<std::string> unknownFields{}; ///< Pointers of members kept without being understood.
    bool ok() const {
        return problems.empty();
    }
};
/// @brief Read a scene document. Never throws for bad input.
SceneReadResult readScene(std::string_view text);
SceneReadResult readSceneJson(const nlohmann::ordered_json& json);
/// @return The scene as JSON in the fixed key order.
nlohmann::ordered_json sceneJson(const PreviewScene& scene);
/// @return The scene's text: `sceneJson` with two-space indentation and a final newline.
std::string writeScene(const PreviewScene& scene);
/// @brief Problems of meaning (ids, parents, shapes, ranges), by pointer; also part of `readScene`.
std::vector<ReadProblem> checkScene(const PreviewScene& scene);

/// @return The instance's seed: explicit, or derived from the scenario seed and its id.
std::uint32_t instanceSeed(const PreviewScene& scene, const SceneInstance& instance);
/// @return The seed of activation `n` of an instance (0 is the instance's own seed).
std::uint32_t activationSeed(std::uint32_t instanceSeed, int activation);
/// @return `base`, or `base-2`, `base-3`, ... : an id no object of the scene has.
std::string uniqueId(const PreviewScene& scene, std::string_view base);
/// @brief Copy an obstacle, a light or an instance under a new id, right after it, moved by `offset`.
/// @return The new id, or empty when there is no such object.
std::string duplicateObstacle(PreviewScene& scene, std::string_view id, WorldPoint offset);
std::string duplicateLight(PreviewScene& scene, std::string_view id, WorldPoint offset);
std::string duplicateInstance(PreviewScene& scene, std::string_view id, WorldPoint offset);
/// @return How many instances play the effect ("Edit Definition: used by 3 instances").
int instancesUsing(const PreviewScene& scene, std::string_view effectId);
/// @return A copy of `base` whose only instance is `effectId` at the origin (Preview Solo): camera, fog,
/// obstacles and lights stay, the original scene is untouched.
PreviewScene soloScene(const PreviewScene& base, std::string_view effectId);
/// @return A new empty scene: camera at the origin, neutral background, the default fog, no objects.
PreviewScene newScene(std::string id, std::string name);

/// @return The value of a track at `seconds` (before the first key: the first; after the last: the last).
WorldPoint sampleTrack(const SceneTrack& track, double seconds);
/// @return Whether a key marked `jump` lies in (fromSeconds, toSeconds].
bool trackJumps(const SceneTrack& track, double fromSeconds, double toSeconds);

/// @brief Everything a scene says at one moment, resolved: tracks applied, parents followed.
/// @details Indices follow the scene's vectors. Instances' world poses are those of their first
/// activation; activation n adds `n * repeat.offset` turned by the parent's rotation.
struct SceneState {
    double seconds = 0;
    std::vector<ScenePose> obstacles{}, lights{}, instances{};
    std::vector<double> instanceScale{};
    std::vector<double> lightIntensity{};
    /// Parameter tracks of instances: (instance index, parameter, value) at this moment.
    std::vector<std::pair<int, std::pair<std::string, double>>> parameters{};
    SceneCamera camera{};
    prkos::aether::MediumSettings medium{};
};
/// @brief Resolve the scene at `seconds`. Parents that are instances are followed by their scene pose
/// (whether a parent instance has ended is the run's business).
SceneState sceneStateAt(const PreviewScene& scene, double seconds);

/// @return The step that holds a moment: floor(seconds / dt), within 1e-9 of a step, never below 0.
std::int64_t stepOfSeconds(double seconds, double stepSeconds);

/// @brief One thing the scene does at a step, in the order it is done.
struct ScheduledAction {
    enum class Kind { Start, Stop, Kill, CameraCut } kind = Kind::Start;
    std::int64_t step = 0;
    double atSeconds = 0;
    int instance = -1;    ///< Index into scene.instances.
    int activation = -1;  ///< Start: the new activation's ordinal; Stop/Kill from an end rule: which one.
    std::string source{}; ///< "instance <id>", "event <id>", "end rule <id>#n".
};
/// @brief Every action of the scene from step 0 up to (not including) `endStep`, ordered by step, time,
/// instance id, activation and kind. Events at the same moment always come in this order, whatever the
/// rows of the document.
std::vector<ScheduledAction> sceneSchedule(const PreviewScene& scene, std::int64_t endStep);

/// @return Whether the object id names an obstacle, a light or an instance of the scene.
bool hasObject(const PreviewScene& scene, std::string_view id);
/// @return Index of the obstacle, light or instance with that id, or -1.
int obstacleIndex(const PreviewScene& scene, std::string_view id);
int lightIndex(const PreviewScene& scene, std::string_view id);
int instanceIndex(const PreviewScene& scene, std::string_view id);
} // namespace michelsonMorley
