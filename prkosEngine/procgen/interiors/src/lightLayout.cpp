#include "prkos/procgen/interiors/lightLayout.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <optional>
#include <set>

namespace prkos::interiors {
namespace {
/// So much stays free round a light, and so far before the rear wall it hangs at most, metres.
constexpr double roundM = .2, beforeWallM = .15;

/// Where one light hangs.
struct Hung {
    WorldPoint at;
    double depthM;
};
/// One rule at work in one space.
struct Job {
    const Space& space;
    const Rule& rule;
    const Light& light;
    std::vector<Hung>& hung;
    std::set<std::size_t>& litWays;   ///< Doorways and hatches that have their light, by any rule.
    std::vector<WorldPoint>& ruleLit; ///< Where this rule has hung lights so far, in any space.

    double depth() const {
        return std::min(rule.depthM, space.backM - beforeWallM);
    }
    void hang(WorldPoint at) const {
        hung.push_back({at, depth()});
        ruleLit.push_back(at);
    }
    /// Whether a light of this rule, of the first `count`, is nearer than `Rule::everyM`.
    bool near(WorldPoint at, std::size_t count) const {
        return std::any_of(ruleLit.begin(), ruleLit.begin() + std::ptrdiff_t(count),
                           [&](WorldPoint p) { return std::hypot(p.x - at.x, p.y - at.y) < rule.everyM; });
    }
};
/// Whether what hangs from the run hangs down from it rather than stands over it.
bool down(const Run& run) {
    return run.along != Along::Floor && run.along != Along::Roof;
}

/// Whether a light can hang `offsetM` from the run at its place `k`: all of it in free space, over places
/// next to each other.
bool fits(const Run& run, std::size_t k, double offsetM, const Light& light) {
    const double half = light.lengthM / 2 + roundM;
    const double y = run.spots[k].at.y + (down(run) ? offsetM : -offsetM), x = run.spots[k].at.x;
    int free = 0;
    for (const Spot& spot : run.spots) {
        if (std::abs(spot.at.x - x) <= half) {
            const double from = down(run) ? spot.at.y : spot.at.y - spot.clearM, to = from + spot.clearM;
            if (y - roundM < from || y + roundM > to) {
                return false;
            }
            ++free;
        }
    }
    return free >= int(2 * half / stepM);
}
/// Lights evenly along a run, each at the nearest place to its own where it fits and `allowed` has it.
template <typename Allowed> void evenly(const Job& job, const Run& run, const Allowed& allowed) {
    const double from = run.spots.front().alongM - stepM / 2, to = run.spots.back().alongM + stepM / 2;
    if (to - from < job.rule.leastM) {
        return;
    }
    const double offset = down(run) ? job.rule.offsetM : -job.rule.offsetM;
    const int count = std::max(1, int(std::lround((to - from) / job.rule.everyM)));
    const double share = (to - from) / count;
    for (int n = 0; n < count; ++n) {
        const double middle = from + share * (n + .5);
        std::optional<WorldPoint> best;
        double nearest = share / 2;
        for (std::size_t k = 0; k < run.spots.size(); ++k) {
            const Spot& spot = run.spots[k];
            const WorldPoint at{spot.at.x, spot.at.y + offset};
            const double off = std::abs(spot.alongM - middle);
            if (off < nearest && allowed(at) && fits(run, k, job.rule.offsetM, job.light)) {
                nearest = off;
                best = at;
            }
        }
        if (best) {
            job.hang(*best);
        }
    }
}
void alongRuns(const Job& job, Along along) {
    for (const Run& run : job.space.runs) {
        if (run.along == along) {
            evenly(job, run, [](WorldPoint) { return true; });
        }
    }
}

// ---- one function for each entry of Place

void ceiling(const Job& job) {
    alongRuns(job, Along::Ceiling);
}
void platforms(const Job& job) {
    for (const Run& run : job.space.runs) {
        if (run.along == Along::Platform) {
            evenly(job, run,
                   [&, others = job.ruleLit.size()](WorldPoint at) { return !job.near(at, others); });
        }
    }
}
void rearWall(const Job& job) {
    const double half = job.light.lengthM / 2 + roundM;
    for (const Run& run : job.space.runs) {
        if (run.along == Along::Floor) {
            evenly(job, run, [&](WorldPoint at) {
                return std::ranges::none_of(job.space.panels, [&](const Bounds& p) {
                    return at.x + half > p.left && at.x - half < p.right && at.y + roundM > p.top &&
                           at.y - roundM < p.bottom;
                });
            });
        }
    }
}
void shafts(const Job& job) {
    for (const Run& run : job.space.runs) {
        const double length = run.spots.back().alongM - run.spots.front().alongM;
        if (run.along != Along::Shaft || length < job.rule.leastM) {
            continue;
        }
        const int count = std::max(1, int(std::lround(length / job.rule.everyM)));
        for (int n = 0; n < count; ++n) {
            job.hang(run.spots[std::size_t((n + .5) / count * double(run.spots.size()))].at);
        }
    }
}
void openings(const Job& job) {
    for (const Way& way : job.space.ways) {
        const Bounds& b = way.box;
        const WorldPoint at{(b.left + b.right) / 2,
                            way.upright ? std::min(b.top + job.rule.offsetM, b.bottom - roundM)
                                        : (b.top + b.bottom) / 2};
        if (!job.near(at, job.ruleLit.size()) && job.litWays.insert(way.number).second) {
            job.hang(at);
        }
    }
}
void roofWindows(const Job& job) {
    alongRuns(job, Along::Roof);
}

using LayOut = void (*)(const Job&);
/// By Place, in its order.
constexpr std::array<LayOut, 6> layOuts{ceiling, platforms, rearWall, shafts, openings, roofWindows};
} // namespace

std::vector<PlacedLight> layOutLights(std::span<const Space> spaces, const LightPlan& plan) {
    std::vector<PlacedLight> lights;
    std::set<std::size_t> litWays;
    std::vector<std::vector<WorldPoint>> ruleLit(plan.rules.size());
    std::vector<bool> lit(spaces.size());
    std::vector<Hung> hung;
    const auto dark = [&](std::size_t s) {
        return !lit[s] && std::ranges::none_of(spaces[s].ways,
                                               [&](const Way& way) { return litWays.contains(way.number); });
    };
    for (const bool unlit : {false, true}) {
        for (std::size_t s = 0; s < spaces.size(); ++s) {
            const Space& space = spaces[s];
            for (std::size_t r = 0; r < plan.rules.size(); ++r) {
                const Rule& rule = plan.rules[r];
                if (rule.rooms.unlit != unlit || !rule.rooms.fit(space) || (unlit && !dark(s))) {
                    continue;
                }
                const Light& light = plan.light(rule.light);
                hung.clear();
                layOuts[std::size_t(rule.place)]({space, rule, light, hung, litWays, ruleLit[r]});
                lit[s] = lit[s] || !hung.empty();
                const Id name = space.id + u"/" + idFromText(rule.name) + u"/";
                for (std::size_t k = 0; k < hung.size(); ++k) {
                    lights.push_back(
                        {name + idFromText(std::to_string(k + 1)), hung[k].at, hung[k].depthM, light});
                }
            }
        }
    }
    return lights;
}
} // namespace prkos::interiors
