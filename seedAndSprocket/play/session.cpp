#include "play/session.hpp"

#include "prkos/motion/platformer/step.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <utility>

namespace seedAndSprocket::play {
namespace {
using prkos::math::Vec2;
namespace biped = prkos::biped;
constexpr double STEP = prkos::platformer::fixedStepSeconds;

std::uint64_t signatureOf(const Batter& b) {
    // (the look-ahead is kept while the keys stay: what the intent is made of, and the jump's buffer)
    const CharacterButtons& k = b.buttons;
    std::uint64_t s = 0;
    const bool bits[] = {k.left,
                         k.right,
                         k.up,
                         k.down,
                         k.jumpHeld,
                         k.letGo,
                         k.walk,
                         k.swing,
                         b.clock.striking(),
                         b.pendingJump,
                         b.pendingAerial,
                         b.body.jumpBufferSeconds > 0,
                         b.body.aerialBufferSeconds > 0};
    for (const bool bit : bits) {
        s = (s << 1) | (bit ? 1 : 0);
    }
    return s;
}
} // namespace

Session::Session(const Arena& arena, const SessionTuning& tuning, const SeedKinds& kinds,
                 const SeedBehaviours& behaviours, SessionSetup setup)
    : arena_(&arena), tuning_(&tuning), kinds_(&kinds),
      level_{arena.solid, {0, 0, arena.width, arena.height}}, rig_(biped::defaultBodySpec()),
      experiment_(setup.experiment), sourceThatWaits_(setup.sourceThatWaits), seeds_(kinds, behaviours),
      lastTiming_(tuning.timing) {
    for (int i = 0; i < setup.batters; ++i) {
        addBatter();
    }
    for (int i = 0; i < setup.crawlers; ++i) {
        addCrawler();
    }
    // (source n: batter n and Crawler n, its switch toggling them - the prototype's Tab)
    for (int s = 0; s < setup.sources; ++s) {
        std::vector<CharacterRef> owned;
        if (s < setup.batters) {
            owned.push_back({CharacterKind::Batter, s});
        }
        if (s < setup.crawlers) {
            owned.push_back({CharacterKind::Crawler, s});
        }
        controls_.assign(s, owned);
    }
    for (const SeedSpawn& s : arena.spawns.seeds) {
        const int kind = kinds.find(s.kind);
        if (kind < 0) {
            throw std::runtime_error("the course's seed of kind '" + s.kind + "': no such kind");
        }
        seeds_.spawn(kind, s.position, {0, 0}, -1, SeedOrigin::Spawned);
    }
}

int Session::addBatter(std::optional<Vec2> spawn) {
    const auto& list = arena_->spawns.batters;
    const Vec2 at = spawn          ? *spawn
                    : list.empty() ? Vec2{60, arena_->height - 141}
                                   : list[static_cast<std::size_t>(batterCount()) % list.size()];
    batters_.push_back(std::make_unique<Batter>(rig_, tuning_->batter, *arena_, at));
    batterPrograms_.emplace_back();
    return batterCount() - 1;
}

int Session::addCrawler(std::optional<Vec2> spawn) {
    const auto& list = arena_->spawns.crawlers;
    const Vec2 at = spawn          ? *spawn
                    : list.empty() ? Vec2{130, arena_->height - 141}
                                   : list[static_cast<std::size_t>(crawlerCount()) % list.size()];
    CrawlerBot& bot = crawlers_.emplace_back(tuning_->crawlerDimensions);
    bot.spawn = at;
    bot.place(*arena_, at);
    crawlerButtons_.emplace_back();
    crawlerPrograms_.emplace_back();
    return crawlerCount() - 1;
}

const Session::Program& Session::program(CharacterRef who) const {
    if (!has(who)) {
        throw std::invalid_argument("the session has no such character");
    }
    return (who.kind == CharacterKind::Batter ? batterPrograms_
                                              : crawlerPrograms_)[static_cast<std::size_t>(who.index)];
}

Session::Program& Session::program(CharacterRef who) {
    return const_cast<Program&>(std::as_const(*this).program(who));
}

void Session::commandBy(CharacterRef who, CommandSource source, CommandWriter writer) {
    Program& p = program(who);
    if (source == CommandSource::Player || !writer) {
        throw std::invalid_argument("a program that commands a character needs a writer and is no player");
    }
    if (source == CommandSource::Test && !experiment_) {
        throw std::invalid_argument("test commands are for a session made for an experiment");
    }
    p = {source, std::move(writer), {}};
    dropPresses(who);
}

void Session::commandByPlayer(CharacterRef who) {
    program(who) = {};
    dropPresses(who);
}

CommandSource Session::commandSource(CharacterRef who) const {
    return program(who).source;
}

void Session::dropPresses(CharacterRef who) {
    if (who.kind == CharacterKind::Batter) {
        Batter& b = batter(who.index);
        b.buttons = {};
        b.pendingJump = b.pendingAerial = b.pendingSwing = false;
        b.clock.forgetPresses();
        // (a press that still waited for the ground belongs to who made it)
        b.body.jumpBufferSeconds = b.body.aerialBufferSeconds = 0;
    } else {
        crawlerButtons_[static_cast<std::size_t>(who.index)] = {};
    }
}

void Session::askPrograms() {
    const auto ask = [&](std::vector<Program>& programs, CharacterKind kind) {
        for (std::size_t i = 0; i < programs.size(); ++i) {
            if (programs[i].writer) {
                const bool swung = programs[i].asked.swing;
                programs[i].asked = programs[i].writer({*this, {kind, static_cast<int>(i)}, stepCount_});
                programs[i].asked.swingPressed |= programs[i].asked.swing && !swung;
            }
        }
    };
    ask(batterPrograms_, CharacterKind::Batter);
    ask(crawlerPrograms_, CharacterKind::Crawler);
    for (std::size_t i = 0; i < batters_.size(); ++i) {
        if (batterPrograms_[i].writer) {
            Batter& b = *batters_[i];
            b.buttons = batterPrograms_[i].asked;
            b.intent = b.intentFor(b.buttons);
        }
    }
    for (std::size_t i = 0; i < crawlers_.size(); ++i) {
        if (crawlerPrograms_[i].writer) {
            crawlerButtons_[i] = crawlerPrograms_[i].asked;
        }
    }
}

void Session::toSpawn(CharacterRef who) {
    if (who.kind == CharacterKind::Batter) {
        Batter& b = batter(who.index);
        b.respawn(*arena_, b.spawn);
    } else {
        CrawlerBot& c = crawler(who.index);
        crawlerButtons_[static_cast<std::size_t>(who.index)] = {};
        c.place(*arena_, c.spawn);
    }
}

void Session::moveSpawn(CharacterRef who, Vec2 at) {
    (who.kind == CharacterKind::Batter ? batter(who.index).spawn : crawler(who.index).spawn) = at;
    toSpawn(who);
}

void Session::rebuildCrawlers() {
    for (CrawlerBot& c : crawlers_) {
        c.rebuild(tuning_->crawlerDimensions);
    }
}

std::uint32_t Session::throwSeed(int c, int b) {
    // (the prototype's throwBall: from the top of the Crawler's body to a point ahead of her)
    const ThrowTuning& T = tuning_->throwing;
    const int kind = std::max(0, kinds_->find(T.kind));
    const auto& P = kinds_->ball(kind);
    const CrawlerBot& bot = crawler(c);
    const ThrowAim aim = bot.aimThrow(T, batter(b).body, P.gravity);
    if (!aim.inReach) {
        events_.push_back({PlayEvent::Kind::ThrowRefused, c, 0, 0, aim.from, 0, aim.distanceMetres});
        return 0;
    }
    const double spin = (aim.velocity.x < 0 ? -1 : 1) * T.spinRadPerSecond;
    const std::uint32_t id = seeds_.spawn(kind, aim.from, aim.velocity, c, SeedOrigin::Thrown, spin);
    Seed* s = seeds_.find(id);
    s->path = prkos::ballistics::predictPath(s->ball, T.pathSeconds, STEP, arena_->solid, P, T.pathBounces);
    s->pathStartSeconds = 0;
    events_.push_back({PlayEvent::Kind::Thrown, c, id, 0, aim.from,
                       std::hypot(aim.velocity.x, aim.velocity.y) / unitsPerMetre, 0});
    return id;
}

MeetWorld Session::meetWorld(const Batter& b) const {
    const SessionTuning& T = *tuning_;
    return MeetWorld{rig_,
                     T.batter.swing,
                     T.meet,
                     T.timing,
                     T.shot,
                     T.batter.projection,
                     b.body.onGround,
                     seeds_.all(),
                     *kinds_,
                     arena_->solid,
                     STEP,
                     T.batter.swingSettings.seedTempo};
}

prkos::animator::Overlay Session::batterOverlay(Vec2 at) const {
    prkos::animator::Overlay ov;
    ov.projection = tuning_->batter.projection;
    ov.styleLevel = tuning_->batter.styleLevel;
    // (her head on the seed in the air nearest her)
    double best = tuning_->batter.lookRangeUnits;
    for (const Seed& s : seeds_.all()) {
        if (!s.ball.atRest && !s.ball.rolling) {
            const double dd = std::hypot(s.drawnPosition.x - at.x, s.drawnPosition.y - at.y);
            if (dd < best) {
                best = dd;
                ov.lookTarget = prkos::math::Vec3{s.drawnPosition.x, s.drawnPosition.y, 0};
            }
        }
    }
    return ov;
}

void Session::animateBatter(int index, double dt, double sampleSeconds, double a) {
    Batter& b = batter(index);
    const SessionTuning& T = *tuning_;
    // (drawn between its last two steps: the place and the speed)
    b.blend.alpha = a;
    const Vec2 p0{b.blend.previousPosition.x, b.blend.previousPosition.y + b.blend.previousDrawnBelow};
    const Vec2 v0 = b.blend.previousVelocity;
    b.drawnPosition = b.blend.drawn(b.body);
    b.drawnVelocity = {v0.x + (b.body.velocity.x - v0.x) * a, v0.y + (b.body.velocity.y - v0.y) * a};
    b.frameSeconds = dt;
    // (the look-ahead: a copy of her stepped with the intent as it is - the edges still to be stepped)
    HerSource her{b.body, p0, v0, b.intent, &level_, &T.batter.model, &b.animator()};
    her.intent.jumpPressed = b.pendingJump;
    her.intent.aerialPressed = b.pendingAerial;
    b.help.lookAhead.prepare(stepCount_, signatureOf(b), a, her, seeds_, arena_->solid, STEP);

    const biped::SwingInput si = b.swingInput(a);
    b.keyAimDeg = si.aim;
    const MeetWorld world = meetWorld(b);
    // (the aim: the keys', or with a seed in reach the meet's - asked as the animator has decided the move,
    // from the swing as the last frame left it and the body's frame of the last frame moved with her)
    const auto help = [&](const biped::SwingState& before, const biped::SwingInput& in, double cdt) {
        const double h = cdt > 0 ? cdt : STEP;
        const Vec2 R0 = b.frameAt ? *b.frameAt : b.drawnPosition;
        MeetOptions o;
        o.keep = true;
        b.meet = b.help.meet(
            world, {before, b.keyAimDeg, in, h, before.bodyFrame ? &*before.bodyFrame : nullptr, R0, 0}, o);
        b.swingIn = in;
        b.swingIn.aim = b.meet.aimDeg;
        // (no seed to meet: the bat goes to the thing it will hit)
        if (b.meet.k <= 0) {
            if (const Strikeable* t = thingInZone(things_, b, b.body.facing, strikeRules())) {
                const Vec2 way = t->position - shouldersOf(b);
                const auto& aims = T.batter.swing.aim;
                b.swingIn.aim = std::clamp(std::atan2(-way.y, std::abs(way.x)) * 180 / std::numbers::pi,
                                           aims.fwdDown, aims.up);
            }
        }
        return prkos::animator::SwingAim{b.swingIn.aim, 0};
    };
    auto ov = batterOverlay(b.drawnPosition);
    b.advanceLayers(*arena_, {b.body, b.blend, T.batter.model, arena_->solid, sampleSeconds, b.intent.move,
                              arena_->solidCellsPerUnit, ov, b.intent.walk});
    // Keep the same shoulder leading a right-handed swing in either
    // direction. The usual turn toward the camera reverses that shoulder
    // when facing left, pulling the lower hand off the handle.
    if (b.body.facing < 0) {
        const double turn = 1 - 2 * b.animator().swingState().w;
        ov.cheat.pelvis *= turn;
        ov.cheat.chest *= turn;
        ov.cheat.head *= turn;
    }
    ov.swing = si;
    ov.swingAimHelp.emplace(help);
    ov.strikeFrameWanted = !seeds_.all().empty() || !things_.all().empty();
    const prkos::animator::Input in{
        b.body, b.blend,      T.batter.model, arena_->solid, dt, b.intent.move, arena_->solidCellsPerUnit,
        ov,     b.intent.walk};
    b.frame = &b.animator().update(in);
    prkos::animator::takeClimbPhase(*b.frame, b.body, b.blend);
    b.poseForPlay({.cheat = ov.cheat});
    b.followAnimator();
    // (a strike's shot level: the meet's as it started, for the seed it met)
    for (const biped::SwingEvent& e : b.frame->swingEvents) {
        if (e.kind == biped::SwingEvent::Kind::Strike) {
            b.strikeLevel.reset();
            if (b.meet.k > 0 && b.meet.level) {
                b.strikeLevel = std::pair{b.meet.seed, *b.meet.level};
            }
        }
    }
    if (b.animator().swingState().bodyFrame) {
        b.frameAt = b.drawnPosition;
    }
    // (events of the body for the game)
    if (b.frame->landed) {
        events_.push_back({PlayEvent::Kind::BatterLanded, index, 0, 0, b.body.position, 0,
                           b.frame->landed->rolled ? 1.0 : 0.0});
    }
    if (b.frame->tookOff) {
        events_.push_back({PlayEvent::Kind::TookOff, index, 0, 0, b.body.position, 0, 0});
    }
}

StrikeRules Session::strikeRules() const {
    const auto& her = tuning_->batter.model.params;
    return {tuning_->batter.swingSettings, her.height, her.walkSpeed, tuning_->flight.rules(her),
            arena_->solid};
}

void Session::swingStep(int index) {
    Batter& b = batter(index);
    const int swing = b.clock.number();
    const double batSpeed = tuning_->shot.batSpeed[1] * tuning_->batter.swingSettings.seedTempo;
    const auto tell = [&](PlayEvent::Kind kind, double speed) {
        events_.push_back(
            {.kind = kind, .character = index, .point = b.body.position, .speed = speed, .swing = swing});
    };
    const StrikeClock::Events& now = b.clockEvents;
    if (now.ended) {
        tell(PlayEvent::Kind::SwingEnd, 0);
        events_.back().swing -= now.started;
    }
    if (now.started) {
        tell(PlayEvent::Kind::SwingStrike, 0);
    }
    if (now.contact) {
        tell(PlayEvent::Kind::SwingContact, batSpeed);
    }
    if (const auto launch = strikeThing(b, things_, strikeRules())) {
        events_.push_back({.kind = PlayEvent::Kind::ThingStruck,
                           .character = index,
                           .thing = launch->thing,
                           .point = launch->from,
                           .speed = batSpeed,
                           .velocity = launch->direction * launch->speed,
                           .swing = swing});
        prkos::platformer::push(b.body, (launch->came - launch->direction * launch->speed) *
                                            tuning_->batter.swingSettings.recoil);
    }
}

std::optional<Launch> Session::launchOf(int index, std::optional<int> aim) const {
    return launchNow(things_, batter(index), strikeRules(), aim);
}

std::optional<LandingAhead> Session::landingAhead(int index, double withinSeconds) const {
    const Batter& her = batter(index);
    if (her.body.onGround) {
        return {};
    }
    prkos::platformer::Body ahead = her.body;
    ahead.jumpBufferSeconds = ahead.aerialBufferSeconds = 0; // (she lands before she jumps again)
    prkos::platformer::Intent keys = her.intent;
    keys.jumpPressed = keys.aerialPressed = false;
    const auto walkCycle = [&her](double mps) { return her.animator().walkCycle(mps); };
    const int steps = static_cast<int>(withinSeconds / STEP);
    for (int i = 1; i <= steps; ++i) {
        prkos::platformer::step(ahead, STEP, keys, level_, tuning_->batter.model, walkCycle);
        if (ahead.onGround) {
            return LandingAhead{{ahead.position.x, ahead.position.y + ahead.drawnBelow}, i * STEP};
        }
    }
    return {};
}

AimPicture Session::aimPictureOf(int index) const {
    return aimPicture(things_, batter(index), strikeRules());
}

bool Session::waiting(int source) const {
    return source == sourceThatWaits_ && gate_.closed();
}

void Session::handOver() {
    gate_.open();
    handedOver_ = true;
}

void Session::step(double frameSeconds, std::span<const prkos::input::ActionFrame> sources) {
    if (recording) {
        recording->push_back({frameSeconds, {sources.begin(), sources.end()}, handedOver_});
    }
    handedOver_ = false;
    events_.clear();
    const SessionTuning& T = *tuning_;
    const double real = std::clamp(frameSeconds, 0.0, longestFrame);
    const double dt = paused ? 0 : real * timeScale;
    realMs_ += real * 1000;
    // (a change of the timing: every seed's levels planned again)
    if (T.timing != lastTiming_) {
        for (auto& b : batters_) {
            b->help.forgetAllLevels();
        }
        lastTiming_ = T.timing;
    }

    readSources(sources);
    const double sampleSeconds = runSteps(dt);
    simSeconds_ += dt;
    poseAll(dt, sampleSeconds);
    strikeAllSeeds(dt);
    // What a swing now would do.
    for (int i = 0; i < batterCount(); ++i) {
        Batter& b = batter(i);
        b.help.dropGone(seeds_);
        b.help.predict(meetWorld(b), b.animator().swingState(), b.swingIn, b.meet, b.keyAimDeg,
                       b.frameSeconds, b.drawnPosition, timeScale, realMs_, i, events_);
    }
}

// The sources' presses, before the frame (the prototype's key handlers): switching, respawning, throwing;
// then what each driven character is asked.
void Session::readSources(std::span<const prkos::input::ActionFrame> sources) {
    // What a program asked last stays held until it is asked again (a frame may have no step); its edges
    // counted in their step.
    const auto held = [](Program& p) {
        p.asked.jumpPressed = p.asked.aerialPressed = p.asked.swingPressed = false;
        return p.asked;
    };
    for (std::size_t i = 0; i < batters_.size(); ++i) {
        batters_[i]->buttons = held(batterPrograms_[i]);
    }
    // Keep a player's press until the next tick, even if the key is released before then.
    const auto steerCrawler = [&](std::size_t i, CharacterButtons buttons) {
        buttons.jumpPressed |= crawlerButtons_[i].jumpPressed;
        crawlerButtons_[i] = buttons;
    };
    for (std::size_t i = 0; i < crawlers_.size(); ++i) {
        steerCrawler(i, held(crawlerPrograms_[i]));
    }
    if (readers_.size() < sources.size()) {
        readers_.resize(sources.size());
        for (std::size_t s = drivenBefore_.size(); s < sources.size(); ++s) {
            drivenBefore_.push_back(controls_.driven(static_cast<int>(s)));
        }
    }
    for (std::size_t s = 0; s < sources.size(); ++s) {
        const int source = static_cast<int>(s);
        const std::optional<CharacterRef> who = drivenNow(source, sources[s]);
        const prkos::input::ActionFrame f =
            source == sourceThatWaits_ ? gate_.pass(sources[s], actions_) : sources[s];
        const CharacterButtons k = readers_[s].read(f, actions_, who && who->kind == CharacterKind::Batter);
        if (readers_[s].throwPressed) {
            throwFrom(source);
        }
        if (!who || !has(*who) || commandSource(*who) != CommandSource::Player) {
            continue; // (a program commands it: never both)
        }
        if (readers_[s].respawnPressed) {
            toSpawn(*who);
        }
        if (who->kind == CharacterKind::Batter) {
            batter(who->index).buttons = k;
        } else {
            steerCrawler(static_cast<std::size_t>(who->index), k);
        }
    }
    for (auto& b : batters_) {
        b->intent = b->intentFor(b->buttons);
    }
}

// Whom a source drives in this frame, once its switch key is read.
std::optional<CharacterRef> Session::drivenNow(int source, const prkos::input::ActionFrame& keys) {
    const std::optional<CharacterRef> before = controls_.driven(source);
    if (keys.pressed(actions_.switchCharacter)) {
        controls_.switchNext(source);
    }
    const std::optional<CharacterRef> who = controls_.driven(source);
    if (source == sourceThatWaits_ && who != before) {
        gate_.close(keys);
    }
    // A change of character, by the switch or by a tool between two frames: nothing pressed for the one
    // or the other before it counts after it, and the player who comes ends a companion's own decisions.
    std::optional<CharacterRef>& last = drivenBefore_[static_cast<std::size_t>(source)];
    if (who != last) {
        if (who && last) {
            changePlaces(*last, *who);
        }
        for (const auto& changed : {last, who}) {
            if (changed && has(*changed) && commandSource(*changed) == CommandSource::Player) {
                dropPresses(*changed);
            }
        }
        if (who && has(*who) && commandSource(*who) == CommandSource::PuppetMaster) {
            commandByPlayer(*who);
        }
        last = who;
    }
    return who;
}

// Every Crawler of a source throws a seed to the batter nearest it.
void Session::throwFrom(int source) {
    for (const CharacterRef& c : controls_.owned(source)) {
        if (c.kind != CharacterKind::Crawler || c.index >= crawlerCount() || batters_.empty()) {
            continue;
        }
        const auto& at = crawler(c.index).pose().position;
        int target = 0;
        double nearest = 1e300;
        for (int i = 0; i < batterCount(); ++i) {
            const Vec2 p = batter(i).body.position;
            const double d = std::hypot(p.x - at.x, p.y - at.y);
            if (d < nearest) {
                nearest = d;
                target = i;
            }
        }
        throwSeed(c.index, target);
    }
}

void Session::stepCrawler(std::size_t index, double seconds) {
    const SessionTuning& T = *tuning_;
    crawlers_[index].fixedStep(seconds, crawlerButtons_[index], *arena_, T.crawler, T.batter.model,
                               T.batter.projection);
}

// The fixed steps that have come due. Each program's command belongs to one of them, including on frames
// with several.
double Session::runSteps(double dt) {
    const SessionTuning& T = *tuning_;
    // A long frame still visits every pose on the way, including a push-off, strike or roll that
    // starts between pictures. Interpolate the fractional tick too, so all samples are equally spaced.
    const double from = accumulator_ / STEP;
    accumulator_ += dt;
    const int steps = int((accumulator_ + 1e-12) / STEP);
    const double to = std::max(0., accumulator_ / STEP - steps);
    const double sampleSeconds = dt / std::max(steps, 1);
    for (int n = 1; n <= steps; ++n) {
        askPrograms();
        for (auto& b : batters_) {
            b->fixedStep(b->intent, level_, *arena_, STEP);
        }
        for (std::size_t c = 0; c < crawlers_.size(); ++c) {
            stepCrawler(c, STEP);
            crawlerButtons_[c].jumpPressed = false;
        }
        stepDepth();
        if (T.batter.layered && n < steps) {
            for (auto& b : batters_) {
                auto blend = b->blend;
                blend.alpha = std::lerp(from, to, double(n) / steps);
                b->advanceLayers(*arena_, {b->body, blend, T.batter.model, arena_->solid, sampleSeconds,
                                           b->intent.move, arena_->solidCellsPerUnit,
                                           batterOverlay(blend.drawn(b->body)), b->intent.walk});
            }
        }
        const std::size_t before = events_.size();
        for (int i = 0; i < batterCount(); ++i) {
            swingStep(i);
        }
        if (eachStep) {
            eachStep(STEP, std::span<const PlayEvent>(events_).subspan(before));
        }
        seeds_.step(STEP, *arena_, events_);
        accumulator_ = std::max(0.0, accumulator_ - STEP);
        ++stepCount_;
    }
    return sampleSeconds;
}

// Everyone between the last two steps, by the same fraction of a step.
void Session::poseAll(double dt, double sampleSeconds) {
    const double alpha = accumulator_ / STEP;
    seeds_.interpolate(alpha);
    for (int i = 0; i < batterCount(); ++i) {
        animateBatter(i, dt, sampleSeconds, alpha);
    }
    for (std::size_t c = 0; c < crawlers_.size(); ++c) {
        if (!crawlers_[c].state.hasPose) {
            stepCrawler(c, 0);
        }
        crawlers_[c].interpolate(alpha);
    }
}

// The seeds' hits: the plan's barrel since the last frame against the seeds' ways.
void Session::strikeAllSeeds(double dt) {
    const SessionTuning& T = *tuning_;
    for (int i = 0; i < batterCount(); ++i) {
        Batter& b = batter(i);
        const SeedStrikeWorld world{
            T.batter.swing,      T.shot,        T.timing, T.batter.swingSettings.seedTempo,
            T.batter.projection, arena_->solid, dt,       simSeconds_};
        struck_.clear();
        strikeSeeds(b, i, seeds_, world, events_, struck_);
        for (const std::uint32_t id : struck_) {
            for (auto& other : batters_) {
                other->help.lookAhead.invalidate();
                other->help.forgetLevels(id);
            }
        }
    }
    seeds_.removeGone(events_);
    seeds_.endFrame();
}

void replay(Session& session, std::span<const RecordedFrame> frames) {
    for (const RecordedFrame& f : frames) {
        if (f.handedOver) {
            session.handOver();
        }
        session.step(f.frameSeconds, f.sources);
    }
}

} // namespace seedAndSprocket::play
