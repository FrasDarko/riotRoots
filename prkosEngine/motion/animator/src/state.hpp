// The animator's private state (the prototype's `ACT`) and the per-frame context its stages share.
#pragma once
#include "prkos/motion/animator/bipedAnimator.hpp"
#include "prkos/motion/animator/levelProbes.hpp"

#include <cmath>
#include <cstdint>

namespace prkos::animator::detail {

using Feet = std::array<math::Vec3, 2>; // ankles by side
using Joints = std::array<rig::JointParams, rig::maxBones>;

constexpr std::uint32_t bit(biped::Bone b) {
    return std::uint32_t{1} << static_cast<int>(b);
}
// the prototype's UPPER (spine, neck, head, both arms) and LEGS (both legs to the toes) lists
constexpr std::uint32_t upperBones =
    bit(biped::Spine1) | bit(biped::Spine2) | bit(biped::Spine3) | bit(biped::Neck) | bit(biped::Head) |
    bit(biped::ClavicleR) | bit(biped::UpperarmR) | bit(biped::ForearmR) | bit(biped::HandR) |
    bit(biped::ClavicleL) | bit(biped::UpperarmL) | bit(biped::ForearmL) | bit(biped::HandL);
constexpr std::uint32_t legBones = bit(biped::ThighR) | bit(biped::ShankR) | bit(biped::FootR) |
                                   bit(biped::ToesR) | bit(biped::ThighL) | bit(biped::ShankL) |
                                   bit(biped::FootL) | bit(biped::ToesL);
constexpr std::uint32_t pelvisBone = bit(biped::Pelvis);

struct StopAbsorb { // a stop's absorption (`brake`)
    double t = 0;
    double v = 0;
    std::optional<biped::Absorption> k{};
};
struct LandAbsorb { // a landing's absorption (`absorb`)
    double t = 0;
    biped::Landing L{};
    std::optional<biped::Absorption> k{};
};
struct Carry { // the pelvis the last generator left, fading out (`carry`)
    double dy = 0;
    double back = 0;
    double t = 0;
    std::optional<double> T{};
};
struct PaceChange {
    double runFrom = 0;
    double seconds = 0;
    double support = 0;
};
enum class Handover { None, Yes, Up };
struct Live { // the idle going on beside the walk (`live`)
    biped::IdleState idle{};
    Feet anchors{};
};
struct UpperBlend { // `ubBlend`
    biped::Pose from{};
    double t = 0;
    std::uint32_t ids = 0;
    Move mode = Move::Idle;
    double T = 0;
    bool feet = false;
    std::optional<Live> live{};
    bool leadSet = false;
    std::array<double, rig::maxBones> lead{};
    std::optional<biped::Solved> fromSolved{};
};
struct GripAim { // `gripAim`
    double k = 0;
    rig::JointParams hand{};
    rig::JointParams forearm{};
};
struct GripFree { // `gripFree`
    biped::WristAngles kept{};
    biped::WristAngles smoothed{};
    bool hasSmoothed = false;
};
struct SpinCarry { // `spinC`
    double d = 0;
    double t = 0;
    double T = 0;
};
struct TrailPoint { // `TRAIL`: the barrel's start and tip
    double t = 0;
    math::Vec3 a{};
    math::Vec3 b{};
    bool on = false;
};

struct State {
    biped::Tuning tuning; // the caller's, with the crouch depth of this body
    double simT = 0;
    double yaw = 0;
    double yawV = 0;
    double yawTarget = 0; // the yaw the facing asks for: 0 or -180
    Move mode = Move::Idle;
    std::optional<Move> prevMode{};
    int climbSide = 0;
    int slideSide = 0;
    std::optional<double> lastBoxX{};
    double exertion = 0;
    double vRecent = 0;
    bool walking = false;
    std::optional<PaceChange> pace{};
    std::optional<StopAbsorb> brake{};
    std::optional<LandAbsorb> absorb{};
    double crouchK = 0;
    double crouchV = 0;
    double offT = 0;
    std::optional<int> wallJumps{};
    int jumps = 0;
    double vyAir = 0;
    bool rollChain = false;
    std::optional<Feet> anchors{};
    std::array<std::optional<biped::IdleSettle>, 2> settle{};
    Handover handover = Handover::None;
    std::optional<double> handoverT{};
    struct Stood { // where, which way and how her feet were found to stand as they are to (`stepIntoStand`)
        double x = 0, y = 0, yaw = 0, right = 0, left = 0;
        bool operator==(const Stood&) const = default;
    };
    std::optional<Stood> stood{};
    std::optional<Carry> carry{};
    std::optional<UpperBlend> ubBlend{};
    std::optional<biped::Pose> lastPose{};
    double lastX = 0;
    double lastY = 0;
    math::Vec2 slip{}; // what is left of a jump of the pelvis the sanity check took out (`keepWithBox`)
    std::optional<biped::SlopeFrameBefore> prev2{};
    std::optional<Feet> lastFeet{};
    double gripK = 0;
    std::optional<GripAim> gripAim{};
    std::optional<GripFree> gripFree{};
    std::array<double, 2> curl{1, 1};
    double lead = 0;
    std::array<double, rig::maxBones> leadAdd{};
    std::optional<SpinCarry> spinC{};
    SeenCues seen{};                       // the body's cues it has followed
    std::optional<double> climbPhaseNow{}; // `rcphi` set by a climb's start for this frame
    std::optional<math::Vec3> copPrev{};
    double copV = 0;
    double lookK = 0;
    biped::LookState lookSt{};
    biped::IdleState idle{};
    biped::GaitState gait{};
    biped::AirState air{};
    biped::RollState roll{};
    biped::WallState wall{};
    biped::SlopeState climb{};
    biped::SlideState slide{};
    biped::CartwheelState cart{};
    biped::StyleState style{};
    biped::SwingState swing{};
    std::array<TrailPoint, 2> trail{};
    int trailCount = 0;
    int batIndex = -1;

    explicit State(const Tunings& t) : tuning(t.motion), swing(t.swing) {}
};

struct Context {
    const Input& in;
    const platformer::Body& p;
    const platformer::Params& PL;
    const biped::Body& body;
    const Tunings& tn;
    State& S;
    Frame& out;
    const Joints& stand;
    double x = 0, y = 0, vx = 0, vy = 0, dt = 0, sp = 0;
    double dirF = 1;
    double unit = 0.25; // rig.S
    SurfaceProbe groundAt;
    SurfaceProbe surface40;
    SurfaceProbe surfaceRoll;
    SmoothProbe smooth;
    biped::SolveOptions opts;
    biped::GaitInput gin;
    std::optional<biped::Absorption> brake{};
    bool fromClimb = false;
    bool climbs = false; // she is posed as climbing (`climbs`)

    Context(const Input& input, const biped::Body& rigBody, const Tunings& tunings, State& state,
            Frame& frame, const Joints& standing)
        : in(input), p(input.body), PL(input.model.params), body(rigBody), tn(tunings), S(state), out(frame),
          stand(standing), groundAt{input.solid, 16, 24}, surface40{input.solid, 40, 40},
          surfaceRoll{input.solid, 16, 160}, smooth{input.solid, input.solidCellsPerUnit, 60, 60} {}

    const biped::Tuning& tu() const {
        return S.tuning;
    }
};

// handOvers.cpp
void handOvers(Context& c);
// generators.cpp
biped::Pose generate(Context& c);
// footing.cpp
// The ground's heights either way of her, a unit apart, as far as it goes on.
class GroundRow {
public:
    enum class Kind { Flat, Steps, Slope }; // Steps: level but for what one steps up or down
    explicit GroundRow(const Context& c);
    std::optional<double> at(double x) const;
    Kind kind(double highestStep) const;

private:
    static constexpr int reach = 20;
    double x_;
    std::array<double, 2 * reach + 1> y_{};
    int first_ = 0, last_ = -1;
};
// Whether she is posed as climbing: the body climbs, and it is no stair and she does not stand there.
bool climbs(Context& c);
// The ankles where she stands at ease, each foot whole on its ground, and where she lands on the feet she is
// drawn on.
Feet standingFeet(Context& c);
Feet landingFeet(Context& c, const biped::Solved& drawn);
// Feet that a landing or a stop has left elsewhere step to where she stands at ease, one after the other.
void stepIntoStand(Context& c);

// sanity.cpp
// The generator's pose if its pelvis is where a body in this box can have it, else one by generators started
// afresh from the body's state.
biped::Pose saneOrAfresh(Context& c, const biped::Pose& pose);
// A jump of the pelvis the box did not make, taken out of the pose and let back in over a few frames.
void keepWithBox(Context& c, biped::Pose& pose);
// layers.cpp
void layers(Context& c, biped::Pose& pose);
biped::Pose overlays(Context& c, const biped::Pose& styled);

// shared helpers (bipedAnimator.cpp)
std::optional<biped::Absorption> sumBrake(const State& s);
std::optional<biped::Absorption> withCarry(const State& s, const std::optional<biped::Absorption>& b);
// World-space target for the ledge arm, before and after the layers turn the shoulders.
math::Vec3 ledgeWrist(const Context& c, math::Vec3 shoulder);
Feet tplFeet(Context& c);
Feet landedFeet(Context& c);
std::optional<Carry> carryOf(Context& c, const biped::Pose& p0, bool up);
double residualSpin(const biped::Pose& pose);
std::optional<double> ground(Context& c, double x);
biped::Landing exitLanding(double drop, double back, double lean, double recoverySeconds);
platformer::WalkCycle walkCycleOf(const Context& c, double metresPerSecond);
rig::JointParams paramOf(const biped::Body& body, const biped::Pose& pose, int bone);

} // namespace prkos::animator::detail
