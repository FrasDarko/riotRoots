// game.puppet-master.<rule>: what a character can do, measured on the real controller.
//   measures      every measure the controller has an ability for is found, in line with the parameters it
//   comes
//                 from and with the others; the ledge grab it lacks is called unavailable
//   repeats       two runs give the same numbers and ways, bit for bit
//   changes       one parameter changed changes what depends on it and nothing else
//   impossible    what a tuning takes away is reported with a reason, and an incomplete profile is not saved
//   capabilities  measured batter abilities and the Crawler's own running jump
//   default-movement  the measures of assets/movement are those of the tuning beside them
// Usage: puppet_master_tests <rule> [assets folder]
#include "play/defaultMovement.hpp"
#include "puppetMaster/capabilities.hpp"
#include "puppetMaster/measurement.hpp"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>

using namespace seedAndSprocket;
using prkos::profile::Measure;
using puppetMaster::Analysis;
using puppetMaster::Outcome;

namespace {
int failures = 0, checks = 0;
void require(bool ok, const std::string& what) {
    ++checks;
    if (!ok) {
        ++failures;
        std::fprintf(stderr, "FAILED %s\n", what.c_str());
    }
}

void print(const Analysis& found) {
    for (const auto& r : found.results) {
        const auto& m = prkos::profile::info(r.measure);
        const char* outcome = r.outcome == Outcome::Measured      ? "measured"
                              : r.outcome == Outcome::Unavailable ? "unavailable"
                                                                  : "FAILED";
        std::printf("%-4s %8.4f %-4s %-12s %s\n", std::string(m.symbol).c_str(), r.value,
                    std::string(prkos::profile::unitOf(m.quantity)).c_str(), outcome, r.note.c_str());
    }
    for (const auto& s : found.profile.jumpReachByHeight) {
        std::printf("  reach at %+.3f m: %.4f m\n", s.dy, s.dx);
    }
    std::printf("%llu fixed steps\n", static_cast<unsigned long long>(found.steps));
}

void near(const Analysis& a, Measure m, double expected, double within) {
    const auto& r = a[m];
    require(r.outcome == Outcome::Measured && std::abs(r.value - expected) <= within,
            std::string(prkos::profile::info(m).symbol) + " is " + std::to_string(r.value) + ", expected " +
                std::to_string(expected) + " +- " + std::to_string(within) + " (" + r.note + ")");
}

void measures() {
    const play::SessionTuning tuning;
    const Analysis a = puppetMaster::analyse(tuning);
    print(a);
    const auto& params = tuning.batter.model.params;
    const auto jumps = prkos::platformer::jumpSummary(tuning.batter.model);
    require(a.complete(), "every required measure is there");
    a.profile.validate();
    near(a, Measure::H, 1.75, 0);
    near(a, Measure::W, params.width / 25, 0);
    near(a, Measure::RS, params.runSpeed / 25, .02);
    near(a, Measure::WS, params.walkSpeed / 25, .02);
    near(a, Measure::JH, jumps.heldApexMetres, .05);
    // (the curve's first step alone rises half a metre: a press of no length, the summary's, is lower)
    near(a, Measure::MJH,
         tuning.batter.model.jumpCurves
             .simulate(prkos::platformer::JumpKind::Jump, prkos::platformer::fixedStepSeconds,
                       params.releaseKeeps)
             .apexMetres,
         .05);
    near(a, Measure::DJH, jumps.heldApexMetres + jumps.doubleApexMetres, .1);
    const auto value = [&](Measure m) { return a[m].value; };
    require(value(Measure::JD) > value(Measure::SJD), "a run carries farther than standing");
    require(value(Measure::DJD) > value(Measure::JD), "a second jump carries farther");
    require(std::abs(value(Measure::JD) / value(Measure::JT) - value(Measure::RS)) < .3,
            "a jump from a full run keeps its speed");
    require(value(Measure::AD) > 0 && value(Measure::BD) > 0 && value(Measure::WJH) > 0 &&
                value(Measure::WJD) > 0,
            "the runs to speed and to a stop, and the wall jump");
    for (const Measure m : {Measure::GRX, Measure::GRY}) {
        require(a[m].outcome == Outcome::Unavailable && !a.profile[m], "the ledge grab is not available");
    }
    const auto& table = a.profile.jumpReachByHeight;
    require(table.size() == 7 && table.front().dy < 0 && a.profile.reach(0) == value(Measure::JD),
            "the reach from half the jump's height below to nine tenths of it above");
    for (std::size_t i = 1; i < table.size(); ++i) {
        require(table[i].dx < table[i - 1].dx, "a higher landing is nearer");
    }
    for (const auto& t : a.traces) {
        require(t.points.size() > 10 && t.points.front() == prkos::math::Vec2{0, 0}, std::string(t.name));
    }
    require(a.traces.size() == 7, "a way of every kind of jump");
}

bool same(const Analysis& a, const Analysis& b) {
    if (!(a.profile == b.profile) || a.steps != b.steps || a.traces.size() != b.traces.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.traces.size(); ++i) {
        if (a.traces[i].points != b.traces[i].points) {
            return false;
        }
    }
    return true;
}

void repeats() {
    const play::SessionTuning tuning;
    require(same(puppetMaster::analyse(tuning), puppetMaster::analyse(tuning)), "two runs are the same");
}

void changes() {
    play::SessionTuning tuning;
    const Analysis before = puppetMaster::analyse(tuning);
    tuning.batter.model.params.runSpeed = 6 * 25;
    const Analysis slower = puppetMaster::analyse(tuning);
    near(slower, Measure::RS, 6, .02);
    require(slower[Measure::JD].value < .75 * before[Measure::JD].value, "a slower run jumps less far");
    for (const Measure m : {Measure::H, Measure::W, Measure::WS, Measure::JH, Measure::MJH, Measure::DJH}) {
        require(slower[m].value == before[m].value,
                std::string(prkos::profile::info(m).symbol) + " does not depend on the running speed");
    }
    auto profiles = tuning.batter.model.jumpCurves.profiles();
    profiles.jump.heightStatures *= .5;
    tuning.batter.model.jumpCurves = prkos::platformer::JumpCurves(profiles);
    const Analysis lower = puppetMaster::analyse(tuning);
    near(lower, Measure::JH, before[Measure::JH].value / 2, .05);
    require(lower[Measure::RS].value == slower[Measure::RS].value, "nor the run on the jump");
}

void impossible() {
    play::SessionTuning tuning;
    tuning.batter.model.params.wallJumpUpSpeed = 0;
    tuning.batter.model.params.wallJumpAwaySpeed = 0;
    const Analysis a = puppetMaster::analyse(tuning);
    for (const Measure m : {Measure::WJH, Measure::WJD}) {
        require(a[m].outcome != Outcome::Measured && !a[m].note.empty() && !a.profile[m],
                "a wall jump that does not leave the wall is no result");
    }
    require(a.complete(), "which every required measure does without");
    Analysis none = a;
    none.results[static_cast<std::size_t>(Measure::JD)].outcome = Outcome::Failed;
    none.profile.values[static_cast<std::size_t>(Measure::JD)].reset();
    require(!none.complete(), "without the running jump the profile is incomplete");
    bool refused = false;
    try {
        none.profile.validate();
    } catch (const std::invalid_argument&) {
        refused = true;
    }
    require(refused, "and not valid");
}

void capabilities() {
    play::SessionTuning tuning;
    const auto her = puppetMaster::capabilitiesOf(tuning, play::CharacterKind::Batter);
    const Analysis a = puppetMaster::analyse(tuning);
    require(std::abs(her.speed - a[Measure::RS].value) < .02 &&
                std::abs(her.jumpHeightM.value_or(0) - a[Measure::JH].value) < .05 && her.wallJump &&
                her.secondJumpHeightM.has_value(),
            "hers agree with the measurements");
    tuning.crawler.jumpHeight = 1.5 * play::unitsPerMetre;
    const auto machine = puppetMaster::capabilitiesOf(tuning, play::CharacterKind::Crawler);
    require(machine.jumpHeightM == 1.5 && !machine.secondJumpHeightM && !machine.wallJump,
            "the Crawler has its own running jump");
    tuning.crawler.jumpHeight = 0;
    require(!puppetMaster::capabilitiesOf(tuning, play::CharacterKind::Crawler).jumpHeightM,
            "a disabled running jump is unavailable");
    require(machine.speed == tuning.crawler.speed / 25 && machine.clingDeg == 180 && machine.heightM > .3 &&
                machine.widthM > machine.heightM / 2 && machine.heightM < 5,
            "and has its own size, speed and hold");
}

/// The default movement of the assets: its measures are those of its tuning.
void defaultMovement(const std::filesystem::path& assets) {
    const auto folder = play::defaultMovement(assets);
    play::SessionTuning tuning;
    play::loadMovement(tuning, folder);
    const play::MovementFiles files(folder);
    if (!std::filesystem::exists(files.profile)) {
        std::printf("the default movement has no measures\n");
        return;
    }
    const auto told = prkos::profile::load(files.profile);
    const Analysis a = puppetMaster::analyse(tuning);
    for (const auto& m : prkos::profile::measures()) {
        const auto is = a.profile[m.measure], said = told[m.measure];
        require(is.has_value() == said.has_value() && (!is || std::abs(*is - *said) < .02),
                std::string(m.symbol) + " in " + files.profile.string() +
                    " is not what she can do now: open Puppetworks and \"Export as default\"");
    }
}
} // namespace

int main(int argc, char** argv) {
    const std::string rule = argc > 1 ? argv[1] : "";
    const auto started = std::chrono::steady_clock::now();
    if (rule == "measures") {
        measures();
    } else if (rule == "repeats") {
        repeats();
    } else if (rule == "changes") {
        changes();
    } else if (rule == "impossible") {
        impossible();
    } else if (rule == "capabilities") {
        capabilities();
    } else if (rule == "default-movement" && argc > 2) {
        defaultMovement(argv[2]);
    } else {
        std::fprintf(stderr, "usage: puppet_master_tests <measures|repeats|changes|impossible|capabilities>\n"
                             "       puppet_master_tests default-movement <assets folder>\n");
        return 2;
    }
    std::printf("%s: %d checks, %d failed, %.1f s\n", rule.c_str(), checks, failures,
                std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count());
    return failures == 0 ? 0 : 1;
}
