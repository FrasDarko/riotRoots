#include "play/battingHelp.hpp"

#include "play/course.hpp"
#include "prkos/math/easing.hpp"
#include "prkos/strike/strike.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace seedAndSprocket::play {
namespace {
using prkos::math::Vec2;
using prkos::math::Vec3;
namespace biped = prkos::biped;
using prkos::math::clamp;
using prkos::math::smoothstep;
constexpr double D2R = std::numbers::pi / 180;
using State4 = std::array<double, 4>;

const std::array<Slider<MeetTuning>, 13> meetSliderTable = {{
    slider(&MeetTuning::nearUnits, "nearUnits", "On it within", 0, 100, 1, unitsPerMetre / 100, "cm"),
    slider(&MeetTuning::fadeUnits, "fadeUnits", "Faded out over", 0, 300, 1, unitsPerMetre / 100, "cm"),
    slider(&MeetTuning::leanDeg, "leanDeg", "Most turn by the bat's place", 0, 45, 1, 1, "°"),
    wholeSlider(&MeetTuning::iterations, "iterations", "Aim steps a frame", 1, 6, ""),
    slider(&MeetTuning::lookSeconds, "lookSeconds", "Looks ahead", 0.2, 2, 0.05, 1, "s"),
    slider(&MeetTuning::pastSeconds, "pastSeconds", "Looks back", 0, 1.5, 0.05, 1, "s"),
    slider(&MeetTuning::insideUnits, "insideUnits", "Reach inside", 0, 100, 1, unitsPerMetre / 100, "cm"),
    slider(&MeetTuning::outsideUnits, "outsideUnits", "Reach outside", 0, 100, 1, unitsPerMetre / 100, "cm"),
    slider(&MeetTuning::gapSeconds, "gapSeconds", "Gaps bridged", 0, 0.4, 0.01, 1, "s"),
    wholeSlider(&MeetTuning::envelopeAims, "envelopeAims", "Reach measured at aims", 2, 12, ""),
    slider(&MeetTuning::edgeDeg, "edgeDeg", "Beyond the aims", 0, 20, 1, 1, "°"),
    slider(&MeetTuning::backFromDeg, "backFromDeg", "Behind her from", 60, 180, 5, 1, "°"),
    slider(&MeetTuning::backGoneDeg, "backGoneDeg", "Gone behind her at", 60, 180, 5, 1, "°"),
}};

// (the prototype's sweepHit: the barrel's projection swept against a disc of `radius` moving from p0 to p1)
std::optional<Vec2> sweepHit(const biped::SwingBatPlan& e0, const biped::SwingBatPlan& e1, Vec2 p0, Vec2 p1,
                             double radius, const prkos::math::ObliqueProjection& projection) {
    prkos::strike::Striker bat{{e0.a, e0.b}, {e1.a, e1.b}, 0, 0, projection};
    prkos::strike::Target pod;
    pod.start = p0;
    pod.end = p1;
    pod.radius = radius;
    if (const auto c = prkos::strike::firstContact(bat, pod)) {
        return c->targetPoint;
    }
    return std::nullopt;
}

// The meet's answer about one strike plan against one seed's track. Prototype: `contact`'s result.
struct ContactResult {
    double D = 0;
    std::optional<double> u;
    std::optional<double> win;
    bool full = false;
    std::optional<double> Ta;
    std::optional<double> Tb;
    double Tc = 0;
    double thB = 0;
    double thC = 0;
    double offBy = 0; // how far the seed is from the meeting when the wait runs out (`far`)
    std::optional<double> uR;
};

} // namespace

std::span<const Slider<MeetTuning>> meetSliders() {
    return meetSliderTable;
}

double keyAim(const biped::SwingTuning& swing, bool up, bool down, bool sideways, bool onGround) {
    const auto& A = swing.aim;
    const int v = (down ? 1 : 0) - (up ? 1 : 0);
    return v < 0   ? (sideways ? A.fwdUp : A.up)
           : v > 0 ? (sideways   ? A.fwdDown
                      : onGround ? A.groundDown
                                 : A.down)
                   : A.fwd;
}

// ---- the look-ahead

void Track::start(const State4& before, const State4& now, double gravity) {
    states_.clear();
    states_.push_back(before);
    states_.push_back(now);
    gravity_ = gravity;
}

void LookAhead::prepare(std::uint64_t stepCount, std::uint64_t signature, double alpha, const HerSource& her,
                        const Seeds& seeds, prkos::collision::SolidQuery solid, double fixedStepSeconds) {
    seedSource_ = &seeds;
    solid_.emplace(solid);
    step_ = fixedStepSeconds;
    // (kept while no physics step runs and the keys stay: its a0 the frame's)
    if (valid_ && stepCount_ == stepCount && signature_ == signature) {
        alpha_ = alpha;
        her_.level = her.level;
        her_.model = her.model;
        her_.animator = her.animator;
        return;
    }
    valid_ = true;
    stepCount_ = stepCount;
    signature_ = signature;
    alpha_ = alpha;
    her_ = her;
    firstStep_ = true;
    const auto& b = her.body;
    herTrack_.start(
        {her.previousPosition.x, her.previousPosition.y, her.previousVelocity.x, her.previousVelocity.y},
        {b.position.x, b.position.y, b.velocity.x, b.velocity.y}, 0);
    seedCount_ = 0;
}

std::array<double, 4> LookAhead::her(double u) {
    return herTrack_.at(u, [&] {
        prkos::platformer::Intent in = her_.intent;
        if (!firstStep_) {
            in.jumpPressed = false;
            in.aerialPressed = false;
        }
        firstStep_ = false;
        const prkos::animator::BipedAnimator* anim = her_.animator;
        const auto walkCycle = [anim](double mps) { return anim->walkCycle(mps); };
        prkos::platformer::step(her_.body, step_, in, *her_.level, *her_.model, walkCycle);
        const auto& b = her_.body;
        return State4{b.position.x, b.position.y, b.velocity.x, b.velocity.y};
    });
}

LookAhead::SeedTrack& LookAhead::seedTrack(std::uint32_t id) {
    for (std::size_t i = 0; i < seedCount_; ++i) {
        if (seeds_[i].id == id) {
            return seeds_[i];
        }
    }
    // (made when first asked: from the seed as it is now - the state before its last step and after it)
    const Seed* s = seedSource_->find(id);
    if (seedCount_ == seeds_.size()) {
        seeds_.emplace_back();
    }
    SeedTrack& t = seeds_[seedCount_++];
    t.id = id;
    t.kind = s->kind;
    t.ball = s->ball;
    const auto& P = seedSource_->kinds().ball(s->kind);
    t.track.start(
        {s->previousPosition.x, s->previousPosition.y, s->previousVelocity.x, s->previousVelocity.y},
        {s->ball.position.x, s->ball.position.y, s->ball.velocity.x, s->ball.velocity.y}, P.gravity);
    return t;
}

std::array<double, 4> LookAhead::seed(std::uint32_t id, double u) {
    SeedTrack& t = seedTrack(id);
    return t.track.at(u, [&] {
        const auto& kinds = seedSource_->kinds();
        Seeds::fly(t.ball, step_, *solid_, kinds[t.kind], kinds.ball(t.kind));
        return State4{t.ball.position.x, t.ball.position.y, t.ball.velocity.x, t.ball.velocity.y};
    });
}

// ---- the memory

const double* MeetMemo::find(std::uint32_t seed) const {
    for (const auto& [id, aim] : aims) {
        if (id == seed) {
            return &aim;
        }
    }
    return nullptr;
}

void MeetMemo::set(std::uint32_t seed, double aim) {
    for (auto& [id, a] : aims) {
        if (id == seed) {
            a = aim;
            return;
        }
    }
    aims.emplace_back(seed, aim);
}

SeedMeetMemory& BattingHelp::remember(std::uint32_t seed) {
    for (SeedMeetMemory& m : memory) {
        if (m.seed == seed) {
            return m;
        }
    }
    memory.push_back({seed, std::nullopt, std::nullopt, std::nullopt});
    return memory.back();
}

void BattingHelp::forgetLevels(std::uint32_t seed) {
    for (SeedMeetMemory& m : memory) {
        if (m.seed == seed) {
            m.levels.reset();
            m.waitSeconds.reset();
        }
    }
}

void BattingHelp::forgetAllLevels() {
    for (SeedMeetMemory& m : memory) {
        m.levels.reset();
    }
}

void BattingHelp::dropGone(const Seeds& seeds) {
    std::erase_if(memory, [&](const SeedMeetMemory& m) { return seeds.find(m.seed) == nullptr; });
}

// ---- the meet

Meet BattingHelp::meet(const MeetWorld& W, const MeetQuery& q, const MeetOptions& opt) {
    const auto& A = W.swing.aim;
    const MeetTuning& M = W.meet;
    const Meet none{q.keyAimDeg, 0, 0, 0, std::nullopt, 0, std::nullopt};
    const biped::SwingState& st = q.state;
    if (!q.frame || !q.input.allowed ||
        (st.phase != biped::SwingPhase::Wind && st.phase != biped::SwingPhase::Off) || W.seeds.empty()) {
        return none;
    }
    LookAhead& LA = lookAhead;
    const biped::SwingFrame& fr = *q.frame;
    const int f = facingOf(fr);
    const double lo = W.onGround ? A.groundDown : A.down;
    const double hi = A.up;
    const double wait0 = W.timing.waitSeconds;
    const double h = q.frameSeconds;
    const double STEP = W.fixedStepSeconds;
    const double t0 = q.fromNowSeconds;
    const Vec2 R0 = q.drawnAt;
    const auto& proj = W.projection;
    const auto prj = [&](Vec3 v) { return proj.project(v); };

    // The reach's envelope: for MEET.env aims from the lowest to the highest the angle of the centre of
    // percussion at contact about her shoulders and its distance from them, as drawn - by angle.
    const std::vector<std::array<double, 2>>* envp = opt.reach;
    if (!envp) {
        envelope_.clear();
        for (int i = 0; i < M.envelopeAims; ++i) {
            const auto rp =
                biped::swingReleasePlan(W.swing, st, q.input, h, lo + (hi - lo) * i / (M.envelopeAims - 1));
            if (!rp) {
                continue;
            }
            const biped::SwingFrame F0 = batFrame(fr, {0, 0}, {0, 0});
            const auto& plan = rp->state.strike;
            const Vec3 cp = biped::swingPlanBat(W.body, W.swing, plan, plan.D + plan.Tc, F0).cop;
            const Vec2 P0 = prj(cp);
            const Vec2 C = prj(F0.C0);
            envelope_.push_back({angleAbout(cp, F0.C0, f, proj), std::hypot(P0.x - C.x, P0.y - C.y)});
        }
        std::stable_sort(envelope_.begin(), envelope_.end(),
                         [](const auto& a, const auto& b) { return a[0] < b[0]; });
        envp = &envelope_;
    }
    if (opt.keep) {
        reach = *envp;
    }
    const std::vector<std::array<double, 2>>& env = opt.keep ? reach : *envp;
    if (env.empty()) {
        return none;
    }
    const auto Rc = [&](double th) {
        if (th <= env[0][0]) {
            return env[0][1];
        }
        for (std::size_t i = 1; i < env.size(); ++i) {
            if (th <= env[i][0]) {
                const auto& a = env[i - 1];
                const auto& b = env[i];
                const double span = b[0] - a[0];
                return a[1] + (b[1] - a[1]) * (th - a[0]) / (span != 0 ? span : 1);
            }
        }
        return env.back()[1];
    };

    // A plan (its strike starting n updates on) against a seed's track.
    struct Geo {
        double T;
        State4 q;
        State4 p;
        Vec3 c;
        double d;
    };
    const auto contact = [&](const biped::StrikePlan& plan, int n, std::uint32_t seed, double gP, double Wt,
                             double dt0) {
        const double us = LA.a0() + (t0 + dt0 + (n - 1) * h) / STEP;
        // A running turn takes place before the approach. Only the additional
        // wait for a pitch is adjustable by the assist.
        const double Tc = q.input.setupSeconds + plan.Tc;
        const auto geo = [&](double T) {
            const double u = us + T / STEP;
            const State4 qh = LA.her(u);
            const State4 p = LA.seed(seed, u);
            const Vec3 c{fr.C0.x + qh[0] - R0.x, fr.C0.y + qh[1] - R0.y, fr.C0.z};
            const Vec2 pc = prj(c);
            return Geo{T, qh, p, c, std::hypot(p[0] - pc.x, p[1] - pc.y)};
        };
        const auto copAt = [&](const Geo& g, double D) {
            biped::StrikePlan pd = plan;
            pd.D = q.input.setupSeconds + D;
            return biped::swingPlanBat(W.body, W.swing, pd, g.T,
                                       batFrame(fr,
                                                {g.q[0] - R0.x - g.q[2] * g.T, g.q[1] - R0.y - g.q[3] * g.T},
                                                {g.q[2], g.q[3]}))
                .cop;
        };
        const Geo g0 = geo(Tc);
        const Vec2 pc0 = prj(g0.c);
        const Vec2 cp0 = prj(copAt(g0, 0));
        const double R0c = std::hypot(cp0.x - pc0.x, cp0.y - pc0.y);
        const auto front = [&](const Geo& g) {
            return std::abs(angleAbout({g.p[0], g.p[1], 0}, g.c, f, proj)) < M.backFromDeg;
        };
        std::optional<double> Ta;
        std::optional<double> Tb;
        const auto result = [&](double T, std::optional<double> u, std::optional<double> win, bool full) {
            const Geo g = geo(T);
            const double D = std::min(T - Tc, Wt);
            const Geo ga = T - Tc > Wt ? geo(Tc + Wt) : g;
            ContactResult r;
            r.D = D;
            r.u = u;
            r.win = win;
            r.full = full;
            r.Ta = Ta;
            r.Tb = Tb;
            r.Tc = Tc;
            r.thB = angleAbout({g.p[0], g.p[1], 0}, g.c, f, proj);
            r.thC = angleAbout(copAt(g, T - Tc), g.c, f, proj);
            r.offBy = std::hypot(ga.p[0] - g.p[0], ga.p[1] - g.p[1]);
            return r;
        };
        // (its way through her reach: how far inside it the seed is - units; < 0 out of it)
        const auto inB = [&](const Geo& g) {
            const double th = angleAbout({g.p[0], g.p[1], 0}, g.c, f, proj);
            const double R = Rc(th);
            const double w = g.d * D2R;
            return std::min({R + M.outsideUnits - g.d, g.d - (R - M.insideUnits),
                             (M.backFromDeg - std::abs(th)) * w, (env.back()[0] + M.edgeDeg - th) * w,
                             (th - env[0][0] + M.edgeDeg) * w});
        };
        const double Ts = Tc - M.pastSeconds;
        const int N = static_cast<int>(std::ceil((M.pastSeconds + M.lookSeconds) / STEP));
        std::optional<double> Tx;
        std::optional<double> Tl;
        double pT = 0;
        double pm = -1;
        std::optional<State4> pv;
        // (a stretch closed: the one met if not over before the earliest contact)
        const auto close = [&] {
            if (*Tx >= Tc) {
                Tb = Tx;
                return true;
            }
            Tl = Tx;
            Ta.reset();
            Tx.reset();
            return false;
        };
        for (int i = 0; i <= N; ++i) {
            const double T = Ts + i * STEP;
            const Geo g = geo(T);
            const double m = inB(g);
            // (a bounce since the last step: the stretch ends there, not bridged)
            const bool bnc = pv && std::abs(g.p[2] - (*pv)[2]) + std::abs(g.p[3] - (*pv)[3] - gP * STEP) > 20;
            if (bnc && Ta) {
                if (!Tx) {
                    Tx = pT;
                }
                if (close()) {
                    break;
                }
                Ta.reset();
                Tx.reset();
            }
            const auto Tz = [&] { return i && !bnc ? pT + STEP * pm / (pm - m) : T; };
            if (m >= 0 && (pm < 0 || bnc)) {
                if (!Ta) {
                    Ta = Tz();
                }
                Tx.reset();
            } else if (m < 0 && pm >= 0 && !bnc) {
                Tx = Tz();
            }
            if (Tx && Ta && (T - *Tx > M.gapSeconds || i == N) && close()) {
                break;
            }
            pT = T;
            pm = m;
            pv = g.p;
        }
        // (still in it at the scan's end: the window cut short, not whole)
        bool cut = false;
        if (Ta && !Tb && pm >= 0) {
            Tb = Ts + N * STEP;
            cut = true;
        }
        if (Ta && Tb) {
            const double uR = (Tc - *Ta + Wt) / (*Tb - *Ta + Wt);
            const double u = clamp(uR, 0, 1);
            ContactResult r = result(*Ta + u * (*Tb - *Ta), u, *Tb - *Ta + Wt, !cut);
            r.uR = uR;
            return r;
        }
        // (its way through her reach over just before the earliest contact: the latest of its window, at
        // once)
        if (Tl && Tc - *Tl < M.gapSeconds) {
            return result(Tc, 1.0, std::nullopt, false);
        }
        // (none: as far from her shoulders as the centre of percussion at contact - coming in, or going out,
        // in front; nearer than that already, at once; else the first such time behind her; else its nearest)
        // (the scan's [time, distance])
        auto& gs = scan_;
        gs.clear();
        gs.push_back({g0.T, g0.d});
        std::optional<double> Tf;
        std::optional<double> Tk;
        for (int i = 1; i * STEP <= M.lookSeconds + 1e-9 && !Tf; ++i) {
            const std::array<double, 2> a = gs[static_cast<std::size_t>(i - 1)];
            const Geo b = geo(Tc + i * STEP);
            gs.push_back({b.T, b.d});
            if ((a[1] - R0c) * (b.d - R0c) <= 0 && a[1] != b.d) {
                const double T = a[0] + (b.T - a[0]) * (a[1] - R0c) / (a[1] - b.d);
                if (front(geo(T))) {
                    Tf = T;
                } else if (!Tk) {
                    Tk = T;
                }
            }
        }
        std::optional<double> T = Tf;
        if (!T && g0.d <= R0c && gs.size() > 1 && gs[1][1] <= g0.d) {
            T = Tc;
        }
        if (!T) {
            T = Tk;
        }
        if (!T) {
            std::size_t bi = 0;
            for (std::size_t i = 1; i < gs.size(); ++i) {
                if (std::abs(gs[i][1] - R0c) < std::abs(gs[bi][1] - R0c)) {
                    bi = i;
                }
            }
            T = gs[bi][0];
            if (bi > 0 && bi + 1 < gs.size()) {
                const auto e = [&](const std::array<double, 2>& g) { return std::abs(g[1] - R0c); };
                const auto& a = gs[bi - 1];
                const auto& b = gs[bi + 1];
                const double cv = e(a) - 2 * e(gs[bi]) + e(b);
                if (cv > 1e-9) {
                    *T += clamp((e(a) - e(b)) / (2 * cv), -0.5, 0.5) * STEP;
                }
            }
        }
        return result(*T, std::nullopt, std::nullopt, false);
    };

    // A seed's window, winding up on: every 3 frames from now the strike a release then would make, against
    // its way through her reach -> its profile [t, Tc - Ta, Tc - Tb] while that release has a way to meet.
    const auto winProfile = [&](double aim, std::uint32_t seed, double gP, double Wt) {
        biped::SwingState s1 = st;
        biped::SwingInput i1 = q.input;
        i1.aim = aim;
        i1.held = true;
        i1.delaySeconds = 0;
        std::vector<WindowSample> P;
        double t = 0;
        if (s1.phase == biped::SwingPhase::Off) {
            s1.held = false;
            biped::swingUpdate(W.swing, s1, i1, h);
            t = h;
        }
        for (int j = 0; j * h < 1 && s1.phase == biped::SwingPhase::Wind; ++j) {
            if (j % 3 == 0) {
                const auto r = biped::swingReleasePlan(W.swing, s1, i1, h, aim);
                std::optional<ContactResult> c;
                if (r) {
                    c = contact(r->state.strike, r->frames, seed, gP, Wt, t);
                }
                if (c && c->uR) {
                    P.push_back({t, c->Tc - *c->Ta, c->Tc - *c->Tb});
                } else if (!P.empty()) {
                    break;
                }
            }
            biped::swingUpdate(W.swing, s1, i1, h);
            t += h;
        }
        return P;
    };

    Meet best = none;
    const Seed* bestSeed = nullptr;
    for (const Seed& b : W.seeds) {
        if (b.ball.atRest || b.ball.rolling) {
            if (opt.keep) {
                remember(b.id).aimDeg.reset();
            }
            continue;
        }
        const double gP = W.kinds.ball(b.kind).gravity;
        SeedMeetMemory& mem = remember(b.id);
        // (secant steps: the contact's angle turns 0.5-1.3 deg a degree of the aim)
        const double* memo = opt.memo ? opt.memo->find(b.id) : nullptr;
        double al = clamp(memo ? *memo : mem.aimDeg ? *mem.aimDeg : st.aim, lo, hi);
        double k = 0;
        std::optional<double> a0;
        double c0 = 0;
        const int its = opt.iterations != 0 ? opt.iterations : M.iterations;
        for (int it = 0; it < its; ++it) {
            const auto rp = biped::swingReleasePlan(W.swing, st, q.input, h, al);
            // (a swing fading out strikes at its own aim: nothing to steer)
            if (!rp || std::abs(rp->state.strike.frame - al) > 0.5) {
                k = 0;
                break;
            }
            const ContactResult m = contact(rp->state.strike, rp->frames, b.id, gP,
                                            mem.waitSeconds ? *mem.waitSeconds : wait0, 0);
            k = (1 - smoothstep((m.offBy - M.nearUnits) / M.fadeUnits)) *
                (1 - smoothstep((std::abs(m.thB) - M.backFromDeg) / (M.backGoneDeg - M.backFromDeg)));
            const double sl = a0 && std::abs(al - *a0) > 0.05 ? clamp((m.thC - c0) / (al - *a0), 0.3, 3) : 1;
            a0 = al;
            c0 = m.thC;
            al = clamp(al + wrapDeg(m.thB - m.thC) / sl, lo, hi);
        }
        if (opt.keep) {
            mem.aimDeg = al;
        }
        if (opt.memo) {
            opt.memo->set(b.id, al);
        }
        if (k > best.k) {
            best = {q.keyAimDeg + (al - q.keyAimDeg) * k, 0, k, b.id, std::nullopt, 0, std::nullopt};
            bestSeed = &b;
        }
    }
    // The wait for the strike the update would start - at the aim its spring will have then - and its level.
    if (best.k > 0 && !opt.aimOnly) {
        biped::SwingInput in = q.input;
        in.aim = best.aimDeg;
        if (const auto rp = biped::swingReleasePlan(W.swing, st, in, h)) {
            const Seed& b = *bestSeed;
            const double gP = W.kinds.ball(b.kind).gravity;
            SeedMeetMemory& mem = remember(b.id);
            ContactResult m = contact(rp->state.strike, rp->frames, b.id, gP,
                                      mem.waitSeconds ? *mem.waitSeconds : wait0, 0);
            // (the levels and the seed's wait: planned on its first whole window - whichever asks first, the
            // game or a prediction - and kept till a hit)
            if (!mem.levels && m.full) {
                const std::vector<WindowSample> P = winProfile(best.aimDeg, b.id, gP, wait0);
                const double pass = *m.Tb - *m.Ta;
                const LevelPlan L = planLevels(W.timing, P, pass);
                mem.levels = L.levels;
                mem.waitSeconds = L.waitSeconds;
                lastWindow = WindowStat{P.size() > 1 ? P : std::vector<WindowSample>{}, pass};
                if (L.waitSeconds != wait0) {
                    m = contact(rp->state.strike, rp->frames, b.id, gP, L.waitSeconds, 0);
                }
            }
            const int n = mem.levels ? *mem.levels : (W.timing.levels != 0 ? W.timing.levels : 3);
            best.delaySeconds = m.D * best.k;
            best.u = m.u;
            best.levels = n;
            best.level = levelAt(m.u, n, W.timing.discrete);
        }
    }
    return best;
}

// ---- the prediction

const Prediction* BattingHelp::predict(const MeetWorld& W, const biped::SwingState& st,
                                       const biped::SwingInput& inp, const Meet& gameMeet, double keyAimDeg,
                                       double frameSeconds, Vec2 R0, double timeScale, double realMs,
                                       int batter, std::vector<PlayEvent>& events) {
    prediction.reset();
    const std::optional<Mono> M0 = mono_;
    mono_.reset();
    const auto* frp = st.bodyFrame ? &*st.bodyFrame : nullptr;
    if ((st.phase != biped::SwingPhase::Wind && st.phase != biped::SwingPhase::Off) || !frp || !inp.allowed ||
        W.seeds.empty()) {
        return nullptr;
    }
    const biped::SwingFrame& fr = *frp;
    const double STEP = W.fixedStepSeconds;
    // (nR: the frames before the first that sees the key change - the first at or after the reaction time)
    const double h = frameSeconds > 0 ? frameSeconds : STEP;
    const int nR =
        std::max(0, static_cast<int>(std::ceil(leadMs(W.timing) / 1000 * timeScale / h - 1e-6)) - 1);
    if (st.phase == biped::SwingPhase::Off && !(gameMeet.k > 0)) {
        bool seedNear = false;
        for (const Seed& b : W.seeds) {
            if (std::hypot(b.drawnPosition.x - R0.x, b.drawnPosition.y - R0.y) <
                60 + std::hypot(b.ball.velocity.x, b.ball.velocity.y) * nR * h) {
                seedNear = true;
                break;
            }
        }
        if (!seedNear) {
            return nullptr;
        }
    }
    const bool winding = st.phase == biped::SwingPhase::Wind;
    // (winding up: held for the lead, then released; with the swing out a tap - pressed, released after)
    const auto key = [&](int j) { return winding ? j < nR : j == nR; };
    biped::SwingState s = st;
    memo_.aims.clear();
    const auto mode = inp.mode ? *inp.mode : W.swing.mode;
    const double charge = inp.chargeSeconds != 0 ? inp.chargeSeconds : W.swing.charge;
    // (mode press: released before the charge is full, the strike comes by itself once it is)
    const bool press = mode == biped::SwingTuning::Mode::Press;
    const int count =
        (winding ? nR + 1 : nR + 2) + (press ? int(std::ceil(std::max(0.05, charge) / h)) + 1 : 0);
    Meet mtS;
    int n0 = 0;
    for (int j = 0; j < count; ++j) {
        // (the whole meet where the update may strike: the release, or a full charge in modes jump and press)
        const bool full =
            j == count - 1 || (s.phase == biped::SwingPhase::Wind &&
                               (press ? !key(j) : key(j) && mode == biped::SwingTuning::Mode::Jump) &&
                               s.c + h / std::max(0.05, charge) >= 1);
        MeetOptions o;
        o.memo = &memo_;
        if (!full) {
            o.iterations = 1;
            o.aimOnly = true;
            o.reach = &reach;
        }
        const Meet mt = meet(W, {s, keyAimDeg, inp, h, &fr, R0, (j + 1) * h}, o);
        if (key(j) && s.phase == biped::SwingPhase::Off) {
            s.held = false;
        }
        biped::SwingInput in = inp;
        in.held = key(j);
        in.aim = mt.aimDeg;
        in.delaySeconds = mt.delaySeconds;
        biped::swingUpdate(W.swing, s, in, h);
        // (mode jump: at a full charge it strikes by itself, maybe before the release)
        if (s.phase == biped::SwingPhase::Strike) {
            mtS = mt;
            n0 = j + 1;
            break;
        }
    }
    if (s.phase != biped::SwingPhase::Strike) {
        return nullptr;
    }
    LookAhead& LA = lookAhead;
    biped::SwingState plan = s;
    const auto uOf = [&](int n) { return LA.a0() + n * h / STEP; };
    // (the frame n frames on, the strike (n - n0) h s in)
    const auto frameAt = [&](int n) {
        const State4 q = LA.her(uOf(n));
        const double t = (n - n0) * h;
        return batFrame(fr, {q[0] - R0.x - q[2] * t, q[1] - R0.y - q[3] * t}, {q[2], q[3]});
    };
    // (on the ground the strike's first frame shortens its follow-through as the pose will)
    if (W.onGround && st.airK.value_or(0) < 0.5) {
        biped::swingGroundPlan(W.body, W.swing, plan.strike, frameAt(n0), LA.her(uOf(n0))[1], W.projection);
    }
    auto& seq = strikeSteps_;
    seq.clear();
    seq.push_back({0, plan.w, frameAt(n0)});
    {
        biped::SwingState sq = plan;
        biped::SwingInput inq = inp;
        inq.held = false;
        for (int n = n0 + 1; n < n0 + 600; ++n) {
            biped::swingUpdate(W.swing, sq, inq, h);
            if (sq.phase != biped::SwingPhase::Strike) {
                break;
            }
            seq.push_back({sq.t, sq.w, frameAt(n)});
        }
    }
    const TimingTuning& T = W.timing;
    std::optional<Prediction> P;
    for (const Seed& b0 : W.seeds) {
        const SeedKind& kind = W.kinds[b0.kind];
        const double rad = kind.sizeCm / 8 + W.shot.barrelRadius + W.shot.reachCm * 0.25;
        biped::SwingBatPlan e0 = biped::swingPlanBat(W.body, W.swing, plan.strike, 0, seq[0].frame);
        State4 p0 = LA.seed(b0.id, uOf(n0));
        for (std::size_t i = 1; i < seq.size(); ++i) {
            const int n = n0 + static_cast<int>(i);
            const StrikeStep& S1 = seq[i];
            const biped::SwingBatPlan e1 = biped::swingPlanBat(W.body, W.swing, plan.strike, S1.t, S1.frame);
            const State4 p1 = LA.seed(b0.id, uOf(n));
            const auto hit = e1.active && S1.w >= W.shot.hitWeight
                                 ? sweepHit(e0, e1, {p0[0], p0[1]}, {p1[0], p1[1]}, rad, W.projection)
                                 : std::nullopt;
            if (hit) {
                if (!P || S1.t < P->strikeSeconds) {
                    // (uS: the place drawn - discrete aiming with mid half a level before the release's; the
                    // way lit never steps back within a window)
                    const bool met = mtS.k > 0 && mtS.seed == b0.id && mtS.u.has_value();
                    const bool dis = T.discrete;
                    const std::optional<double> uS =
                        met ? std::optional(*mtS.u - (dis && T.mid ? 0.5 / mtS.levels : 0)) : std::nullopt;
                    const bool same = met && M0 && M0->seed == b0.id && M0->levels == mtS.levels &&
                                      M0->tap == (st.phase == biped::SwingPhase::Off);
                    std::optional<int> j;
                    if (met && dis) {
                        j = std::max(same ? M0->index : 0,
                                     std::min(mtS.levels - 1,
                                              static_cast<int>(std::floor(clamp(*uS, 0, 1) * mtS.levels))));
                    }
                    std::optional<double> lv;
                    if (met) {
                        lv = dis ? std::optional<double>(levelsOf(mtS.levels)[static_cast<std::size_t>(*j)])
                                 : levelAt(mtS.u, mtS.levels, false);
                    }
                    const Vec3 c{S1.frame.C0.x + S1.frame.v.x * S1.t, S1.frame.C0.y + S1.frame.v.y * S1.t,
                                 S1.frame.C0.z + 0};
                    const double vHer = S1.frame.v.x / 25;
                    const double vPod = std::hypot(p1[2], p1[3]) / 25;
                    const ShotRules rules{W.body,      W.swing, W.shot, W.timing, W.tempo, kind.batEfficiency,
                                          W.projection};
                    const Shot sh = shot(rules, plan.strike, fr, *hit, c, vHer, vPod, lv);
                    Prediction pr;
                    pr.seed = b0.id;
                    pr.at = *hit;
                    pr.strikeSeconds = S1.t;
                    pr.speed = sh.speed;
                    pr.direction = sh.direction;
                    pr.level = sh.level;
                    pr.u = met ? mtS.u : std::nullopt;
                    pr.uShown = uS;
                    pr.dim = dis && met && *uS < 0 && !same;
                    if (met) {
                        pr.levels = mtS.levels;
                    }
                    pr.facing = facingOf(fr);
                    pr.charge = plan.strike.cS;
                    pr.herMps = vHer;
                    pr.seedMps = vPod;
                    pr.delaySeconds = plan.strike.D;
                    pr.tap = st.phase == biped::SwingPhase::Off;
                    pr.leadSeconds = n0 * h;
                    if (dis) {
                        const auto nb = prkos::ballistics::makeBall(
                            *hit, {sh.direction.x * sh.speed * 25, sh.direction.y * sh.speed * 25});
                        pr.path = prkos::ballistics::predictPath(nb, W.shot.pathSeconds, STEP, W.solid,
                                                                 W.kinds.ball(b0.kind), W.shot.pathBounces);
                    }
                    P = std::move(pr);
                }
                break;
            }
            e0 = e1;
            p0 = p1;
        }
    }
    prediction = std::move(P);
    // (discrete aiming's: the way lit kept within a window, the other ways' sketches, the click)
    if (!T.discrete) {
        return prediction ? &*prediction : nullptr;
    }
    Prediction* pr = prediction ? &*prediction : nullptr;
    if (pr && pr->levels && !pr->dim) {
        const auto L = levelsOf(*pr->levels);
        int index = -1;
        for (std::size_t i = 0; i < L.size(); ++i) {
            if (L[i] == pr->level) {
                index = static_cast<int>(i);
                break;
            }
        }
        mono_ = Mono{pr->seed, *pr->levels, pr->tap, index};
    }
    if (pr && pr->levels && *pr->levels > 1 && T.ghosts) {
        const Seed* b = nullptr;
        for (const Seed& s2 : W.seeds) {
            if (s2.id == pr->seed) {
                b = &s2;
            }
        }
        const ShotRules rules{W.body,      W.swing, W.shot, W.timing, W.tempo, W.kinds[b->kind].batEfficiency,
                              W.projection};
        for (const int k : levelsOf(*pr->levels)) {
            if (!pr->dim && k == pr->level) {
                continue;
            }
            const Vec2 d = shotDirection(rules, k, pr->facing);
            const double v = shotSpeed(rules, d, pr->charge, pr->herMps, pr->seedMps);
            pr->ghosts.push_back({static_cast<double>(k),
                                  prkos::ballistics::predictPath(
                                      prkos::ballistics::makeBall(pr->at, {d.x * v * 25, d.y * v * 25}), 0.6,
                                      STEP, W.solid, W.kinds.ball(b->kind), 1)});
        }
    }
    // (the click: a tick as the way drawn changes, for the seed the meet aims at - none within 40 ms of the
    // last)
    if (pr && pr->levels) {
        if (pr->dim) {
            tick_.seed = pr->seed;
            tick_.level.reset();
        } else {
            if (pr->seed == tick_.seed && tick_.level != pr->level && T.click && realMs - tick_.atMs > 40) {
                tick_.atMs = realMs;
                events.push_back(
                    {PlayEvent::Kind::WayChanged, batter, pr->seed, 0, pr->at, pr->speed, pr->level});
            }
            tick_.seed = pr->seed;
            tick_.level = pr->level;
        }
    }
    return pr;
}

} // namespace seedAndSprocket::play
