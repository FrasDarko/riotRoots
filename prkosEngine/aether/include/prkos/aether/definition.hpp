/// @file
/// @brief An effect as data: what a designer, an AI tool in the editor or MichelsonMorley writes and the
/// runtime plays. Loaded from JSON by `library.hpp`; every field is described in `aether/EFFECTS.md`.
/// @details A definition is immutable once loaded and shared (`std::shared_ptr<const EffectDefinition>`) by
/// the library and every instance playing it, so a replaced version stays alive until its last instance
/// ends. It holds no code: emitters, particles, textures, lights and contributions to the medium are
/// described by numbers, curves and names. Indices between its parts (a texture of a render, a target
/// emitter of an event, a parameter of a Scalar) are resolved by the loader and always valid.
///
/// Units: metres, seconds, radians, linear light. Positions of an effect are relative to its instance's
/// transform; `Space` says whether particles stay where they were born or follow the instance.
///
/// @code
///   using namespace prkos::aether;
///   std::shared_ptr<const EffectDefinition> sparks = library.find("spark-burst");
///   int power = sparks->parameterIndex("power");          // -1 when it has none
///   for (const EmitterDef& e : sparks->emitters) { ... }
/// @endcode
#pragma once
#include "prkos/aether/curves.hpp"
#include "prkos/aether/types.hpp"
#include "prkos/geometry/worldScale.hpp"

#include <limits>
#include <string>
#include <string_view>
#include <vector>

namespace prkos::aether {
/// The schema this runtime reads: `"schema": "prkos.aether.effect/1"`.
inline constexpr std::string_view effectSchema = "prkos.aether.effect/1";

/// @brief A number a person may tune while the effect plays.
struct Parameter {
    std::string name; ///< Unique within the effect.
    std::string unit; ///< For people and tools only ("m", "1/s", "1"); not converted.
    double defaultValue = 0;
    double minimum = 0, maximum = 1; ///< Values set outside are clamped (and reported once).
    /// How a change reaches the effect: at once (Step) or eased over `easeSeconds` (Linear, Smooth).
    Interpolation interpolation = Interpolation::Step;
    double easeSeconds = 0;
    bool tunable = true; ///< Shown to tools for tuning; false for values only code sets.
};

/// @brief How pixels of a texture are to be read.
enum class ColourSpace { Srgb, Linear };
enum class AlphaMode { Straight, Premultiplied };
enum class ReadOrder { Rows, Columns };

/// @brief A static image or a flipbook: a regular grid of frames in one image.
/// @details Frames are counted in `order` from cell 0; the animation uses `frames` of them starting at
/// `first`. Extra maps (emission, density, occlusion) share the grid and the timing of the colour image but
/// may have another pixel size. Loading and uploading the pixels is the renderer's work; the definition
/// only names the files below the asset folder.
struct TextureDef {
    std::string id;
    std::string path;                                     ///< Colour and alpha, relative to the asset folder.
    std::string emissionPath, densityPath, occlusionPath; ///< Optional extra maps.
    int columns = 1, rows = 1;
    int first = 0;  ///< First valid frame index.
    int frames = 1; ///< Number of valid frames: first + frames <= columns * rows.
    ReadOrder order = ReadOrder::Rows;
    ColourSpace colourSpace = ColourSpace::Srgb;
    AlphaMode alpha = AlphaMode::Straight;
    int paddingPx = 0;  ///< Guard pixels inside each cell's border, against bleeding of neighbours.
    int maxMip = -1;    ///< Coarsest mip level allowed; -1 lets the renderer derive it from padding.
    bool sharp = false; ///< Nearest sampling: for pixel art; smooth otherwise.
};

/// @brief How a flipbook's frame follows time.
enum class AnimationClock {
    Fps,     ///< `q = age * fps + phase`
    Lifetime ///< `q = frames * age / lifetime + phase`
};
/// @brief What happens after the last frame.
enum class AnimationEnd {
    Loop, ///< Starts again at the first frame.
    Hold, ///< Stays on the last frame.
    Once  ///< The element is no longer drawn (its particle lives on).
};
struct Animation {
    AnimationClock clock = AnimationClock::Fps;
    double fps = 24;
    AnimationEnd end = AnimationEnd::Loop;
    double phaseFrames = 0;   ///< Start offset, in frames.
    bool randomPhase = false; ///< Adds a random whole frame per particle: crowds of the same flame.
    bool interpolate = false; ///< Blend neighbouring frames (premultiplied) instead of stepping.
};

/// @brief Where a particle or a field contribution takes its shape from.
enum class ChannelKind { None, Alpha, Luminance, Red, Green, Blue, Map };
struct ChannelSource {
    ChannelKind kind = ChannelKind::None;
    float scale = 1;
};

enum class RenderKind {
    None,   ///< Not drawn: a particle that only emits light, injects density or carries events.
    Sprite, ///< A textured quad (or a soft dot without a texture).
    Trail,  ///< A ribbon through the particle's recent positions.
    Beam    ///< A strip along the instance's polyline (arcs, lasers, beams).
};
enum class Blend {
    Premultiplied, ///< Covers what is behind by its alpha.
    Additive       ///< Adds light; covers nothing.
};
/// @brief Which internal resolution a drawn element goes to.
enum class ResolutionGroup {
    Sharp, ///< Full resolution: sparks, debris, thin trails.
    Soft   ///< Lower resolution: smoke, flames, wide translucent trails.
};
/// @brief Where an element is drawn relative to the medium of the plane.
enum class Layer { Behind, Inside, Front };

/// @brief How an emitter's particles are drawn and what their pictures contribute to the plane's fields.
struct RenderDef {
    RenderKind kind = RenderKind::Sprite;
    int texture = -1;          ///< Index into EffectDefinition::textures; -1 is a soft round dot.
    WorldPoint anchor{.5, .5}; ///< Point of the frame placed on the particle, in frame units.
    Blend blend = Blend::Premultiplied;
    int order = 0; ///< Drawing order within a layer; smaller first.
    ResolutionGroup group = ResolutionGroup::Sharp;
    Layer layer = Layer::Inside;
    Animation animation;
    ChannelSource emission;         ///< Shape of the particle's light in the plane (default: none).
    ChannelSource density;          ///< Shape of its density in the medium (default: none).
    ChannelSource occlusion;        ///< Shape of what it blocks of the light (default: none).
    bool onlyThroughMedium = false; ///< Draw nothing directly: the particle is seen as the medium it fills.
    float bloomScale = 1;           ///< Share of the drawn colour that may bloom; light into the plane stays.
    float importance = 1;           ///< 0 to 1: what quality steps keep longest.
    float trailStrength = 0;   ///< Sprite only: relative brightness of a trail following the same particle.
    int trailPoints = 16;      ///< Trail: most points kept.
    double trailSeconds = .25; ///< Trail: longest age of a point.
    double widthM = .05;       ///< Trail and beam: width, metres.
    float softness = 0; ///< Trail and beam: share of the half width its edge fades over; 0: a sharp edge.

    bool hasTrail() const {
        return kind == RenderKind::Trail || (kind == RenderKind::Sprite && trailStrength > 0);
    }
};

/// @brief The region new particles are born in, in the emitter's local frame.
enum class EmitterShapeKind { Point, Segment, Disc, Box };
struct EmitterShape {
    EmitterShapeKind kind = EmitterShapeKind::Point;
    WorldPoint offset{};   ///< Centre (or first end of a segment).
    WorldPoint to{};       ///< Segment: second end.
    double radius = 0;     ///< Disc.
    WorldPoint halfSize{}; ///< Box.
    bool edgeOnly = false; ///< Born on the outline only (disc and box).
};

/// @brief Which frame particles live in.
enum class Space {
    World, ///< Born relative to the instance, then free: smoke stays when the torch moves on.
    Local, ///< Follow the instance's transform for their whole life.
    Screen ///< Drawn relative to the view. Writes no light, density or occlusion into the plane.
};

/// @brief A group of particles born at one moment of the emitter's cycle.
struct Burst {
    double at = 0; ///< Seconds after the start of each cycle: fires when a step's [t0, t1) contains it.
    Range count;   ///< Rounded down; a fraction becomes a chance for one more.
};

/// @brief When an emitter emits.
struct EmitterTiming {
    double start = 0;    ///< Seconds after the instance starts.
    double duration = 0; ///< Length of one cycle; 0 means it never ends (and cannot loop).
    bool loop = false;   ///< Start a new cycle when one ends.
    Scalar rate;         ///< Continuous births per second.
    std::vector<Burst> bursts;
};

/// @brief What a particle does on contact with what is solid.
enum class Collision { None, Die, Bounce, Stick };

/// @brief How a particle is born and moves.
struct ParticleDef {
    Range lifetime = Range::fixed(1);
    Range speed = Range::fixed(0);             ///< Metres per second at birth.
    double directionRad = -1.5707963267948966; ///< Mean direction at birth: up (y is down).
    double spreadRad = 0;                      ///< Full width of the cone of directions.
    double inheritVelocity = 0;                ///< Share of the instance's own velocity given at birth.
    WorldPoint acceleration{};                 ///< m/s^2, for example gravity {0, 9.81}.
    double drag = 0;                           ///< 1/s: velocity loses this share per second, stably.
    double followMedium = 0;                   ///< 1/s: how fast velocity turns into the medium's.
    Range rotation = Range::fixed(0);          ///< Radians at birth.
    Range spin = Range::fixed(0);              ///< Radians per second.
    Collision collision = Collision::None;
    double restitution = .3;        ///< Bounce: kept share of the speed into the surface.
    double friction = .2;           ///< Bounce: lost share of the speed along it.
    Range size = Range::fixed(.1);  ///< Metres across at birth.
    Curve<float> sizeOverLife;      ///< Multiplier of size (empty: 1).
    Curve<Rgb> colourOverLife;      ///< Multiplier of the texture's colour, linear HDR (empty: white).
    Curve<float> alphaOverLife;     ///< Multiplier of alpha (empty: 1).
    Curve<float> emissionOverLife;  ///< Light into the plane, times colour (empty: none).
    Curve<float> densityOverLife;   ///< Density injected per second over its area (empty: none).
    Curve<float> occlusionOverLife; ///< Coverage blocking light, 0 to 1 (empty: none).
};

/// @brief What starts an event.
enum class Trigger {
    Birth,   ///< A particle of the emitter is born.
    Death,   ///< A particle of the emitter ends its life (not when it is removed by a kill).
    Contact, ///< A particle of the emitter touches what is solid.
    Time     ///< The emitter's cycle reaches `atSeconds`.
};
/// @brief A consequence: particles of another emitter, or another effect, where something happened.
struct EventDef {
    Trigger on = Trigger::Death;
    double atSeconds = 0; ///< Time trigger: seconds into the emitter's cycle.
    int emitter = -1;     ///< Target emitter of this effect, or -1.
    std::string effect;   ///< Or: the id of another effect started there (resolved by the library).
    double delaySeconds = 0;
    double probability = 1;        ///< Chance per trigger, drawn from the trigger's random stream.
    Range count = Range::fixed(1); ///< Particles of the target emitter, per trigger.
    double maxPerSecond = 0;       ///< Most triggers per second that fire; 0: no limit.
    double inheritVelocity = 0;    ///< Share of the triggering particle's velocity its children get.
};

/// @brief The shape of a light source an effect carries.
enum class SourceShape { Disc, Segment, Box };

/// @brief A light of the effect: the flash of an explosion, the glow of a core.
/// @details It goes into the plane's emission like any other source (one shared transfer, no cascade of
/// its own). `alsoIn3D` is a hint to the game: the main renderer may light its geometry with a lamp at the
/// same place, colour and time; Aether does not create one.
struct LightDef {
    std::string id;
    SourceShape shape = SourceShape::Disc;
    WorldPoint offset{};
    WorldPoint to{};             ///< Segment: second end.
    double radius = .1;          ///< Disc radius, or half thickness of a segment.
    WorldPoint halfSize{.1, .1}; ///< Box.
    Rgb colour{1, 1, 1};
    Scalar intensity{1};            ///< Power: light a receiver 1 m away gets is intensity / (2 pi).
    Curve<float> overTime;          ///< Multiplier over [start, start + duration] (empty: 1).
    double start = 0, duration = 0; ///< 0 duration: as long as the instance plays.
    bool directional = false;
    double directionRad = 0;                ///< Mean direction of a directional light.
    double apertureRad = 3.141592653589793; ///< Full opening angle of a directional light.
    int followEmitter = -1; ///< Sits on that emitter's offset (and follows the instance) when set.
    bool opaque = false;    ///< Its surface blocks light arriving from elsewhere.
    bool alsoIn3D = false;
};

/// @brief A contribution of the effect to the shared medium.
enum class MediumKind {
    Puff,      ///< Adds `amount` of density once, spread over `radius`.
    Source,    ///< Adds `amount` per second over `radius` while active.
    Hollow,    ///< Removes a share `amount` (0 to 1) of the density once, over `radius`.
    Impulse,   ///< Pushes the medium outwards once: `amount` m/s at the centre, fading to the radius.
    Shockwave, ///< A ring that runs out at `speed` to `radius`, pushing with `amount` m/s, `width` wide.
    Wind,      ///< Pushes with `amount` m/s along `directionRad` within `radius` while active.
    Vortex     ///< Turns the medium around the centre with `amount` m/s at `radius`.
};
struct MediumEventDef {
    MediumKind kind = MediumKind::Puff;
    WorldPoint offset{};
    double at = 0;       ///< Seconds after the instance starts.
    double duration = 0; ///< Source, Wind, Vortex: how long; 0: while the instance plays.
    double radius = 1;
    Scalar amount{1};
    double speed = 20;       ///< Shockwave front, m/s.
    double width = .5;       ///< Shockwave front width, m.
    double directionRad = 0; ///< Wind.
    int followEmitter = -1;
};

/// @brief What an effect may cost, and what to give up first.
enum class Offscreen {
    Simulate, ///< Runs as if seen: what it leaves (smoke) must be right when it comes into view.
    Pause,    ///< Stops its clock while it lies outside the simulated area.
    Cull      ///< Ends when it lies outside the simulated area.
};
struct CostDef {
    int priority = 2;          ///< 0 essential (never thinned) .. 3 decorative (first to go).
    int maxParticles = 1000;   ///< Most particles of one instance alive at once.
    int maxDepth = 2;          ///< Most generations of events below the instance.
    int maxChildren = 512;     ///< Most particles and effects events may start per instance, in all.
    int maxEventsPerStep = 64; ///< Most triggers handled per fixed step per instance.
    double reachM = 4;         ///< How far from its origin it can matter: for culling and margins.
    Offscreen offscreen = Offscreen::Simulate;
    bool mayThin = true;
    bool mayStepFrames = true; ///< May drop flipbook interpolation at lower quality.
    double stopSeconds = 3;    ///< After a graceful stop, longest time before what is left is removed.
};

/// @brief One emitter: a stream of particles of one kind.
struct EmitterDef {
    std::string id;
    EmitterShape shape;
    Space space = Space::World;
    EmitterTiming timing;
    bool spawnedOnly = false; ///< Emits only when an event asks; its own timing is ignored.
    ParticleDef particle;
    RenderDef render;
    std::vector<EventDef> events;
};

/// @brief A loaded, validated effect. Immutable; shared by the library and the instances playing it.
struct EffectDefinition {
    std::string schema{effectSchema};
    std::string id; ///< Stable: instances, tools and other effects name it by this.
    std::string name;
    std::string origin;        ///< Optional note of where it came from ("ai:vscode", "michelson-morley").
    double obstacleRadius = 0; ///< Limit expanding sprites and pushes to open rays out to this many metres.
    std::vector<std::string> references; ///< Ids of other effects its events start.
    std::vector<Parameter> parameters;
    std::vector<TextureDef> textures;
    std::vector<EmitterDef> emitters;
    std::vector<LightDef> lights;
    std::vector<MediumEventDef> medium;
    CostDef cost;

    /// @return Index of the parameter, or -1.
    int parameterIndex(std::string_view parameterName) const;
    /// @return Index of the emitter, or -1.
    int emitterIndex(std::string_view emitterId) const;
    /// @return Seconds until every emitter, light and medium event has ended by itself; infinity when
    /// something loops or never ends (it then ends by a stop).
    double ownSeconds() const;
};

/// @return Whether `next` can replace `previous` in a playing instance without changing the layout of its
/// state: the same parameters, emitters, textures (and their grids), lights and medium events, in the same
/// order. Then only numbers changed, and the instance switches at the next frame. Otherwise instances that
/// play `previous` finish with it, and new ones take `next`.
bool sameLayout(const EffectDefinition& previous, const EffectDefinition& next);
} // namespace prkos::aether
