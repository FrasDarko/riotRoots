#include "puppetMaster/measurement.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <optional>

namespace seedAndSprocket::puppetMaster {
namespace {
using play::CharacterButtons;
using prkos::math::Vec2;
using prkos::platformer::Body;
using prkos::profile::Measure;

constexpr double stepSeconds = prkos::platformer::fixedStepSeconds;
constexpr double perMetre = play::unitsPerMetre;
constexpr play::CharacterRef her{play::CharacterKind::Batter, 0};

// The courses, units: a floor to the end, one that ends at an edge over nothing, and one with a wall.
constexpr double courseWidth = 4400, courseHeight = 1400, floorY = 800;
constexpr double edgeX = 2400;
constexpr double wallX = 2400;

// No experiment runs longer, seconds.
constexpr double settleSeconds = 1, runSeconds = 8, brakeSeconds = 8, flightSeconds = 12;
/// A speed is steady while it stays within this share of itself; what counts as at speed and as stopped.
constexpr double steadyShare = 1e-3, atSpeedShare = .95, stoppedShare = .05;
/// Steps in a row that must agree before a state counts.
constexpr int agreeing = 3;

play::Course courseOf(std::vector<std::vector<Vec2>> polygons) {
    play::Course c;
    c.width = courseWidth;
    c.height = courseHeight;
    c.polygons = std::move(polygons);
    c.spawns.batters = {{courseWidth / 2, floorY - 1}};
    return c;
}

std::vector<Vec2> box(double left, double right, double top, double bottom) {
    return {{left, top}, {right, top}, {right, bottom}, {left, bottom}};
}

/// The courses and what every session of the experiments borrows.
struct Laboratory {
    explicit Laboratory(const play::SessionTuning& t) : tuning(t) {}
    const play::SessionTuning& tuning;
    play::CourseMap floor{courseOf({box(0, courseWidth, floorY, courseHeight)})};
    play::CourseMap edge{courseOf({box(0, edgeX, floorY, courseHeight)})};
    play::CourseMap wall{
        courseOf({box(0, courseWidth, floorY, courseHeight), box(wallX, wallX + 100, 0, floorY)})};
    play::SeedBehaviours behaviours;
    play::SeedKinds kinds{behaviours};
    std::uint64_t steps = 0;
};

/// One experiment: the batter alone on a course, standing, commanded step by step.
class Trial {
public:
    Trial(Laboratory& lab, const play::CourseMap& course, double x)
        : lab_(lab), arena_(course.arena()),
          session_(arena_, lab.tuning, lab.kinds, lab.behaviours,
                   {.batters = 0, .crawlers = 0, .sources = 0, .experiment = true}) {
        session_.addBatter(Vec2{x, floorY - 1});
        session_.commandBy(her, play::CommandSource::Test,
                           [this](const play::CommandMoment&) { return asked_; });
    }
    /// Standing still on the ground for three steps.
    bool settle() {
        int still = 0;
        for (double t = 0; t < settleSeconds && still < agreeing; t += stepSeconds) {
            step({});
            still = body().onGround && body().velocity.x == 0 ? still + 1 : 0;
        }
        return still == agreeing;
    }
    void step(const CharacterButtons& buttons) {
        asked_ = buttons;
        session_.step(stepSeconds, {});
        ++lab_.steps;
    }
    const Body& body() const {
        return session_.batter(0).body;
    }

private:
    Laboratory& lab_;
    play::Arena arena_;
    play::Session session_;
    CharacterButtons asked_;
};

/// A run from standing, until the speed holds.
struct Run {
    double speed = 0;             ///< Units a second.
    double toSpeed = 0;           ///< Units to 95 % of it.
    double untilSteady = 0;       ///< Units until it held.
    std::optional<double> toStop; ///< Units from letting go to under 5 %.
};

/// Empty when the speed never holds.
std::optional<Run> run(Laboratory& lab, bool walk, bool brake) {
    Trial trial(lab, lab.floor, 200);
    if (!trial.settle()) {
        return std::nullopt;
    }
    const double from = trial.body().position.x;
    const CharacterButtons ahead{.right = true, .walk = walk};
    // The whole run first: a speed curve may rest on the way up.
    std::vector<Vec2> states; // x, speed
    for (double t = 0; t < runSeconds && trial.body().position.x < courseWidth * .7; t += stepSeconds) {
        trial.step(ahead);
        states.push_back({trial.body().position.x, trial.body().velocity.x});
    }
    Run out;
    out.speed = states.back().y;
    const auto first = [&](auto&& holds) -> std::optional<double> {
        int held = 0;
        for (std::size_t i = 0; i < states.size(); ++i) {
            held = holds(states[i].y) ? held + 1 : 0;
            if (held == agreeing) {
                return states[i + 1 - agreeing].x - from;
            }
        }
        return std::nullopt;
    };
    const auto steady = [&](double v) { return std::abs(v - out.speed) <= steadyShare * out.speed; };
    if (!(out.speed > 0) || states.size() < agreeing ||
        !std::all_of(states.end() - agreeing, states.end(), [&](Vec2 s) { return steady(s.y); })) {
        return std::nullopt;
    }
    out.untilSteady = *first(steady);
    out.toSpeed = *first([&](double v) { return v >= atSpeedShare * out.speed; });
    if (brake) {
        const double letGo = trial.body().position.x;
        // Under 5 % and never over it again: the first of the steps it stays so from.
        for (double t = 0; t < brakeSeconds; t += stepSeconds) {
            trial.step({});
            if (std::abs(trial.body().velocity.x) > stoppedShare * out.speed) {
                out.toStop.reset();
            } else if (!out.toStop) {
                out.toStop = trial.body().position.x - letGo;
            }
            if (trial.body().velocity.x == 0 && out.toStop) {
                break;
            }
        }
    }
    return out;
}

/// A flight from the last step on the ground (or the wall) on.
struct Flight {
    std::vector<Vec2> points; ///< Metres from there: along, up.
    double rise = 0;
    std::optional<double> distance; ///< Along, where it comes down through the height it left from.
    double seconds = 0;             ///< Until there.
    int jumps = 0;                  ///< The most made since the ground.
    int wallJumps = 0;              ///< Off a wall.
};

/// How far along the flight comes down through `dy` after its highest point; empty where it does not.
std::optional<double> comesDownAt(const std::vector<Vec2>& points, double dy) {
    const auto highest =
        std::max_element(points.begin(), points.end(), [](Vec2 a, Vec2 b) { return a.y < b.y; });
    for (auto p = highest; p != points.end() && p + 1 != points.end(); ++p) {
        const Vec2 a = *p, b = *(p + 1);
        if (a.y >= dy && b.y < dy) {
            return a.x + (b.x - a.x) * (a.y - dy) / (a.y - b.y);
        }
    }
    return std::nullopt;
}

/// Follow a flight that begins with the next step.
/// @param command What is asked in step n of it.
/// @param way +1: along is to the right.
/// @param downTo Metres: it is followed down to here, once it has been back at 0.
Flight fly(Trial& trial, const std::function<CharacterButtons(int, const Body&)>& command, double way,
           double downTo) {
    const Vec2 from = trial.body().position;
    const int wallJumpsBefore = trial.body().wallJumpCount;
    Flight out;
    out.points.push_back({0, 0});
    for (int n = 0; n * stepSeconds < flightSeconds; ++n) {
        trial.step(command(n, trial.body()));
        const Body& b = trial.body();
        const Vec2 before = out.points.back();
        const Vec2 now{way * (b.position.x - from.x) / perMetre, (from.y - b.position.y) / perMetre};
        out.points.push_back(now);
        out.rise = std::max(out.rise, now.y);
        if (!b.onGround) {
            out.jumps = std::max(out.jumps, b.jumpsMade);
        }
        out.wallJumps = b.wallJumpCount - wallJumpsBefore;
        // (the floor stops her within a unit of the height she stood at: that is back at it, too)
        const bool landed = b.onGround && n > 0;
        const bool through = b.velocity.y > 0 && now.y < 0;
        if (!out.distance && (through || landed)) {
            const double share = before.y > now.y ? std::clamp(before.y / (before.y - now.y), 0., 1.) : 1.;
            out.distance = before.x + (now.x - before.x) * share;
            out.seconds = (n + share) * stepSeconds;
        }
        if (landed || (out.distance && now.y <= downTo)) {
            break;
        }
        if (b.position.x < 50 || b.position.x > courseWidth - 50) {
            out.distance.reset(); // it reached the end of the course: no result
            break;
        }
    }
    return out;
}

/// The jump held, a second press at step `again` (0: none) after a step with the button up.
CharacterButtons jumping(int n, int again, bool right) {
    const bool up = again > 0 && n == again - 1;
    return {.right = right, .jumpHeld = !up, .jumpPressed = n == 0 || (again > 0 && n == again)};
}

/// A held jump over the edge from a full run.
/// @param again The step of the second press, 0: none.
std::optional<Flight> runningJump(Laboratory& lab, const Run& speed, int again, double downTo) {
    Trial trial(lab, lab.edge, edgeX - speed.untilSteady - 2 * perMetre);
    if (!trial.settle()) {
        return std::nullopt;
    }
    // The press in the last step that begins with her middle over the floor.
    const double stride = speed.speed * stepSeconds;
    for (double t = 0; trial.body().position.x + stride < edgeX; t += stepSeconds) {
        if (t > runSeconds || !trial.body().onGround) {
            return std::nullopt;
        }
        trial.step({.right = true});
    }
    return fly(trial, [again](int n, const Body&) { return jumping(n, again, true); }, 1, downTo);
}

std::optional<Flight> standingJump(Laboratory& lab, bool along, double downTo) {
    Trial trial(lab, lab.edge, edgeX - 1);
    if (!trial.settle()) {
        return std::nullopt;
    }
    return fly(trial, [along](int n, const Body&) { return jumping(n, 0, along); }, 1, downTo);
}

/// A jump straight up, held for `held` steps.
std::optional<Flight> uprightJump(Laboratory& lab, int held, int again) {
    Trial trial(lab, lab.floor, 1000);
    if (!trial.settle()) {
        return std::nullopt;
    }
    return fly(
        trial,
        [held, again](int n, const Body&) {
            return n < held ? jumping(n, again, false) : CharacterButtons{};
        },
        1, 0);
}

/// Off a wall she slides down, the button held, away from it.
std::optional<Flight> wallJump(Laboratory& lab) {
    const double half = lab.tuning.batter.model.params.width / 2;
    Trial trial(lab, lab.wall, wallX - half - 2);
    if (!trial.settle()) {
        return std::nullopt;
    }
    for (int n = 0; !trial.body().wallSliding; ++n) {
        if (n * stepSeconds > flightSeconds || (n > 2 && trial.body().onGround)) {
            return std::nullopt;
        }
        trial.step(jumping(n, 0, true));
    }
    trial.step({.right = true}); // the button up
    if (!trial.body().wallSliding) {
        return std::nullopt;
    }
    return fly(
        trial,
        [](int n, const Body&) {
            return CharacterButtons{.left = true, .jumpHeld = true, .jumpPressed = n == 0};
        },
        -1, 0);
}

/// @brief The moment of the second press that makes the most of `score`: every fourth step first, then the
/// steps around the best.
std::optional<Flight> bestSecondPress(int steps, const std::function<std::optional<Flight>(int)>& attempt,
                                      const std::function<double(const Flight&)>& score) {
    std::optional<Flight> best;
    int at = 0;
    const auto consider = [&](int again) {
        auto flight = attempt(again);
        if (flight && flight->jumps >= 2 && flight->distance && (!best || score(*flight) > score(*best))) {
            best = std::move(flight);
            at = again;
        }
    };
    constexpr int stride = 4;
    for (int again = 2; again <= steps; again += stride) {
        consider(again);
    }
    for (int again = std::max(2, at - stride + 1), last = std::min(steps, at + stride - 1);
         best && again <= last; ++again) {
        consider(again);
    }
    return best;
}

const char* const notSettled = "she did not come to rest before the experiment";
} // namespace

bool Analysis::complete() const {
    return std::all_of(results.begin(), results.end(), [](const Result& r) {
        return !prkos::profile::info(r.measure).required || r.outcome == Outcome::Measured;
    });
}

Analysis analyse(const play::SessionTuning& tuning) {
    Analysis out;
    for (const auto& m : prkos::profile::measures()) {
        out.results[static_cast<std::size_t>(m.measure)].measure = m.measure;
    }
    const auto measured = [&](Measure m, double value, std::string note) {
        out.results[static_cast<std::size_t>(m)] = {m, Outcome::Measured, value, std::move(note)};
        out.profile.set(m, value);
    };
    const auto none = [&](std::initializer_list<Measure> list, Outcome outcome, const std::string& note) {
        for (const Measure m : list) {
            out.results[static_cast<std::size_t>(m)] = {m, outcome, 0, note};
        }
    };
    const auto trace = [&](std::string_view name, const Flight& flight) {
        out.traces.push_back({name, flight.points});
    };
    Laboratory lab(tuning);

    measured(Measure::H, prkos::biped::defaultBodySpec().statureCm / 100, "the stature of her body");
    measured(Measure::W, tuning.batter.model.params.width / perMetre, "her collision box, standing");
    none({Measure::GRX, Measure::GRY}, Outcome::Unavailable, "the controller has no ledge grab");

    // Along the ground.
    if (const auto walk = run(lab, true, false)) {
        measured(Measure::WS, walk->speed / perMetre, "on a level floor");
    } else {
        none({Measure::WS}, Outcome::Failed, "the speed did not hold in 8 s");
    }
    const auto full = run(lab, false, true);
    if (!full) {
        none({Measure::RS, Measure::AD, Measure::BD, Measure::JD, Measure::JT, Measure::DJD}, Outcome::Failed,
             "the running speed did not hold in 8 s");
    } else {
        measured(Measure::RS, full->speed / perMetre, "on a level floor");
        measured(Measure::AD, full->toSpeed / perMetre, "from standing to 95 % of RS");
        if (full->toStop) {
            measured(Measure::BD, *full->toStop / perMetre, "from letting go to under 5 % of RS");
        } else {
            none({Measure::BD}, Outcome::Failed, "she did not stop in 8 s");
        }
    }

    // Straight up.
    constexpr int forever = 1 << 20;
    const auto high = uprightJump(lab, forever, 0);
    if (high && high->jumps > 0 && high->distance && high->rise > 0) {
        measured(Measure::JH, high->rise, "from standing, the button held");
        trace("Jump, held", *high);
        const auto tap = uprightJump(lab, 1, 0);
        if (tap && tap->jumps > 0 && tap->distance) {
            measured(Measure::MJH, tap->rise, "the button down for one step");
            trace("Jump, shortest", *tap);
        } else {
            none({Measure::MJH}, Outcome::Failed, "a press of one step gave no jump");
        }
        const auto twice = bestSecondPress(
            static_cast<int>(high->seconds / stepSeconds),
            [&](int again) { return uprightJump(lab, forever, again); },
            [](const Flight& f) { return f.rise; });
        if (twice) {
            measured(Measure::DJH, twice->rise, "the highest over every moment of the second press");
            trace("Double jump, highest", *twice);
        } else {
            none({Measure::DJH}, Outcome::Unavailable, "a second press in the air starts no jump");
        }
    } else {
        none({Measure::JH, Measure::MJH, Measure::DJH}, Outcome::Failed,
             high ? "the press gave no jump that came down again in 12 s" : notSettled);
    }

    // Along and up.
    const double rise = out.profile[Measure::JH].value_or(0);
    if (full) {
        const auto jump = runningJump(lab, *full, 0, -.55 * rise);
        if (jump && jump->jumps > 0 && jump->distance && *jump->distance > 0) {
            measured(Measure::JD, *jump->distance, "from a full run, held, at the height it left from");
            measured(Measure::JT, jump->seconds, "of the same flight");
            trace("Running jump", *jump);
            for (const double share : {-.5, -.25, 0., .25, .5, .75, .9}) {
                const double dy = share * rise;
                if (dy == 0) {
                    out.profile.jumpReachByHeight.push_back({0, *jump->distance});
                } else if (const auto dx = comesDownAt(jump->points, dy)) {
                    out.profile.jumpReachByHeight.push_back({dy, *dx});
                }
            }
            const auto twice = bestSecondPress(
                static_cast<int>(jump->seconds / stepSeconds),
                [&](int again) { return runningJump(lab, *full, again, 0); },
                [](const Flight& f) { return *f.distance; });
            if (twice) {
                measured(Measure::DJD, *twice->distance,
                         "the farthest over every moment of the second press");
                trace("Double jump, farthest", *twice);
            } else {
                none({Measure::DJD}, Outcome::Unavailable, "a second press in the air starts no jump");
            }
        } else {
            none({Measure::JD, Measure::JT, Measure::DJD}, Outcome::Failed,
                 "the jump from a full run did not come down again on the course");
        }
    }
    const auto standing = standingJump(lab, true, 0);
    if (standing && standing->jumps > 0 && standing->distance && *standing->distance > 0) {
        measured(Measure::SJD, *standing->distance, "direction and jump pressed in one step");
        trace("Standing jump", *standing);
    } else {
        none({Measure::SJD}, Outcome::Failed,
             standing ? "she did not get away from where she stood" : notSettled);
    }

    // Off a wall.
    const auto off = wallJump(lab);
    if (off && off->wallJumps == 1 && off->distance && *off->distance > 0) {
        measured(Measure::WJH, off->rise, "off a wall she slid down, the button held");
        measured(Measure::WJD, *off->distance, "away from it, at the height she left it at");
        trace("Wall jump", *off);
    } else {
        none({Measure::WJH, Measure::WJD}, off ? Outcome::Failed : Outcome::Unavailable,
             off ? "the press at the wall gave no jump away from it" : "she does not hold on to a wall");
    }
    out.steps = lab.steps;
    return out;
}

} // namespace seedAndSprocket::puppetMaster
