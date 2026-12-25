#include "workbench/playInfo.hpp"

#include "prkos/motion/crawler/rig.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace puppetworks {
namespace sp = seedAndSprocket::play;

namespace {
std::string fixed(double v, int decimals) {
    char text[48];
    std::snprintf(text, sizeof text, "%.*f", decimals, v);
    return text;
}
std::string whole(double v) {
    return fixed(sp::jsRound(v), 0);
}
double percent(double band, double sd) {
    return sp::jsRound(100 * std::erf(band / (2 * std::sqrt(2.0) * sd)));
}
} // namespace

std::string plainNumber(double value) {
    char text[48];
    std::snprintf(text, sizeof text, "%.6g", value);
    return text;
}

const char* crawlerGaitName(prkos::crawler::GaitKind kind) {
    using prkos::crawler::GaitKind;
    switch (kind) {
    case GaitKind::Crawl:
        return "crawl";
    case GaitKind::Walk:
        return "walk";
    case GaitKind::Trot:
        return "trot";
    case GaitKind::Gallop:
        return "gallop";
    }
    return "";
}

std::vector<InfoLine> crawlerInfo(const prkos::crawler::Dimensions& dimensions,
                                  const sp::CrawlerTuning& steer, double batterWidthUnits) {
    const prkos::crawler::Rig rig = prkos::crawler::build(dimensions);
    const prkos::crawler::GaitOptions options{
        .swingSeconds = steer.swingSeconds, .stepShare = steer.stepShare, .openGround = true};
    const auto g = prkos::crawler::gaitParams(rig, steer.speed / sp::unitsPerMetre, options);
    const char* kind = crawlerGaitName(g.kind);
    std::string a = "Height " + fixed(rig.heightCm, 0) + " cm (" + fixed(rig.heightCm / 175, 2) +
                    "× hers) · width " + fixed(rig.widthCm, 0) + " cm (" +
                    fixed(rig.widthCm / (batterWidthUnits * 4), 1) + "×) · mass " + fixed(rig.massKg, 0) +
                    " kg (" + fixed(rig.massKg / 65, 1) + "×)";
    std::string b = "legs " + fixed(rig.femurCm, 0) + " + " + fixed(rig.tibiaCm, 0) + " cm, hips " +
                    fixed(rig.hipHeightCm, 0) + " cm up · on open ground " +
                    fixed(steer.speed / sp::unitsPerMetre, 2) + " m/s, " + kind + ", duty " +
                    fixed(g.dutyFactor, 2) + ", cycle " + fixed(g.cycleSeconds, 2) + " s, swing " +
                    fixed(g.swingSeconds, 2) + " s";
    return {{"", a}, {"", b}};
}

std::string swingInfo(const sp::SwingSettings& s, double twoHandsFrom) {
    if (s.mode == prkos::biped::SwingTuning::Mode::Hold) {
        return "Hold J or X: winds up, stronger the longer (two hands from ~" + whole(twoHandsFrom * 100) +
               " %); release: the strike. Held at full it waits.";
    }
    if (s.mode == prkos::biped::SwingTuning::Mode::Press) {
        return "Press J or X: a full swing, however short the press (two hands). Held on: the bat stays back "
               "until release.";
    }
    return "Press J or X: winds up at once, stronger the longer it is held; release: the strike - at full "
           "charge it strikes by itself.";
}

std::string podInfo(const sp::ThrowTuning& pitch, const sp::ShotTuning& shot,
                    const sp::TimingTuning& timing) {
    const std::string step = plainNumber(shot.shotStepDeg);
    std::string out = "B: the Crawler throws a seed pod from where it is (Tab drives it) to " +
                      plainNumber(pitch.aheadUnits / sp::unitsPerMetre) + " m ahead of her at " +
                      plainNumber(pitch.highUnits / sp::unitsPerMetre) + " m, " +
                      plainNumber(pitch.flightSeconds) + " s in the air - not from farther than " +
                      plainNumber(pitch.maxDistanceUnits / sp::unitsPerMetre) +
                      " m. In reach the swing aims at it by itself (the arrows aim with none near) and waits "
                      "for it at its load; it goes off by when the release came: the earliest release that "
                      "reaches it meets it first on its way past her and sends it highest, the latest lowest";
    if (timing.discrete) {
        out += " - discrete aiming: one of up to four ways, " + step +
               "° apart (the ideal shot, one below, two above), the releases split into as many parts (how "
               "many and how long: Hit timing). The yellow path is where it goes";
    } else {
        out += " - continuously, over up to " + plainNumber(3 * shot.shotStepDeg) + "° (from two " + step +
               "° steps above the ideal shot to one below; the range: Hit timing). The yellow arrow is the "
               "way it goes";
    }
    out += " if you release now (winding up, J / X) - or tap now, with the bat not wound up - reacting with "
           "the lead set there. Off the bat at (1 + q) x the charge's bat speed + q x the pod's.";
    return out;
}

std::optional<sp::TimingPreset> presetOf(const sp::TimingTuning& timing) {
    for (const sp::TimingPreset preset :
         {sp::TimingPreset::Lenient, sp::TimingPreset::Standard, sp::TimingPreset::Demanding}) {
        sp::TimingTuning applied = timing;
        sp::applyTimingPreset(applied, preset);
        if (applied == timing) {
            return preset;
        }
    }
    return std::nullopt;
}

std::vector<InfoLine> timingInfo(const sp::TimingTuning& T, const sp::ShotTuning& shot,
                                 const std::optional<sp::WindowStat>& window, double timeScale,
                                 double measuredSpreadMs) {
    std::vector<InfoLine> P;
    const double pass = window ? window->passSeconds : 0.15;
    const std::span<const sp::WindowSample> profile =
        window ? std::span<const sp::WindowSample>(window->profile) : std::span<const sp::WindowSample>();
    const sp::LevelPlan plan = sp::planLevels(T, profile, pass);
    const int n = plan.levels;
    const std::array<double, sp::maxLevels> bands = sp::levelBands(profile, pass, plan.waitSeconds, n);
    std::array<double, sp::maxLevels> ms{};
    double band = 1e300, hi = 0, total = 0;
    for (int i = 0; i < n; ++i) {
        ms[std::size_t(i)] = bands[std::size_t(i)] * 1000;
        band = std::min(band, ms[std::size_t(i)]);
        hi = std::max(hi, ms[std::size_t(i)]);
        total += ms[std::size_t(i)];
    }
    const double win = total / 1000;
    const double lead = sp::leadMs(T);

    const std::string windowText = fixed(win, 2) + " s (" +
                                   (window ? "the last pod: " + fixed(pass, 2) + " s through her reach"
                                           : std::string("a usual pitch: ~0.15 s through her reach")) +
                                   " and the " + fixed(plan.waitSeconds, 2) + " s wait" +
                                   (plan.waitSeconds > T.waitSeconds + 1e-6
                                        ? ", stretched from " + fixed(T.waitSeconds, 2) + " for three ways"
                                        : "") +
                                   ", at the charge's pace) → ";
    const std::string ways = std::to_string(n) + (n == 1 ? " way" : " ways") + " of " +
                             (hi - band > 5 ? whole(band) + "-" + whole(hi) : "~" + whole(band)) + " ms";
    const std::string how =
        T.levels ? ", as set" : ", four if each has " + plainNumber(T.bandMs) + " ms, else three";
    const char* verdict =
        band < 110   ? "Shorter than correcting a movement under way takes (~110-170 ms): a chosen way by a "
                       "learned rhythm only, not by seeing it."
        : band < 150 ? "Tight, about the eye-to-hand correction time: timing it ahead works; reacting to it "
                       "needs a steady reaction (the test shows yours)."
        : band < 200 ? "Comfortable for timing ahead; reacting works with a lead the test measured."
                     : "Long: easy to pick, by timing or by reacting.";
    P.push_back({"Window", " " + windowText + ways + how + ". " + verdict});

    if (T.discrete) {
        std::string t = ", aimed at its middle: practised timing (±25 ms) " + fixed(percent(band, 25), 0) +
                        " %, casual (±50 ms) " + fixed(percent(band, 50), 0) + " %";
        if (measuredSpreadMs > 0) {
            t += ", reacting with your measured spread (±" + whole(measuredSpreadMs) + " ms) " +
                 fixed(percent(band, measuredSpreadMs), 0) + " %";
        }
        P.push_back({"The way you want", t + "."});
    } else {
        const std::span<const int> levels = sp::levelsOf(n);
        const double rg = double(levels.front() - levels.back()) * shot.shotStepDeg;
        const double dpm = rg / std::max(1.0, win * 1000);
        const auto spread = [&](double sd) { return fixed(dpm * sd, 0) + "°"; };
        std::string head =
            std::string("the way off the bat turns evenly over the window, ") +
            (rg > 0 ? "from " + plainNumber(levels.front() * shot.shotStepDeg) + "° to " +
                          plainNumber(levels.back() * shot.shotStepDeg) +
                          "° about the ideal shot (the levels below set the range and the wait)"
                    : "the ideal shot alone (one level)") +
            "; the arrow shows a release now's.";
        P.insert(P.begin(), {"Continuous aiming", ": " + head});
        if (rg > 0) {
            std::string t = ": " + fixed(dpm * 10, 1) +
                            "° per 10 ms of the release - practised timing (±25 ms) within ±" + spread(25) +
                            ", casual (±50 ms) ±" + spread(50);
            if (measuredSpreadMs > 0) {
                t += ", reacting with your measured spread (±" + whole(measuredSpreadMs) + " ms) ±" +
                     spread(measuredSpreadMs);
            }
            P.push_back({"The way you want", t + "."});
        }
    }
    std::string leadText = " " + plainNumber(lead) + " ms (" + plainNumber(T.reactMs) + " reaction + " +
                           plainNumber(T.lagMs) + " system): ";
    leadText +=
        lead < 250   ? "a simple reaction (213-231 ms) and little of the setup's delay - reacting to a way "
                       "you see, most releases come late: time it ahead, or measure your reaction."
        : lead < 330 ? "a simple reaction and a usual setup's delay; choosing whether a way is the one "
                       "takes longer (~280-400 ms) and the delay adds to it - the test measures yours."
                     : "enough to see a way and choose it (~280-400 ms) with a usual setup's delay.";
    if (T.discrete) {
        leadText +=
            T.mid ? " Reacting that long to a way's showing lands in the middle of its releases."
                  : " A way shows exactly the lead before its first release: a reaction quicker than the "
                    "lead - half of them - lands a way early.";
    }
    P.push_back({"Lead", leadText});
    std::string wait = ": after the release she may hold at the load up to " + fixed(plan.waitSeconds, 2) +
                       " s before the strike" +
                       (plan.waitSeconds > 0.35 ? " - long: the strike can come well after the key." : ".");
    if (T.discrete && T.ghosts) {
        wait += " The other ways as short arrows and the window's bar: the order seen ahead, for timing.";
    }
    if (T.discrete && T.click) {
        wait += " A click as the way changes: timing to a sound is steadier than to a flash.";
    }
    P.push_back({"Wait", wait});
    if (timeScale < 1) {
        P.push_back({"", "Slowed to " + plainNumber(timeScale) + "×: in your time each way shows ~" +
                             whole(band / timeScale) + " ms."});
    }
    return P;
}

} // namespace puppetworks
