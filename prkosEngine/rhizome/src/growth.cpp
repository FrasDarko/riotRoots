#include "prkos/rhizome/growth.hpp"
#include "gate.hpp"
#include "prkos/rhizome/sense.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <ranges>
#include <utility>

namespace prkos::rhizome {
namespace {
constexpr double pi = std::numbers::pi;
/// So many choices in a row without getting on, and it stops.
constexpr int mostIdle = 8;
/// So many choices without getting nearer to the goal, and it wanders no more; so many, however short, and
/// it counts as standing still.
constexpr int calmAfter = 6, standsAfter = 120;
/// So much nearer to the goal is headway, and so much growth without any calls for a Recovery, in heights.
/// Round a rib it is at least so many turns of the screw.
constexpr double headwayH = .02, patienceH = .8, patienceTurns = 1.25;
/// How much of what else pulls is left with Recovery::Calmer.
constexpr double calmerShare = .3;
/// Where it was is remembered so far apart, counts once it lies so far back, and puts it off within this
/// reach, all in heights, by up to this much of a score.
constexpr double footprintH = .08, behindH = .4, footprintReachH = .08, againWeight = .3;
/// The same for its company; what lies this near its origin does not count: they grew out of one place.
constexpr double companyReachH = .15, originH = .16;
/// Growing freely along its own line, this near, it turns away harder, and after so much of it stops, in
/// heights.
constexpr double troddenReachH = .05, troddenH = .8;
/// The course it wanders about follows where it really went over this length, in heights.
constexpr double courseH = 1.5;
/// It keeps this far from an edge it follows, in heights, and turns towards it by up to this much.
constexpr double besideH = .05, towardsRad = 60 * pi / 180;
/// A sharper turn where nothing else leads on, by steps up to the most.
constexpr double tightStep = 20 * pi / 180;
constexpr int tightSteps = 7;
/// With a goal, nothing pulls from further round than this.
constexpr double behindRad = 100 * pi / 180;
/// This near the goal it may turn as sharply as it has to, in heights.
constexpr double homeH = .5;
/// So near a place beside a corner is at it, metres.
constexpr double atGateM = .02;
/// This much short of GrowthRules::longestH is there, metres: too little for a move.
constexpr double enoughM = 1e-5;
/// So many tries to hit it with the last move.
constexpr int homeTries = 4;
/// What Preferences add to a score: by how much better it shows where a way leads, by how full it is there,
/// and for heading towards an exit that leads to something better. That lies within this reach, in heights: a
/// little more than a room is deep, so that the wall behind is near by from its front edge. Over the last
/// quarter of it the pull fades.
constexpr double worthWeight = .25, fullWeight = .30, exitWeight = .10, exitReachH = 2.5, exitFades = .25;
/// What it is like ahead is looked up so many cells on, and where the turn a candidate begins would lead if
/// it went on, up to so much: one move alone hardly leaves the cell all of them set out from.
constexpr double cellsAhead = 2, mostBentRad = 70 * pi / 180;
/// The most passages that are remembered, and the last of them that Explorer looks back at.
constexpr std::size_t passagesKept = 64, visitsKept = 8;

std::size_t slot(Factor f) {
    return std::size_t(f);
}
double angleOf(Vec3 d, Vec3 ahead, Vec3 left) {
    return std::atan2(math::dot(d, left), math::dot(d, ahead));
}
Vec3 turned(Vec3 ahead, Vec3 left, double by) {
    return ahead * std::cos(by) + left * std::sin(by);
}
/// Smooth noise over a line, -1 to 1: values at whole numbers, eased between them.
double noise(std::uint64_t seed, double x) {
    const auto value = [&](std::int64_t k) {
        auto z = seed + std::uint64_t(k) * 0x9e3779b97f4a7c15ull;
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
        z ^= z >> 31;
        return double(z >> 11) * (2. / double(1ull << 53)) - 1;
    };
    const double k = std::floor(x), t = x - k;
    const double s = t * t * t * (t * (t * 6 - 15) + 10);
    return std::lerp(value(std::int64_t(k)), value(std::int64_t(k) + 1), s);
}
bool runsBetween(const Contact& c, Instance a, std::uint32_t borderA, Instance b, std::uint32_t borderB) {
    return (c.a == a && c.b == b && c.borderA == borderA && c.borderB == borderB) ||
           (c.a == b && c.b == a && c.borderA == borderB && c.borderB == borderA);
}
/// A place of the same patch some way ahead.
struct Ahead {
    Evaluation here{};
    bool found{}; ///< Off: the patch does not go that far that way, or has no straight way there.
};
Ahead aheadOf(const Shape& shape, const SurfaceRef& from, const Evaluation& here, Vec3 way, double lengthM) {
    const auto& patch = shape.patches[from.patch];
    if (patch.kind == PatchKind::Mesh) {
        return {};
    }
    const double uu = math::dot(here.du, here.du), uv = math::dot(here.du, here.dv),
                 vv = math::dot(here.dv, here.dv), det = uu * vv - uv * uv;
    if (!(det > 1e-18)) {
        return {};
    }
    const double u = math::dot(way, here.du) * lengthM, v = math::dot(way, here.dv) * lengthM;
    const Vec2 to = from.uv + Vec2{(u * vv - v * uv) / det, (v * uu - u * uv) / det};
    if (patch.kind == PatchKind::Sweep) {
        const auto& sweep = shape.sweeps[patch.data];
        if ((!sweep.ring && (to.x < 0 || to.x > sweep.steps())) ||
            (!sweep.tube && (to.y < 0 || to.y > sweep.lanes()))) {
            return {};
        }
    }
    if (!clearWay(shape, from.patch, from.uv, to)) {
        return {};
    }
    const auto there = evaluate(shape, from.patch, 0, to);
    return {there, there.valid};
}
} // namespace

std::string_view nameOf(GrowthState state) {
    constexpr std::array<std::string_view, growthStateCount> names{
        "empty",   "growing",   "paused",           "blocked",         "no route",
        "reached", "suspended", "capacity reached", "invalid surface", "dormant"};
    return names[std::size_t(state)];
}
std::string_view nameOf(Cause cause) {
    constexpr std::array<std::string_view, 11> names{
        "none",       "no way on", "no headway", "no route",       "no room left",       "long enough",
        "owner gone", "parted",    "built anew", "broken surface", "deeper than allowed"};
    return names[std::size_t(cause)];
}
std::string_view nameOf(Recovery recovery) {
    constexpr std::array<std::string_view, mostAttempts + 1> names{"none", "calmer", "straight for the goal",
                                                                   "another way"};
    return names[std::size_t(recovery)];
}
std::string_view nameOf(Factor factor) {
    constexpr std::array<std::string_view, factorCount> names{"ahead", "axis", "edge",   "climb",
                                                              "wrap",  "goal", "organic"};
    return names[std::size_t(factor)];
}
std::string_view nameOf(Choice choice) {
    constexpr std::array<std::string_view, 5> names{"fan", "tight turn", "along the border", "home", "none"};
    return names[std::size_t(choice)];
}

Growth::Growth(std::size_t points, std::shared_ptr<Workspace> workspace)
    : trail_(points), work_(workspace ? std::move(workspace) : makeWorkspace()) {
    passages_.reserve(passagesKept);
    seams_.reserve(64);
    setRules({});
}
std::shared_ptr<Growth::Workspace> Growth::makeWorkspace() {
    auto made = std::make_shared<Workspace>();
    made->buffer.reserve(Trace::capacity);
    return made;
}

void Growth::setRules(const GrowthRules& rules) {
    rules_ = rules;
    rules_.candidates = std::clamp(rules.candidates | 1, 3, mostCandidates);
    const double most = rules_.turnDegPerH * rules_.decideH * pi / 180;
    for (int k = 0; k < rules_.candidates; ++k) {
        fan_[std::size_t(k)] = most * (2. * k / (rules_.candidates - 1) - 1);
    }
    winner_ = -1;
}

void Growth::setPreferences(const Preferences& preferences, std::shared_ptr<Habitat> habitat) {
    const double before = habitat_ ? taste_.wallAffinity : 0;
    habitat_ = std::move(habitat);
    taste_ = habitat_ ? preferences.clamped() : Preferences{};
    reroute_ |= aimed_ && taste_.wallAffinity != before;
    winner_ = -1;
}

void Growth::halt(GrowthState state, Cause cause) {
    state_ = state;
    cause_ = cause;
    if (state != GrowthState::Paused) {
        owedM_ = 0;
        waitingS_ = 0;
        lastM_ = lengthM_;
    }
}
void Growth::go() {
    state_ = GrowthState::Growing;
    cause_ = Cause::None;
    untilM_ = 0;
    idle_ = stale_ = 0;
    winner_ = -1;
}

bool Growth::plant(const Surfaces& surfaces, const SurfaceRef& at, Vec3 tangent, double straightM) {
    clear();
    const auto here = evaluate(surfaces, at);
    if (!here.valid) {
        halt(GrowthState::InvalidSurface, Cause::Broken);
        return false;
    }
    tangent = tangent - here.normal * math::dot(tangent, here.normal);
    if (!(math::length(tangent) > 1e-6)) {
        const double u = math::length(here.du);
        tangent = u > 1e-9 ? here.du : here.dv;
        tangent = tangent - here.normal * math::dot(tangent, here.normal);
    }
    tip_ = at;
    tangent_ = math::normalized(tangent);
    seen_ = surfaces.revision();
    seenTopology_ = surfaces.topology();
    const TrailPoint first{Point3::of(here.at), Point3::of(here.normal), 0, at.patch};
    trail_.append(at.instance, {&first, 1}, false);
    origin_ = here.at;
    go();
    untilM_ = straightM;
    if (aimed_) {
        search(surfaces);
    }
    return true;
}

void Growth::clear() {
    halt(GrowthState::Empty, Cause::None);
    before_ = GrowthState::Growing;
    closed_ = Closed::Open;
    tip_ = {};
    tangent_ = {};
    lengthM_ = lastM_ = untilM_ = bend_ = headwayAtM_ = troddenM_ = 0;
    stride_ = {};
    gate_ = gatePatch_ = none;
    trouble_ = {};
    recovery_ = Recovery::None;
    footprint_ = 0;
    trail_.clear();
    decision_ = {};
    cost_ = {};
    passages_.clear();
    seams_.clear();
    winner_ = -1;
}
void Growth::pause() {
    if (state_ == GrowthState::Growing) {
        state_ = GrowthState::Paused;
    }
}
void Growth::resume() {
    if (state_ == GrowthState::Paused) {
        state_ = GrowthState::Growing;
    }
}
void Growth::turn(const Surfaces& surfaces, Vec3 tangent) {
    const auto here = evaluate(surfaces, tip_);
    tangent = tangent - here.normal * math::dot(tangent, here.normal);
    if (!here.valid || !(math::length(tangent) > 1e-6)) {
        return;
    }
    tangent_ = math::normalized(tangent);
    bend_ = troddenM_ = 0;
    if (state_ == GrowthState::Blocked || state_ == GrowthState::Dormant) {
        go();
        afresh();
    }
    untilM_ = 0;
    winner_ = -1;
}

void Growth::setGoal(const Surfaces& surfaces, const SurfaceRef& goal) {
    goal_ = goal;
    aimed_ = true;
    if (state_ != GrowthState::Empty) {
        const bool paused = state_ == GrowthState::Paused;
        if (state_ == GrowthState::Blocked || state_ == GrowthState::Dormant ||
            state_ == GrowthState::NoRoute || state_ == GrowthState::Reached ||
            state_ == GrowthState::Growing || paused) {
            go();
            search(surfaces);
            if (paused && state_ == GrowthState::Growing) {
                state_ = GrowthState::Paused;
            }
        }
    }
}
void Growth::clearGoal() {
    aimed_ = false;
    goal_ = {};
    route_.clear();
    gate_ = none;
    recovery_ = Recovery::None;
    if (state_ == GrowthState::Blocked || state_ == GrowthState::Dormant || state_ == GrowthState::NoRoute ||
        state_ == GrowthState::Reached) {
        go();
    }
}

void Growth::afresh() {
    trouble_ = {};
    recovery_ = Recovery::None;
    bestM_ = awayM_;
    headwayAtM_ = lengthM_;
    patienceM_ = patienceH * rules_.heightM;
    stale_ = 0;
    footprint_ = 0; // back along its line is a way like any other now
}
void Growth::findRoute(const Surfaces& surfaces, std::span<const Route::Stop> without) {
    ++cost_.searches;
    const auto* appeal = habitat_ && taste_.wallAffinity > 0 ? &habitat_->appeal : nullptr;
    if (appeal) {
        for (const auto instance : surfaces.instances()) {
            habitat_->appeal.ready(surfaces, instance);
        }
    }
    route_.find(surfaces, goal_, without, appeal, taste_.wallAffinity);
    gate_ = none;
    reroute_ = false;
}
void Growth::search(const Surfaces& surfaces) {
    findRoute(surfaces);
    untilM_ = 0;
    winner_ = -1;
    const auto step = route_.from(surfaces, tip_);
    awayM_ = step.costM;
    afresh();
    if (!step.reachable) {
        halt(GrowthState::NoRoute, Cause::NoRoute);
    }
}

bool Growth::recover(const Surfaces& surfaces, std::uint32_t gate) {
    if (recovery_ == Recovery::Elsewhere) {
        return false;
    }
    recovery_ = Recovery(int(recovery_) + 1);
    stale_ = 0;
    headwayAtM_ = lengthM_;
    return recovery_ != Recovery::Elsewhere || findOther(surfaces, gate);
}
bool Growth::findOther(const Surfaces& surfaces, std::uint32_t gate) {
    recovery_ = Recovery::Elsewhere;
    if (gate == none) { // nothing lies between it and the goal: there is no other way
        return false;
    }
    trouble_ = {tip_.instance, gate, surfaces.shape(tip_.instance).gates[gate].at.wide()};
    findRoute(surfaces, {&trouble_, 1});
    const auto other = route_.from(surfaces, tip_);
    bestM_ = other.costM; // that way is longer: what counts now is getting on along it
    return other.reachable;
}
void Growth::giveUp(const Surfaces& surfaces, GrowthState state, Cause cause) {
    if (trouble_.gate != none) { // the way it had: watch() asks whether that has become another
        findRoute(surfaces);
    }
    const auto step = route_.from(surfaces, tip_);
    awayM_ = step.costM;
    decision_.distanceM = step.distanceM;
    halt(state, cause);
}

/// @return How far it is from one place to another over the edge from `a` to `b`, straight on either side.
static double lengthOver(Vec3 a, Vec3 b, Vec3 from, Vec3 to) {
    const double whole = math::length(b - a);
    const auto way = (b - a) * (1 / std::max(whole, 1e-12));
    const double s = math::dot(from - a, way), t = math::dot(to - a, way);
    const double off = math::length(from - a - way * s), beyond = math::length(to - a - way * t);
    const auto over = a + way * std::clamp(s + (t - s) * off / std::max(off + beyond, 1e-12), 0., whole);
    return math::length(over - from) + math::length(to - over);
}
bool Growth::arrived(const Surfaces& surfaces) const {
    if (!aimed_ || !(goal_.instance == tip_.instance) || !surfaces.valid(tip_.instance)) {
        return false;
    }
    const auto& shape = surfaces.shape(tip_.instance);
    const double there = rules_.goalH * rules_.heightM;
    if (goal_.patch == tip_.patch) {
        return lengthBetween(shape, tip_.patch, tip_.cursor, tip_.uv, goal_.cursor, goal_.uv) <= there &&
               clearWay(shape, tip_.patch, tip_.uv, goal_.uv);
    }
    // A goal by an edge is as well reached from the other side of it, over that edge.
    const auto at = evaluate(shape, tip_.patch, tip_.cursor, tip_.uv),
               goal = evaluate(shape, goal_.patch, goal_.cursor, goal_.uv);
    const auto& patch = shape.patches[tip_.patch];
    return goal.valid && math::length(goal.at - at.at) <= there &&
           std::ranges::any_of(std::span(shape.borders).subspan(patch.border, patch.borders),
                               [&](const Border& b) {
                                   return b.twin != none && shape.borders[b.twin].patch == goal_.patch &&
                                          lengthOver(cornerOf(shape, b, false), cornerOf(shape, b, true),
                                                     at.at, goal.at) <= there;
                               });
}

/// Looks at what changed in the world since the last tick. @return Whether it can grow.
bool Growth::watch(const Surfaces& surfaces) {
    if (surfaces.revision() == seen_) {
        return state_ == GrowthState::Growing;
    }
    seen_ = surfaces.revision();
    const bool other = std::exchange(seenTopology_, surfaces.topology()) != surfaces.topology();
    winner_ = -1;
    const auto wait = [&](Cause cause) {
        if (state_ != GrowthState::Suspended) {
            before_ = state_;
        }
        halt(GrowthState::Suspended, cause);
        return false;
    };
    if (cause_ == Cause::Regenerated) {
        return false; // only rehome() or a new planting helps
    }
    for (const auto& page : trail_.pages()) {
        if (!surfaces.valid(page.owner)) {
            return wait(Cause::OwnerGone);
        }
    }
    for (const auto& seam : seams_) {
        if (std::ranges::none_of(surfaces.contacts(), [&](const Contact& c) {
                return c.touching && runsBetween(c, seam.a, seam.borderA, seam.b, seam.borderB);
            })) {
            return wait(Cause::Parted);
        }
    }
    if (state_ == GrowthState::Suspended) {
        state_ = before_;
        cause_ = Cause::None;
        untilM_ = 0;
    }
    if (aimed_ && route_.topology() != surfaces.topology() &&
        (state_ == GrowthState::Growing || state_ == GrowthState::NoRoute || state_ == GrowthState::Blocked ||
         state_ == GrowthState::Dormant)) {
        // What changed elsewhere and leaves its way as it was is no new chance.
        const bool asleep = state_ == GrowthState::Dormant;
        const auto tried = recovery_;
        const double before = awayM_, since = headwayAtM_;
        go();
        search(surfaces);
        if (asleep && state_ == GrowthState::Growing &&
            std::abs(awayM_ - before) <= headwayH * rules_.heightM) {
            recovery_ = tried;
            headwayAtM_ = since;
            halt(GrowthState::Dormant, Cause::NoHeadway);
        }
    } else if (state_ == GrowthState::Blocked && other) {
        go(); // whatever closed its way may be gone
    }
    return state_ == GrowthState::Growing;
}

bool Growth::begin(const Surfaces& surfaces) {
    stride_ = {};
    if (state_ == GrowthState::Empty || state_ == GrowthState::Paused || !watch(surfaces)) {
        return false;
    }
    ++cost_.ticks;
    lastM_ = lengthM_;
    owedM_ += rules_.rateH * rules_.heightM * rules_.tickS;
    return true;
}
void Growth::end(const Surfaces& surfaces) {
    if (state_ == GrowthState::Growing && aimed_ && tip_.patch == gatePatch_) {
        route_.prepare(surfaces, tip_, gate_, 150);
    }
    if (state_ == GrowthState::Growing && owedM_ > 1e-7) {
        ++cost_.unpaid;
    }
}
void Growth::tick(const Surfaces& surfaces) {
    if (begin(surfaces)) {
        spend(surfaces, rules_.substeps);
        end(surfaces);
    }
}
int Growth::update(const Surfaces& surfaces, double seconds) {
    if (state_ == GrowthState::Empty || state_ == GrowthState::Paused) {
        return 0;
    }
    waitingS_ += seconds;
    int ticks = 0;
    // A hair of slack: ten times a tenth of a second is a second.
    while (waitingS_ >= rules_.tickS * (1 - 1e-6)) {
        waitingS_ = std::max(0., waitingS_ - rules_.tickS);
        tick(surfaces);
        ++ticks;
    }
    return ticks;
}
void Growth::step(const Surfaces& surfaces) {
    const bool paused = state_ == GrowthState::Paused;
    resume();
    tick(surfaces);
    if (paused) {
        pause();
    }
}
void Growth::stepToDecision(const Surfaces& surfaces) {
    const bool paused = state_ == GrowthState::Paused;
    resume();
    if (watch(surfaces)) {
        lastM_ = lengthM_;
        const double owed = owedM_;
        const auto number = decision_.number;
        for (int k = 0; k < rules_.substeps && state_ == GrowthState::Growing; ++k) {
            owedM_ = untilM_ > 1e-9 ? untilM_ : rules_.heightM; // as far as its next choice leads
            if (untilM_ <= 1e-9 && decision_.number != number) {
                break;
            }
            spend(surfaces, 1);
        }
        if (state_ == GrowthState::Growing) {
            owedM_ = owed;
        }
    }
    if (paused) {
        pause();
    }
}
double Growth::payOff(const Surfaces& surfaces) {
    if (watch(surfaces)) {
        spend(surfaces, rules_.substeps);
    }
    return owedM_;
}

void Growth::spend(const Surfaces& surfaces, int moves) {
    for (int k = 0; k < moves && move(surfaces); ++k) {
    }
}
bool Growth::move(const Surfaces& surfaces, Company company) {
    stride_ = {tip_, tangent_, lengthM_, lengthM_, false};
    if (!(owedM_ > 1e-7) || state_ != GrowthState::Growing) {
        return false;
    }
    const double leftM = rules_.longestH > 0 ? rules_.longestH * rules_.heightM - lengthM_ : 1e30;
    if (leftM <= enoughM) {
        halt(GrowthState::CapacityReached, Cause::LongEnough);
        return false;
    }
    if (untilM_ <= 1e-9 && !decide(surfaces, company)) {
        return false;
    }
    const double ds = std::min({owedM_, untilM_, leftM});
    // The trial that won is the move itself when all of it is owed and nothing changed since.
    const Trace* way = nullptr;
    if (winner_ >= 0 && winnerSeen_ == surfaces.revision() && ds >= winnerM_ - 1e-9) {
        way = &work_->trial[std::size_t(winner_)];
    } else {
        auto& own = work_->trial[2];
        trace(surfaces, tip_, tangent_, ds, WalkLimits::forHeight(rules_.heightM), own);
        cost_.pieces += own.count;
        way = &own;
    }
    winner_ = -1;
    ++cost_.moves;
    stride_.tangent = tangent_;
    stride_.crosses = way->crossings > 0;
    const bool goesOn = accept(surfaces, *way);
    stride_.toM = lengthM_;
    if (goesOn && lengthM_ - stride_.fromM >= leftM - enoughM) {
        halt(GrowthState::CapacityReached, Cause::LongEnough);
        return false;
    }
    return goesOn && owedM_ > 1e-7;
}

bool Growth::accept(const Surfaces& surfaces, const Trace& move) {
    if (move.end == TraceEnd::Invalid && move.lengthM < 1e-6) {
        halt(GrowthState::InvalidSurface, Cause::Broken);
        closed_ = move.closed;
        return false;
    }
    if (!trail_.fits(move.count + std::size_t(move.crossings))) {
        halt(GrowthState::CapacityReached, Cause::NoRoom);
        return false;
    }
    // The line, owner by owner.
    auto& buffer = work_->buffer;
    const auto line = move.line();
    for (std::size_t first = 0; first < line.size();) {
        auto end = first;
        buffer.clear();
        while (end < line.size() && line[end].instance == line[first].instance) {
            const auto& p = line[end++];
            buffer.push_back({Point3::of(p.at), Point3::of(p.normal), float(lengthM_ + p.lengthM), p.patch});
        }
        const bool flat =
            surfaces.shape(line[first].instance).patches[line[first].patch].kind == PatchKind::Plane;
        trail_.append(line[first].instance, buffer, flat && line.size() == 2);
        first = end;
    }
    if (habitat_ && habitat_->counting) {
        for (std::size_t k = 1; k < line.size(); ++k) { // a piece lies on the patch its first point is on
            const auto &a = line[k - 1], &b = line[k];
            if (a.instance == b.instance) {
                habitat_->cells.add(a.instance, surfaces.shape(a.instance).patches[a.patch].region, a.at,
                                    b.at, a.normal + b.normal, b.lengthM - a.lengthM);
            }
        }
    }
    // What it went over.
    auto from = tip_.instance;
    for (int k = 0; k < std::min(move.crossings, Trace::crossingsKept); ++k) {
        const auto border = move.borders[std::size_t(k)];
        const auto& shape = surfaces.shape(from);
        Passage passage{lengthM_ + move.lengthM, from, shape.borders[border].patch, none,
                        move.portals[std::size_t(k)]};
        if (passage.portal >= 0) {
            passage.to = shape.borders[shape.borders[border].twin].patch;
        } else {
            for (const auto& c : surfaces.contacts()) {
                const bool ours = c.a == from && c.borderA == border,
                           theirs = c.b == from && c.borderB == border;
                if (c.touching && (ours || theirs)) {
                    const auto next = ours ? c.b : c.a;
                    const auto over = ours ? c.borderB : c.borderA;
                    passage.instance = next;
                    passage.to = surfaces.shape(next).borders[over].patch;
                    if (std::ranges::none_of(seams_, [&](const Seam& s) {
                            return (s.a == from && s.borderA == border && s.b == next) ||
                                   (s.b == from && s.borderB == border && s.a == next);
                        })) {
                        seams_.push_back({from, next, border, over});
                    }
                    from = next;
                    break;
                }
            }
        }
        if (passages_.size() == passagesKept) {
            passages_.erase(passages_.begin());
        }
        passages_.push_back(passage);
        ++cost_.passages;
    }
    tip_ = move.at;
    tangent_ = move.tangent;
    lengthM_ += move.lengthM;
    remember(move);
    owedM_ = std::max(0., owedM_ - move.lengthM);
    untilM_ = std::max(0., untilM_ - move.lengthM);
    bend_ *= std::exp(-move.lengthM / (courseH * rules_.heightM));
    idle_ = move.lengthM > 1e-5 ? 0 : idle_ + 1;
    if (move.end == TraceEnd::Boundary || move.end == TraceEnd::Invalid || move.lengthM < 1e-6) {
        closed_ = move.closed;
        untilM_ = 0; // it chooses again right here
    }
    if (arrived(surfaces)) {
        halt(GrowthState::Reached, Cause::None);
        return false;
    }
    if (idle_ >= mostIdle) {
        halt(GrowthState::Blocked, Cause::NoHeadway);
        return false;
    }
    return true;
}

double Growth::wandering() const {
    const double h = lengthM_ / rules_.heightM;
    const double wide = rules_.wideH > 0 ? noise(rules_.seed, h / rules_.wideH) : 0,
                 fine = rules_.fineH > 0 ? noise(rules_.seed ^ 0x5bd1e995u, h / rules_.fineH) : 0;
    return (wide * rules_.wideTurnDeg + fine * rules_.fineTurnDeg) * pi / 180;
}
/// How often it lately went through what a trial goes through.
double Growth::visits(const Trace& move) const {
    if (move.crossings == 0) {
        return 0;
    }
    double count = 0;
    const auto n = std::min(passages_.size(), visitsKept);
    for (const auto& passage : passages_ | std::views::drop(std::ptrdiff_t(passages_.size() - n))) {
        count +=
            passage.portal >= 0 && passage.portal == move.portals[0] && passage.instance == tip_.instance;
    }
    return count;
}
void Growth::remember(const Trace& move) {
    const auto n = footprints_.size();
    if (move.count == 0 || (footprint_ > 0 && lengthM_ - footprints_[(footprint_ - 1) % n].alongM <
                                                  footprintH * rules_.heightM)) {
        return;
    }
    const auto& last = move.points[move.count - 1];
    footprints_[footprint_++ % n] = {tip_.instance, Point3::of(last.at), Point3::of(last.normal),
                                     Point3::of(tangent_), float(lengthM_)};
}
double Growth::along(const Footprint& was, Vec3 to, Vec3 direction, Vec3 normal, double withinM) {
    const auto apart = was.at.wide() - to;
    const double off = math::dot(apart, apart);
    return off < withinM * withinM && math::dot(was.normal.wide(), normal) > .3
               ? (1 - std::sqrt(off) / withinM) * std::abs(math::dot(was.tangent.wide(), direction))
               : 0;
}
double Growth::again(Vec3 to, Vec3 direction, Vec3 normal, double withinM) const {
    const auto n = footprints_.size();
    const double before = lengthM_ - behindH * rules_.heightM;
    double most = 0;
    for (std::size_t k = footprint_ > n ? footprint_ - n : 0; k < footprint_; ++k) {
        const auto& was = footprints_[k % n];
        if (was.alongM > before) {
            break;
        }
        if (was.instance == tip_.instance) {
            most = std::max(most, along(was, to, direction, normal, withinM));
        }
    }
    return most;
}
void Growth::meet(Company company, Vec3 at, double withinM) {
    auto& near = work_->near;
    auto& count = work_->nears;
    count = 0;
    const double around = trail_.pages().front().owner == tip_.instance ? originH * rules_.heightM : 0;
    for (const auto* other : company) {
        if (other == this) {
            continue;
        }
        const auto n = other->footprints_.size();
        // All of them lie within their length from where the other is now.
        if (other->tip_.instance == tip_.instance && other->trail_.pages().size() == 1) {
            const double reach =
                withinM + std::min(other->lengthM_, double(n) * 2 * footprintH * rules_.heightM);
            const auto far = other->trail_.points().back().at.wide() - at;
            if (math::dot(far, far) > reach * reach) {
                continue;
            }
        }
        for (std::size_t k = other->footprint_ > n ? other->footprint_ - n : 0;
             k < other->footprint_ && count < near.size(); ++k) {
            const auto& was = other->footprints_[k % n];
            const auto apart = was.at.wide() - at, home = was.at.wide() - origin_;
            if (was.instance == tip_.instance && math::dot(apart, apart) < withinM * withinM &&
                math::dot(home, home) > around * around) {
                near[count++] = was;
            }
        }
    }
}
double Growth::crowding(Company company, Instance instance, Vec3 to, Vec3 direction, Vec3 normal, Vec3 origin,
                        double withinH) const {
    const double within = withinH * rules_.heightM, around = originH * rules_.heightM;
    double most = 0;
    for (const auto* other : company) {
        const auto n = other->footprints_.size();
        for (std::size_t k = other->footprint_ > n ? other->footprint_ - n : 0; k < other->footprint_; ++k) {
            const auto& was = other->footprints_[k % n];
            const auto home = was.at.wide() - origin;
            if (was.instance == instance && math::dot(home, home) > around * around) {
                most = std::max(most, along(was, to, direction, normal, within));
            }
        }
    }
    return most;
}
Growth::Exit Growth::exitNear(const Surfaces& surfaces, const Evaluation& here, double worth) const {
    const auto& appeal = habitat_->appeal;
    const auto& shape = surfaces.shape(tip_.instance);
    const auto& patch = shape.patches[tip_.patch];
    Exit best;
    const bool slender = patch.role == Role::Frame || patch.role == Role::Rib || patch.role == Role::Joint;
    if (slender || appeal.bestAround(tip_.instance, tip_.patch) <= worth + 1. / 255) {
        return best; // most of the time, once it is where it wants to be
    }
    const double reach = exitReachH * rules_.heightM;
    // Not back through where it came in.
    const auto last =
        passages_.empty() || !(passages_.back().instance == tip_.instance) || passages_.back().portal < 0
            ? none
            : std::uint32_t(passages_.back().portal);
    for (std::uint32_t k = 0; k < patch.gates; ++k) {
        const auto g = shape.patchGates[patch.gate + k];
        const auto& gate = shape.gates[g];
        if (gate.portal == none || gate.portal == last) {
            continue;
        }
        const auto way = gate.at.wide() - here.at;
        const double off = math::dot(way, way);
        if (off >= reach * reach) {
            continue;
        }
        const int side = detail::sideOf(shape, gate, tip_.patch);
        const double much = (appeal.leadsTo(tip_.instance, g, 1 - side) - worth) *
                            std::min(1., (1 - std::sqrt(off) / reach) / exitFades);
        if (much <= best.much || !surfaces.isOpen(tip_.instance, gate.portal) ||
            !clearWay(shape, tip_.patch, tip_.uv, {gate.inside[side][0], gate.inside[side][1]})) {
            continue;
        }
        const auto along = way - here.normal * math::dot(way, here.normal);
        if (math::length(along) > 1e-6) {
            best = {g, math::normalized(along), much};
        }
    }
    return best;
}
Growth::Prospect Growth::prospect(const Surfaces& surfaces, const SurfaceRef& from, const Evaluation& here,
                                  Vec3 way, double reachM, const Across* edge) const {
    const auto& shape = surfaces.shape(from.instance);
    const auto region = shape.patches[from.patch].region;
    Prospect sum;
    auto last = here;
    for (const double share : {.5, 1.}) {
        // Where the patch ends sooner the last place known says it for both.
        if (const auto there = aheadOf(shape, from, here, way, reachM * share); there.found) {
            last = there.here;
        }
        if (taste_.wallAffinity > 0) {
            const bool over = edge && math::dot(way, edge->toward) * reachM * share > edge->awayM;
            sum.worth += (over ? edge->worth : habitat_->appeal.at(surfaces, from, last).worth) / 2;
        }
        if (taste_.saturation > 0) {
            sum.full += habitat_->cells.fullness(from.instance, region, last.at, last.normal) / 2;
        }
    }
    return sum;
}
double Growth::liking(const Surfaces& surfaces, const SurfaceRef& from, const SurfaceRef& to,
                      Vec3 tangent) const {
    if (!habitat_ || !taste_.any()) {
        return 0;
    }
    const auto there = evaluate(surfaces, to);
    double sum = 0;
    if (taste_.wallAffinity > 0) {
        const auto& appeal = habitat_->appeal;
        sum += worthWeight * taste_.wallAffinity *
               (appeal.at(surfaces, to, there).worth -
                appeal.at(surfaces, from, evaluate(surfaces, from)).worth);
    }
    if (taste_.saturation > 0) {
        sum -= fullWeight * taste_.saturation *
               prospect(surfaces, to, there, tangent, cellsAhead * habitat_->cells.cellM(), nullptr).full;
    }
    return sum;
}
bool Growth::usable(const Trace& move, double askedM) const {
    return move.end == TraceEnd::Success || (move.end == TraceEnd::Deferred && move.lengthM > askedM / 4);
}
void Growth::take(const Trace& trial, double turnRad, Choice choice) {
    decision_.choice = choice;
    decision_.turnRad = turnRad;
    bend_ += turnRad;
    winner_ = int(&trial - work_->trial.data());
    winnerM_ = trial.lengthM;
    // A trial that stopped short for want of work goes on with the next move.
    untilM_ = trial.lengthM;
}

bool Growth::decide(const Surfaces& surfaces, Company company) {
    const double h = rules_.heightM;
    const auto limits = WalkLimits::forHeight(h);
    const auto here = sense(surfaces, tip_, rules_.edgeReachH * h, rules_.innerOnly);
    if (!(math::length(here.normal) > .5)) {
        halt(GrowthState::InvalidSurface, Cause::Broken);
        return false;
    }
    ++cost_.decisions;
    const auto ahead = tangent_, left = math::cross(here.normal, tangent_);
    auto& d = decision_;
    const auto number = d.number + 1;
    d.number = number;
    d.alongM = lengthM_;
    d.at = tip_;
    d.where = here.at;
    d.normal = here.normal;
    d.tangent = ahead;
    d.chosen = -1;
    d.choice = Choice::None;
    d.turnRad = 0;
    d.distanceM = -1;
    d.gate = none;
    d.count = rules_.candidates;
    d.appeal = {};
    d.full = 0;
    d.affinity = d.room = 0;
    d.exit = none;

    // Where to.
    double step = rules_.decideH * h, most = rules_.turnDegPerH * rules_.decideH * pi / 180, calm = 1;
    Route::Step way;
    double aim = 0;
    if (aimed_) {
        if (arrived(surfaces)) {
            halt(GrowthState::Reached, Cause::None);
            return false;
        }
        const bool anew = reroute_;
        if (anew) {
            findRoute(surfaces, {&trouble_, recovery_ == Recovery::Elsewhere ? 1u : 0u});
        }
        way = route_.from(surfaces, tip_, tip_.patch == gatePatch_ ? gate_ : none);
        if (anew) { // it is counted otherwise now
            bestM_ = way.costM;
            headwayAtM_ = lengthM_;
        }
        if (!way.reachable) {
            halt(GrowthState::NoRoute, Cause::NoRoute);
            return false;
        }
        if (way.distanceM <= rules_.goalH * h) { // over a border: arrived() sees only its own patch
            halt(GrowthState::Reached, Cause::None);
            return false;
        }
        const bool winds = rules_.wrap > 0 && here.closed && recovery_ == Recovery::None;
        patienceM_ = patienceH * h;
        if (winds) { // a turn of the screw leads round first, and only then on
            patienceM_ = std::max(patienceM_, patienceTurns * std::hypot(here.girthM, rules_.spiralH * h));
        }
        if (way.costM < bestM_ - headwayH * h) {
            bestM_ = way.costM;
            headwayAtM_ = lengthM_;
            stale_ = 0;
        } else if (++stale_ >= standsAfter || withoutHeadwayM() >= patienceM_) {
            if (!recover(surfaces, way.gate)) {
                giveUp(surfaces, GrowthState::Dormant, Cause::NoHeadway);
                return false;
            }
            way = route_.from(surfaces, tip_);
        }
        awayM_ = way.costM;
        gate_ = way.gate;
        gatePatch_ = tip_.patch;
        d.distanceM = way.distanceM;
        d.gate = way.gate;
        aim = angleOf(way.direction, ahead, left);
        calm = stale_ >= calmAfter || recovery_ != Recovery::None ? 0 : std::min(1., way.distanceM / h);
        const auto& gates = surfaces.shape(tip_.instance).gates;
        const bool home = way.gate == none && !way.crosses,
                   corner = calm == 0 && way.gate != none && gates[way.gate].portal == none;
        if ((home || corner) && way.aimM <= step * 1.5) {
            // One move away. Where the surface bends on the way the first may miss it: corrected by how much.
            // A place beside a corner it only has to hit once it went past it without seeing on from there.
            const auto goal = home ? evaluate(surfaces, goal_).at : gates[way.gate].at.wide(),
                       wish = goal - here.at;
            const double near = home ? .5 * std::max(rules_.goalH * h, .5 * way.aimM) : atGateM;
            double turn = aim, length = way.aimM;
            for (int k = 0; k < homeTries && length > 1e-6; ++k) {
                auto& trial = work_->trial[0];
                trace(surfaces, tip_, turned(ahead, left, turn), length, limits, trial);
                cost_.pieces += trial.count;
                ++cost_.tried;
                if (!usable(trial, length) || !(trial.at.instance == tip_.instance)) {
                    break;
                }
                const auto end = trial.points[trial.count - 1].at;
                if (math::length(end - goal) <= near) {
                    tangent_ = turned(ahead, left, turn);
                    d.count = 0;
                    take(trial, turn, Choice::Home);
                    winnerSeen_ = surfaces.revision();
                    return true;
                }
                const auto came = end - here.at;
                turn += std::remainder(angleOf(wish, ahead, left) - angleOf(came, ahead, left), 2 * pi);
                length *= std::clamp(math::length(wish) / std::max(math::length(came), 1e-9), .5, 2.);
            }
        }
        step = std::clamp(way.distanceM, step / 4, step); // not past it
        if (way.distanceM < homeH * h || stale_ >= calmAfter || recovery_ != Recovery::None) {
            most = std::max(most, std::min(60 * pi / 180, std::abs(aim)));
        }
    }

    const bool apart = !aimed_ && rules_.apart > 0;
    if (apart && troddenM_ > 0) {
        most = std::max(most, 60 * pi / 180);
    }

    // What pulls, and where to.
    std::array<Pull, factorCount> pull{};
    const double others = recovery_ == Recovery::None ? 1 : recovery_ == Recovery::Calmer ? calmerShare : 0;
    const auto set = [&](Factor f, double weight, double angle) {
        // To what lies behind it one way round is as good as the other, and pulls no harder than from aside.
        pull[slot(f)] = {std::max(0., weight) * (f == Factor::Goal ? 1 : others),
                         aimed_ ? std::clamp(angle, -behindRad, behindRad) : angle};
    };
    // With a goal, what is built only counts as far as it leads there.
    const auto agrees = [&](double angle) {
        const double c = std::cos(angle - aim);
        return aimed_ ? c * c : 1.;
    };
    const auto signedAlong = [&](Vec3 line) { // the end of a line that lies nearer to where it is going
        const double angle = angleOf(line, ahead, left);
        const double other = angle > 0 ? angle - pi : angle + pi;
        const double towards = aimed_ ? aim : 0;
        return std::cos(angle - towards) >= std::cos(other - towards) ? angle : other;
    };
    set(Factor::Ahead, rules_.ahead * (aimed_ ? .25 + .75 * std::max(0., std::cos(aim)) : 1), 0);
    double axisAngle = 0;
    if (here.axis) {
        axisAngle = signedAlong(here.axisAlong);
        const double wound = here.closed ? 1 - rules_.wrap : 1;
        set(Factor::Axis, rules_.structure * rules_.axis * here.axisShare * wound * agrees(axisAngle),
            axisAngle);
    }
    if (here.edge && here.fold != 0) {
        const double angle = signedAlong(here.edgeAlong), side = angleOf(here.edgeToward, ahead, left);
        const double off = std::clamp((here.edgeM - besideH * h) / (.3 * h), -1., 1.);
        const double lean = towardsRad * off * (std::sin(side - angle) > 0 ? 1 : -1);
        set(Factor::Edge,
            rules_.structure * rules_.edge * (1 - here.edgeM / (rules_.edgeReachH * h)) * agrees(angle),
            angle + lean);
    }
    if (rules_.climb > 0) {
        const auto up = surfaces.placement(tip_.instance).unturned({0, -1, 0});
        const auto rise = up - here.normal * math::dot(up, here.normal);
        const double much = math::length(rise);
        if (much > .1) {
            set(Factor::Climb, rules_.climb * much, angleOf(rise, ahead, left));
        }
    }
    if (rules_.wrap > 0 && here.closed) {
        const double pitch = std::atan2(here.girthM, std::max(rules_.spiralH * h, 1e-3));
        const auto axis = turned(ahead, left, axisAngle);
        const auto round = math::cross(axis, here.normal) * double(rules_.hand < 0 ? -1 : 1);
        set(Factor::Wrap, rules_.wrap,
            angleOf(axis * std::cos(pitch) + round * std::sin(pitch), ahead, left));
    }
    if (aimed_) {
        const bool harder = stale_ >= calmAfter || recovery_ != Recovery::None;
        set(Factor::Goal, others > 0 ? rules_.goal * (harder ? 2 : 1) : 1, aim);
    }
    const double organic = aimed_ ? aim + wandering() * calm : wandering() - bend_;
    set(Factor::Organic, rules_.organic * (aimed_ ? calm : 1), organic);
    double sum = 0;
    for (std::size_t f = 0; f < factorCount; ++f) {
        sum += pull[f].weight;
    }
    for (std::size_t f = 0; f < factorCount; ++f) {
        d.weight[f] = float(sum > 0 ? pull[f].weight / sum : f == slot(Factor::Ahead) ? 1 : 0);
    }

    // What it prefers counts less, like all else, once it has trouble getting on.
    const double eager = !habitat_                       ? 0
                         : aimed_ && stale_ >= calmAfter ? std::min(others, calmerShare)
                                                         : others;
    const double affinity = eager * taste_.wallAffinity, room = eager * taste_.saturation;
    Evaluation place;
    Exit exit;
    d.affinity = affinity;
    d.room = room;
    const auto& shapeHere = surfaces.shape(tip_.instance);
    const auto region = shapeHere.patches[tip_.patch].region;
    // Winding round a rib it comes to its back in every turn, and that is no reason to stop.
    const double onBar = here.closed ? 1 - std::clamp(rules_.wrap, 0., 1.) : 1;
    if (affinity > 0 || room > 0) {
        place = evaluate(surfaces, tip_);
        habitat_->appeal.ready(surfaces, tip_.instance);
        d.appeal = habitat_->appeal.at(surfaces, tip_, place);
        d.full = float(habitat_->cells.fullness(tip_.instance, region, place.at, place.normal));
        if (affinity > 0 && !aimed_) {
            exit = exitNear(surfaces, place, d.appeal.worth);
            d.exit = exit.gate;
        }
    }
    const double aheadM = cellsAhead * (habitat_ ? habitat_->cells.cellM() : 0);
    // Where the way to its goal leads over: how that shows is in the cost of the way, and no reason to
    // hesitate.
    const auto through = aimed_ && gate_ != none ? shapeHere.gates[gate_].portal : none;
    // What lies over the nearest edge.
    const Border* joined = here.border != none ? &shapeHere.borders[here.border] : nullptr;
    if (joined &&
        (affinity <= 0 || joined->twin == none || !surfaces.isOpen(tip_.instance, joined->portal))) {
        joined = nullptr;
    }
    const Across beyond{
        here.edgeToward, here.edgeM,
        joined ? habitat_->appeal.over(tip_.instance, joined->portal,
                                       shapeHere.portals[joined->portal].patch[0] == tip_.patch ? 1 : 0)
               : 0};
    // Something worse is to be seen before it is too late to turn. Something better is not: from a side wall
    // that would draw it to the front edge, and along that.
    const auto* warned =
        joined && joined->portal != through && beyond.worth < d.appeal.worth ? &beyond : nullptr;
    const auto bending = [&](double turnRad) {
        const double bent = std::clamp(turnRad * aheadM / (2 * step), -mostBentRad, mostBentRad);
        return prospect(surfaces, tip_, place, turned(ahead, left, bent), aheadM, warned);
    };
    const auto prefer = [&](Candidate& c, double worth, double full, Vec3 direction, double share) {
        const double head = exit.gate != none ? std::max(0., math::dot(direction, exit.way)) : 0;
        c.worth = float(worth);
        c.full = float(full);
        c.score -= c.byWorth + c.byRoom;
        c.byWorth =
            affinity * (worthWeight * share * (worth - d.appeal.worth) + exitWeight * exit.much * head);
        c.byRoom = -fullWeight * room * full;
        c.score += c.byWorth + c.byRoom;
    };
    // Rank them all: cheap, and before anything is tried.
    std::array<int, mostCandidates> order{};
    const double wider = most / std::max(fan_[std::size_t(d.count - 1)], 1e-9);
    // The turns of a screw lie beside each other: what is near there is no sooner than half way to the next.
    const double reach =
        std::min(footprintReachH, here.closed && rules_.wrap > 0 ? .4 * rules_.spiralH : 1) * h;
    const double asideM =
        std::min(companyReachH, here.closed && rules_.wrap > 0 ? .4 * rules_.spiralH : 1) * h;
    const double puts = aimed_ ? againWeight : rules_.apart * (troddenM_ > 0 ? 2 : 1);
    if (apart) {
        meet(company, here.at, asideM + step);
    }
    const auto beside = [&](Vec3 to, Vec3 direction) { // as again(), of the company
        double much = 0;
        for (const auto& was : std::span(work_->near).first(work_->nears)) {
            much = std::max(much, along(was, to, direction, here.normal, asideM));
        }
        return much;
    };
    for (int k = 0; k < d.count; ++k) {
        auto& c = d.candidates[std::size_t(k)];
        c = {};
        c.turnRad = fan_[std::size_t(k)] * wider;
        for (std::size_t f = 0; f < factorCount; ++f) {
            c.factor[f] = float((1 + std::cos(c.turnRad - pull[f].angle)) / 2);
            c.score += double(d.weight[f]) * c.factor[f];
        }
        if (here.edge && here.fold == 0 && here.edgeM < 2 * step) { // it only ends there
            const double into = math::dot(turned(ahead, left, c.turnRad), here.edgeToward);
            c.score -= .15 * std::max(0., into) * (1 - here.edgeM / (2 * step));
        }
        if (aimed_ || apart) {
            const auto direction = turned(ahead, left, c.turnRad);
            const auto to = here.at + direction * step;
            double much = again(to, direction, here.normal, reach);
            if (apart) {
                much = std::max(much, beside(to, direction));
            }
            c.again = float(puts * much);
            c.score -= c.again;
        }
        if (affinity > 0 || room > 0) {
            const auto direction = turned(ahead, left, c.turnRad);
            if (joined && math::dot(direction, beyond.toward) * step > beyond.awayM) {
                prefer(c, joined->portal == through ? std::max(beyond.worth, d.appeal.worth) : beyond.worth,
                       0, direction, 1); // how full it is there shows once it is tried
            } else {
                const auto there = bending(c.turnRad);
                prefer(c, affinity > 0 ? there.worth : 0, there.full, direction, onBar);
            }
        }
        order[std::size_t(k)] = k;
    }
    cost_.ranked += std::uint64_t(d.count);
    std::sort(order.begin(), order.begin() + d.count, [&](int a, int b) {
        const auto &x = d.candidates[std::size_t(a)], &y = d.candidates[std::size_t(b)];
        if (std::abs(x.score - y.score) > 1e-9) {
            return x.score > y.score;
        }
        const double p = std::abs(x.turnRad), q = std::abs(y.turnRad);
        return std::abs(p - q) > 1e-9 ? p < q : a < b;
    });

    // Try the best two in full, and more only while none leads on.
    const auto attempt = [&](Trace& trial, double turn) {
        trace(surfaces, tip_, turned(ahead, left, turn), step, limits, trial);
        cost_.pieces += trial.count;
        ++cost_.tried;
        return usable(trial, step);
    };
    int best = -1, bestTrial = 0;
    double bestScore = 0;
    std::uint32_t ranInto = none;
    Closed why = Closed::Open;
    for (int k = 0; k < d.count && (k < 2 || best < 0); ++k) {
        auto& c = d.candidates[std::size_t(order[std::size_t(k)])];
        const int in = best >= 0 && bestTrial == 0 ? 1 : 0;
        auto& trial = work_->trial[std::size_t(in)];
        const bool passes = attempt(trial, c.turnRad);
        c.tried = true;
        c.end = trial.end;
        c.closed = trial.closed;
        c.lengthM = float(trial.lengthM);
        c.to = trial.count > 0 ? trial.points[trial.count - 1].at : here.at;
        if (!passes) {
            if (ranInto == none && trial.end == TraceEnd::Boundary && trial.at.instance == tip_.instance) {
                ranInto = trial.border;
                why = trial.closed;
            }
            continue;
        }
        if (aimed_) { // what it really gains
            const auto after = route_.from(surfaces, trial.at);
            // By what a length costs here: straight on along the way gains all of it on any surface.
            const double toll = (route_.toll(surfaces, tip_) + route_.toll(surfaces, trial.at)) / 2;
            const double gain =
                after.reachable ? (way.costM - after.costM) / std::max(trial.lengthM, 1e-6) / toll : -1;
            const auto f = slot(Factor::Goal);
            const float measured = float(.5 + .5 * std::clamp(gain, -1., 1.));
            c.score += double(d.weight[f]) * (measured - c.factor[f]);
            c.factor[f] = measured;
        }
        if (affinity > 0 || room > 0) { // now that it is known where it leads
            const auto end = evaluate(surfaces, trial.at);
            const bool stays = trial.at.patch == tip_.patch && trial.at.instance == tip_.instance;
            auto worth = habitat_->appeal.at(surfaces, trial.at, end).worth;
            Prospect there{c.worth, c.full};
            if (stays) { // where it ended and what comes after that
                worth = (worth + there.worth) / 2;
            } else {
                there = prospect(surfaces, trial.at, end, trial.tangent, aheadM, nullptr);
                if (through != none && trial.crossings > 0 && std::uint32_t(trial.portals[0]) == through) {
                    worth = std::max(worth, d.appeal.worth);
                }
                if (trial.crossings == 1 && trial.portals[0] >= 0) { // or what it is on its way to
                    const auto portal = std::uint32_t(trial.portals[0]);
                    worth = std::max(
                        worth,
                        habitat_->appeal.over(tip_.instance, portal,
                                              shapeHere.portals[portal].patch[0] == trial.at.patch ? 0 : 1));
                }
            }
            prefer(c, worth, there.full, turned(ahead, left, c.turnRad), stays ? onBar : 1);
        }
        c.score -= rules_.fewerVisits * visits(trial);
        if (best < 0 || c.score > bestScore + 1e-9) {
            best = order[std::size_t(k)];
            bestScore = c.score;
            bestTrial = in;
        }
    }
    winnerSeen_ = surfaces.revision();
    if (best >= 0) {
        d.chosen = best;
        const double turn = d.candidates[std::size_t(best)].turnRad;
        tangent_ = turned(ahead, left, turn);
        if (apart) { // along its own line again, or away from it
            const double much = again(here.at + tangent_ * step, tangent_, here.normal, troddenReachH * h);
            troddenM_ = much > .3 ? troddenM_ + step : std::max(0., troddenM_ - step);
            if (troddenM_ > troddenH * h) {
                halt(GrowthState::Dormant, Cause::NoHeadway);
                return false;
            }
        }
        take(work_->trial[std::size_t(bestTrial)], turn, Choice::Fan);
        return true;
    }
    closed_ = why;
    // Along what it ran into, the way that agrees better first.
    const auto wish = [&](double turn) {
        double score = 0;
        for (std::size_t f = 0; f < factorCount; ++f) {
            score += double(d.weight[f]) * (1 + std::cos(turn - pull[f].angle)) / 2;
        }
        return score;
    };
    if (ranInto != none) {
        const auto& shape = surfaces.shape(tip_.instance);
        const auto& edge = shape.borders[ranInto];
        if (edge.patch == tip_.patch) {
            const auto line = cornerOf(shape, edge, true) - cornerOf(shape, edge, false);
            const double one = angleOf(line, ahead, left), other = one > 0 ? one - pi : one + pi;
            const double first = wish(one) >= wish(other) ? one : other;
            const auto in = math::cross(here.normal, line);
            for (const double along : {first, first > 0 ? first - pi : first + pi}) {
                // A little away from it, so that the next bend of the border does not stop it at once.
                const double off = .06 * (math::dot(turned(ahead, left, along + .1), in) >
                                                  math::dot(turned(ahead, left, along), in)
                                              ? 1
                                              : -1);
                if (std::abs(along) < 100 * pi / 180 && attempt(work_->trial[0], along + off)) {
                    tangent_ = turned(ahead, left, along + off);
                    take(work_->trial[0], along + off, Choice::Slide);
                    return true;
                }
            }
        }
    }
    for (int k = 1; k <= tightSteps; ++k) {
        const double turn = most + k * tightStep;
        const double first = wish(turn) >= wish(-turn) ? turn : -turn;
        for (const double t : {first, -first}) {
            if (attempt(work_->trial[0], t)) {
                tangent_ = turned(ahead, left, t);
                take(work_->trial[0], t, Choice::Tight);
                return true;
            }
        }
    }
    halt(GrowthState::Blocked, Cause::NoWayOn);
    return false;
}

double Growth::shownM(double share) const {
    return std::lerp(lastM_, lengthM_, std::clamp(share, 0., 1.));
}

bool Growth::rehome(const Surfaces& surfaces, Instance from, Instance to) {
    if (state_ == GrowthState::Empty) {
        return false;
    }
    const double tolerance = .005 * rules_.heightM;
    const auto fail = [&] {
        if (state_ != GrowthState::Suspended) {
            before_ = state_;
        }
        halt(GrowthState::Suspended, Cause::Regenerated);
        return false;
    };
    if (!surfaces.valid(from) || !surfaces.valid(to)) {
        return fail();
    }
    const auto &old = surfaces.shape(from), &anew = surfaces.shape(to);
    // The same patch by what it is, and on it the same place.
    const auto find = [&](std::uint32_t patch, Vec3 at, Vec3 normal) {
        const auto same = std::ranges::find(anew.patches, old.patches[patch].key, &Patch::key);
        auto found = same == anew.patches.end()
                         ? Projection{}
                         : project(anew, std::uint32_t(same - anew.patches.begin()), at, normal);
        found.found = found.found && found.distanceM <= tolerance &&
                      math::dot(evaluate(anew, found.patch, found.cursor, found.uv).normal, normal) > .95;
        return found;
    };
    std::vector<TrailPoint> points(trail_.points().begin(), trail_.points().end());
    for (const auto& page : trail_.pages()) {
        for (auto k = page.first; page.owner == from && k < page.first + page.count; ++k) {
            const auto at = find(points[k].patch, points[k].at.wide(), points[k].normal.wide());
            if (!at.found) {
                return fail();
            }
            points[k].patch = at.patch;
            points[k].at = Point3::of(evaluate(anew, at.patch, at.cursor, at.uv).at);
        }
    }
    if (std::ranges::any_of(seams_, [&](const Seam& s) { return s.a == from || s.b == from; }) &&
        old.borders.size() != anew.borders.size()) {
        return fail();
    }
    if (tip_.instance == from) {
        const auto here = evaluate(old, tip_.patch, tip_.cursor, tip_.uv);
        const auto at = find(tip_.patch, here.at, here.normal);
        if (!at.found) {
            return fail();
        }
        tip_ = {to, at.patch, at.cursor, at.uv};
    }
    if (aimed_ && goal_.instance == from) {
        const auto there = evaluate(old, goal_.patch, goal_.cursor, goal_.uv);
        const auto at = find(goal_.patch, there.at, there.normal);
        goal_ = at.found ? SurfaceRef{to, at.patch, at.cursor, at.uv} : SurfaceRef{}; // none: no route
    }
    for (auto& was : footprints_) {
        was.instance = was.instance == from ? to : was.instance;
    }
    for (auto& seam : seams_) {
        seam.a = seam.a == from ? to : seam.a;
        seam.b = seam.b == from ? to : seam.b;
    }
    trail_.rehome(from, to, points);
    if (state_ == GrowthState::Suspended) {
        state_ = before_;
        cause_ = Cause::None;
    }
    untilM_ = 0;
    winner_ = -1;
    if (aimed_ && state_ == GrowthState::Growing) {
        search(surfaces);
    }
    return true;
}
} // namespace prkos::rhizome
