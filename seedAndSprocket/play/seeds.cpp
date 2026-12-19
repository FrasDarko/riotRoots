#include "play/seeds.hpp"

#include "play/course.hpp"
#include "prkos/motion/platformer/step.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace seedAndSprocket::play {
namespace {
using prkos::math::Vec2;
namespace ballistics = prkos::ballistics;

// ---- the built-in behaviours

// The prototype's pod off the bat (ballsHit): from where it was met, on the shot's way at its speed, no
// longer rolling or at rest, tumbling the faster the quicker; its path ahead predicted to draw (8 s, up to
// 30 bounces: the whole way).
void launch(Seed& b, const SeedStrike& s, const SeedContext& c) {
    const double vx = s.direction.x * s.speed * unitsPerMetre;
    const double vy = s.direction.y * s.speed * unitsPerMetre;
    b.ball.position = s.at;
    b.previousPosition = s.at;
    b.drawnPosition = s.at;
    b.ball.velocity = {vx, vy};
    b.previousVelocity = {vx, vy};
    b.ball.rolling = false;
    b.ball.atRest = false;
    b.restSeconds = 0;
    b.landed = false;
    b.rested = false;
    b.origin = SeedOrigin::Struck;
    b.ball.spinRadPerSecond =
        (s.direction.x < 0 ? -1 : 1) * std::min(c.kind.maxSpin, c.kind.spinPerSpeed * s.speed);
    b.path = ballistics::predictPath(b.ball, 8, c.fixedStepSeconds, c.solid, c.ball, 30);
    b.pathStartSeconds = b.ball.ageSeconds;
}

// Gone at the hit, with a burst to show.
void burst(Seed& b, const SeedStrike& s, const SeedContext& c) {
    b.gone = true;
    c.events.push_back({PlayEvent::Kind::Burst, s.batter, b.id, 0, s.at, s.speed, s.level});
}

// A ball's bounce: nothing beyond what the flight does.
void bounce(Seed&, const ballistics::Bounce*, const SeedContext&) {}

// Stops dead where it first meets the level.
void stick(Seed& b, const ballistics::Bounce*, const SeedContext&) {
    b.ball.velocity = {0, 0};
    b.ball.rolling = false;
    b.ball.atRest = true;
    b.ball.spinRadPerSecond = 0;
}

// Gone after lying at rest for the kind's time (the prototype: 4 s).
void expire(Seed& b, const SeedContext& c) {
    if (b.restSeconds > c.kind.restSeconds) {
        b.gone = true;
    }
}

void stay(Seed&, const SeedContext&) {}

constexpr double perMetre = unitsPerMetre;

// The pod card's seed numbers, in its order, then the ball's own.
const std::array<Slider<SeedKind>, 13> kindSliders = {{
    slider(&SeedKind::sizeCm, "sizeCm", "Pod size", 4, 30, 1, 1, "cm"),
    slider(&SeedKind::gravity, "gravity", "Gravity", 1, 30, 0.1, 1, "m/s²"),
    slider(&SeedKind::restitution, "restitution", "Bounciness", 0, 0.95, 0.01, 1, ""),
    slider(&SeedKind::batEfficiency, "batEfficiency", "Bat efficiency q", 0, 0.5, 0.01, 1, ""),
    slider(&SeedKind::massKg, "massKg", "Mass", 0.005, 2, 0.005, 1, "kg"),
    slider(&SeedKind::dragPerSecond, "dragPerSecond", "Air drag", 0, 3, 0.01, 1, "/s"),
    slider(&SeedKind::surfaceLoss, "surfaceLoss", "Loss along the ground", 0, 0.9, 0.01, 1, ""),
    slider(&SeedKind::rollBelow, "rollBelow", "Rolls below", 0, 2, 0.01, 1, "m/s"),
    slider(&SeedKind::rollDeceleration, "rollDeceleration", "Rolling slows", 0, 10, 0.1, 1, "m/s²"),
    slider(&SeedKind::stopBelow, "stopBelow", "Stops below", 0, 1, 0.01, 1, "m/s"),
    slider(&SeedKind::spinPerSpeed, "spinPerSpeed", "Tumble per speed", 0, 5, 0.1, 1, "rad/s per m/s"),
    slider(&SeedKind::restSeconds, "restSeconds", "Lies at rest for", 0, 30, 0.5, 1, "s"),
    slider(&SeedKind::lifeSeconds, "lifeSeconds", "Lives for", 1, 120, 1, 1, "s"),
}};

} // namespace

std::span<const Slider<SeedKind>> seedKindSliders() {
    return kindSliders;
}

ballistics::BallParams ballParams(const SeedKind& k) {
    // (the prototype's ballP: the ball's defaults with the pod's radius - its length in cm over 8, the
    // circle's in units -, its gravity and bounce, and the bat's efficiency)
    ballistics::BallParams p;
    p.radius = k.sizeCm / 8;
    p.gravity = k.gravity * perMetre;
    p.restitution = k.restitution;
    p.strikeEfficiency = k.batEfficiency;
    p.surfaceLoss = k.surfaceLoss;
    p.rollBelowSpeed = k.rollBelow * perMetre;
    p.rollDeceleration = k.rollDeceleration * perMetre;
    p.stopBelowSpeed = k.stopBelow * perMetre;
    return p;
}

// ---- the registry

SeedBehaviours::SeedBehaviours() {
    addStruck("launch", launch);
    addStruck("burst", burst);
    addLanded("bounce", bounce);
    addLanded("stick", stick);
    addResting("expire", expire);
    addResting("stay", stay);
}

namespace {
template <typename V, typename F> void addNamed(V& list, std::string name, F f) {
    for (auto& n : list) {
        if (n.name == name) {
            n.behaviour = f;
            return;
        }
    }
    list.push_back({std::move(name), f});
}
template <typename V>
auto findNamed(const V& list, std::string_view name) -> decltype(list.front().behaviour) {
    for (const auto& n : list) {
        if (n.name == name) {
            return n.behaviour;
        }
    }
    return nullptr;
}
template <typename V> std::vector<std::string_view> namesOf(const V& list) {
    std::vector<std::string_view> out;
    for (const auto& n : list) {
        out.push_back(n.name);
    }
    return out;
}
} // namespace

void SeedBehaviours::addStruck(std::string name, Struck behaviour) {
    addNamed(struck_, std::move(name), behaviour);
}
void SeedBehaviours::addLanded(std::string name, Landed behaviour) {
    addNamed(landed_, std::move(name), behaviour);
}
void SeedBehaviours::addResting(std::string name, Resting behaviour) {
    addNamed(resting_, std::move(name), behaviour);
}
SeedBehaviours::Struck SeedBehaviours::struck(std::string_view name) const {
    return findNamed(struck_, name);
}
SeedBehaviours::Landed SeedBehaviours::landed(std::string_view name) const {
    return findNamed(landed_, name);
}
SeedBehaviours::Resting SeedBehaviours::resting(std::string_view name) const {
    return findNamed(resting_, name);
}
std::vector<std::string_view> SeedBehaviours::struckNames() const {
    return namesOf(struck_);
}
std::vector<std::string_view> SeedBehaviours::landedNames() const {
    return namesOf(landed_);
}
std::vector<std::string_view> SeedBehaviours::restingNames() const {
    return namesOf(resting_);
}

// ---- kinds

SeedKinds::SeedKinds(const SeedBehaviours& behaviours) : behaviours_(&behaviours) {
    kinds_.push_back(resolve(SeedKind{}));
}

SeedKinds::Resolved SeedKinds::resolve(const SeedKind& kind) const {
    Resolved r{kind, ballParams(kind), behaviours_->struck(kind.struck), behaviours_->landed(kind.landed),
               behaviours_->resting(kind.rest)};
    const auto unknown = [&](std::string_view field, const std::string& name) {
        throw std::runtime_error("seed kind '" + kind.name + "': " + std::string(field) + ": no behaviour '" +
                                 name + "'");
    };
    if (!r.struck) {
        unknown("struck", kind.struck);
    }
    if (!r.landed) {
        unknown("landed", kind.landed);
    }
    if (!r.resting) {
        unknown("rest", kind.rest);
    }
    return r;
}

int SeedKinds::add(const SeedKind& kind) {
    Resolved r = resolve(kind);
    const int at = find(kind.name);
    if (at >= 0) {
        kinds_[static_cast<std::size_t>(at)] = std::move(r);
        return at;
    }
    kinds_.push_back(std::move(r));
    return count() - 1;
}

int SeedKinds::find(std::string_view name) const {
    for (std::size_t i = 0; i < kinds_.size(); ++i) {
        if (kinds_[i].kind.name == name) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void SeedKinds::set(int index, const SeedKind& kind) {
    kinds_[static_cast<std::size_t>(index)] = resolve(kind);
}

namespace {
using Json = nlohmann::json;

struct KindField {
    const char* key;
    double SeedKind::* member;
};
constexpr std::array<KindField, 14> kindFields = {{
    {"sizeCm", &SeedKind::sizeCm},
    {"massKg", &SeedKind::massKg},
    {"gravity", &SeedKind::gravity},
    {"restitution", &SeedKind::restitution},
    {"surfaceLoss", &SeedKind::surfaceLoss},
    {"rollBelow", &SeedKind::rollBelow},
    {"rollDeceleration", &SeedKind::rollDeceleration},
    {"stopBelow", &SeedKind::stopBelow},
    {"dragPerSecond", &SeedKind::dragPerSecond},
    {"batEfficiency", &SeedKind::batEfficiency},
    {"spinPerSpeed", &SeedKind::spinPerSpeed},
    {"maxSpin", &SeedKind::maxSpin},
    {"restSeconds", &SeedKind::restSeconds},
    {"lifeSeconds", &SeedKind::lifeSeconds},
}};
} // namespace

SeedKinds seedKindsFromJson(std::string_view text, const SeedBehaviours& behaviours,
                            std::string_view origin) {
    const auto fail = [&](const std::string& field, const std::string& what) {
        throw std::runtime_error(std::string(origin) + ": " + field + ": " + what);
    };
    Json doc;
    try {
        doc = Json::parse(text);
    } catch (const Json::parse_error& e) {
        fail("text", e.what());
    }
    if (!doc.is_object() || !doc.contains("kinds") || !doc["kinds"].is_array()) {
        fail("kinds", "a list of kinds is expected");
    }
    SeedKinds kinds(behaviours);
    const Json& list = doc["kinds"];
    for (std::size_t i = 0; i < list.size(); ++i) {
        const std::string at = "kinds[" + std::to_string(i) + "]";
        const Json& k = list[i];
        if (!k.is_object() || !k.contains("name") || !k["name"].is_string()) {
            fail(at + ".name", "a kind needs a name");
        }
        SeedKind kind;
        kind.name = k["name"].get<std::string>();
        for (const KindField& f : kindFields) {
            if (!k.contains(f.key)) {
                continue;
            }
            if (!k[f.key].is_number()) {
                fail(at + "." + f.key, "a number is expected");
            }
            kind.*f.member = k[f.key].get<double>();
        }
        for (const auto& [key, member] :
             {std::pair{"struck", &SeedKind::struck}, std::pair{"landed", &SeedKind::landed},
              std::pair{"rest", &SeedKind::rest}}) {
            if (k.contains(key)) {
                if (!k[key].is_string()) {
                    fail(at + "." + key, "a behaviour's name is expected");
                }
                kind.*member = k[key].get<std::string>();
            }
        }
        try {
            kinds.add(kind);
        } catch (const std::runtime_error& e) {
            fail(at, e.what());
        }
    }
    return kinds;
}

SeedKinds loadSeedKinds(const std::filesystem::path& path, const SeedBehaviours& behaviours) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        throw std::runtime_error(path.string() + ": cannot be read");
    }
    std::ostringstream text;
    text << file.rdbuf();
    return seedKindsFromJson(text.str(), behaviours, path.string());
}

std::string toJson(const SeedKinds& kinds) {
    Json doc;
    doc["about"] =
        "Seed kinds of Seed & Sprocket (seedAndSprocket/play, seeds.hpp): sizes in cm, masses in kg, "
        "speeds in m/s, accelerations in m/s^2, times in s; the behaviours by name (struck: launch, "
        "burst; landed: bounce, stick; rest: expire, stay). The pod is the animation prototype's.";
    doc["kinds"] = Json::array();
    for (int i = 0; i < kinds.count(); ++i) {
        const SeedKind& k = kinds[i];
        Json j;
        j["name"] = k.name;
        for (const KindField& f : kindFields) {
            j[f.key] = k.*f.member;
        }
        j["struck"] = k.struck;
        j["landed"] = k.landed;
        j["rest"] = k.rest;
        doc["kinds"].push_back(j);
    }
    return doc.dump(2) + "\n";
}

// ---- the seeds

Seeds::Seeds(const SeedKinds& kinds, const SeedBehaviours& behaviours, SeedRules r)
    : rules(r), kinds_(&kinds), behaviours_(&behaviours) {}

std::uint32_t Seeds::spawn(int kind, Vec2 position, Vec2 velocity, int owner, SeedOrigin origin,
                           double spin) {
    Seed s;
    s.id = nextId_++;
    s.kind = kind;
    s.owner = owner;
    s.origin = origin;
    s.ball = ballistics::makeBall(position, velocity);
    s.ball.spinRadPerSecond = spin;
    // (before its first step its state "before the last step" is its state now: the prototype's px = x and
    // the missing pvx read as vx)
    s.previousPosition = position;
    s.previousVelocity = velocity;
    s.drawnPosition = position;
    seeds_.push_back(std::move(s));
    pending_.push_back({PlayEvent::Kind::Spawned, owner, seeds_.back().id, 0, position, 0, 0});
    // (the prototype keeps 12: the oldest goes)
    while (static_cast<int>(seeds_.size()) > std::max(1, rules.maxSeeds)) {
        pending_.push_back(
            {PlayEvent::Kind::Removed, -1, seeds_.front().id, 0, seeds_.front().ball.position, 0, 0});
        seeds_.erase(seeds_.begin());
    }
    return seeds_.back().id;
}

void Seeds::fly(ballistics::Ball& ball, double dt, prkos::collision::SolidQuery solid, const SeedKind& kind,
                const ballistics::BallParams& params, std::vector<ballistics::Bounce>* bounces) {
    if (kind.dragPerSecond > 0 && !ball.atRest && dt > 0) {
        const double keep = std::exp(-kind.dragPerSecond * dt);
        ball.velocity.x *= keep;
        ball.velocity.y *= keep;
    }
    ballistics::step(ball, dt, solid, params, bounces);
}

void Seeds::step(double dt, const Arena& arena, std::vector<PlayEvent>& events) {
    events.insert(events.end(), pending_.begin(), pending_.end());
    pending_.clear();
    // (the prototype's ballsStep: the state before the step kept for drawing, the step, the time at rest)
    for (Seed& b : seeds_) {
        b.previousPosition = b.ball.position;
        b.previousVelocity = b.ball.velocity;
        b.previousRotationRad = b.ball.rotationRad;
        const SeedKind& kind = (*kinds_)[b.kind];
        const ballistics::BallParams& params = kinds_->ball(b.kind);
        const bool wasRest = b.ball.atRest;
        bounces_.clear();
        fly(b.ball, dt, arena.solid, kind, params, &bounces_);
        if (b.ball.atRest) {
            b.restSeconds += dt;
        }
        const SeedContext context{arena.solid, kind, params, dt, events};
        for (const ballistics::Bounce& e : bounces_) {
            events.push_back({PlayEvent::Kind::Bounced, -1, b.id, 0, e.point, e.speedInto, 0});
        }
        if (!b.landed && (!bounces_.empty() || b.ball.rolling || b.ball.atRest)) {
            b.landed = true;
            const Vec2 at = bounces_.empty() ? b.ball.position : bounces_.front().point;
            events.push_back({PlayEvent::Kind::Landed, -1, b.id, 0, at, 0, 0});
            kinds_->landed(b.kind)(b, bounces_.empty() ? nullptr : &bounces_.front(), context);
        }
        if (b.ball.atRest && !wasRest && !b.rested) {
            b.rested = true;
            events.push_back({PlayEvent::Kind::CameToRest, -1, b.id, 0, b.ball.position, 0, 0});
        }
        if (b.ball.atRest) {
            kinds_->resting(b.kind)(b, context);
        }
    }
    // (gone: lain long enough - the behaviour said -, out of the arena's sides or bottom, or aged)
    const double m = rules.outsideMargin;
    for (Seed& b : seeds_) {
        const SeedKind& kind = (*kinds_)[b.kind];
        const Vec2 p = b.ball.position;
        if (p.x < -m || p.x > arena.width + m || p.y > arena.height + m ||
            b.ball.ageSeconds > kind.lifeSeconds) {
            b.gone = true;
        }
    }
    removeGone(events);
}

void Seeds::interpolate(double a) {
    // (the prototype's frame: rx = px + (x - px) a, the turn likewise)
    for (Seed& b : seeds_) {
        b.drawnPosition = {b.previousPosition.x + (b.ball.position.x - b.previousPosition.x) * a,
                           b.previousPosition.y + (b.ball.position.y - b.previousPosition.y) * a};
        b.drawnRotationRad = b.previousRotationRad + (b.ball.rotationRad - b.previousRotationRad) * a;
    }
}

void Seeds::endFrame() {
    for (Seed& b : seeds_) {
        b.drawnBefore = b.drawnPosition;
    }
}

void Seeds::strike(Seed& seed, const SeedStrike& s, prkos::collision::SolidQuery solid,
                   std::vector<PlayEvent>& events) {
    const SeedKind& kind = (*kinds_)[seed.kind];
    const SeedContext context{solid, kind, kinds_->ball(seed.kind), prkos::platformer::fixedStepSeconds,
                              events};
    events.push_back({PlayEvent::Kind::Struck, s.batter, seed.id, 0, s.at, s.speed, s.level});
    seed.hit = SeedHit{s.batter, s.strike, s.speed, s.level, s.at, s.atSeconds};
    kinds_->struck(seed.kind)(seed, s, context);
}

void Seeds::removeGone(std::vector<PlayEvent>& events) {
    events.insert(events.end(), pending_.begin(), pending_.end());
    pending_.clear();
    std::size_t kept = 0;
    for (std::size_t i = 0; i < seeds_.size(); ++i) {
        if (seeds_[i].gone) {
            events.push_back({PlayEvent::Kind::Removed, -1, seeds_[i].id, 0, seeds_[i].ball.position, 0, 0});
            continue;
        }
        if (kept != i) {
            seeds_[kept] = std::move(seeds_[i]);
        }
        ++kept;
    }
    seeds_.resize(kept);
}

Seed* Seeds::find(std::uint32_t id) {
    for (Seed& s : seeds_) {
        if (s.id == id) {
            return &s;
        }
    }
    return nullptr;
}

const Seed* Seeds::find(std::uint32_t id) const {
    for (const Seed& s : seeds_) {
        if (s.id == id) {
            return &s;
        }
    }
    return nullptr;
}

} // namespace seedAndSprocket::play
