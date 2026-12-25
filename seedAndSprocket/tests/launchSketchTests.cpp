// game.launch-sketch: which enemy a strike would hit and which one that would run into, in shards
// (seedAndSprocket/view/launchSketch).
//   The shards are the explosion's: its colours, sizes and kinds, and another explosion gives others. The way
//   reaches the other enemy, rings turn about both, it stays in motion, stands still with the clock and
//   crumbles.
// Usage: launch_sketch_tests <pollen-burst.json>
#include "view/launchSketch.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <set>
#include <string>

using namespace seedAndSprocket;
namespace fx = prkos::aether;

namespace {
int failed = 0;
void require(bool ok, const char* what) {
    if (!ok) {
        ++failed;
        std::fprintf(stderr, "FAILED %s\n", what);
    }
}
using Explosion = std::shared_ptr<const fx::EffectDefinition>;

/// Hues of the shards, without the dark edges under them.
std::set<int> hues(const LaunchSketch& sketch) {
    std::set<int> found;
    for (const auto& s : sketch.products().sprites) {
        const float most = std::max({s.colour.r, s.colour.g, s.colour.b});
        if (most > .05f) {
            found.insert(int(std::lround(s.colour.r / most * 9)) * 100 +
                         int(std::lround(s.colour.g / most * 9)) * 10 +
                         int(std::lround(s.colour.b / most * 9)));
        }
    }
    return found;
}
double largest(const LaunchSketch& sketch) {
    double size = 0;
    for (const auto& s : sketch.products().sprites) {
        size = std::max(size, s.size.x);
    }
    return size;
}
/// How far along x the shards reach.
double reach(const LaunchSketch& sketch) {
    double x = 0;
    for (const auto& s : sketch.products().sprites) {
        x = std::max(x, s.position.x);
    }
    return x;
}
SketchedLaunch launchWith(Explosion explosion, std::uint32_t target = 2) {
    return {
        .enemy = 1, .from = {0, 0}, .target = target, .targetAt = {5, 0}, .explosion = std::move(explosion)};
}
void play(LaunchSketch& sketch, const SketchedLaunch& launch, double seconds) {
    for (int i = 0; i <= int(std::lround(seconds * 60)); ++i) {
        sketch.show({&launch, 1}, i / 60.);
    }
}
} // namespace

int main(int argc, char** argv) {
    std::ifstream file(argc > 1 ? argv[1] : "");
    const std::string text{std::istreambuf_iterator<char>(file), {}};
    const Explosion burst = fx::parseEffect(text, "pollen-burst").definition;
    if (!burst) {
        std::fprintf(stderr, "cannot read the explosion\n");
        return 1;
    }

    LaunchSketch sketch;
    const auto launch = launchWith(burst);
    play(sketch, launch, .15);
    const double early = reach(sketch);
    require(early > .5 && early < 3.5, "the way draws itself");
    play(sketch, launch, 1);
    require(reach(sketch) > 5.2 && reach(sketch) < 5.8, "a ring about the other one");
    const auto rainbow = hues(sketch);
    require(rainbow.size() == 7, "a shard of each of the explosion's colours");
    const double usual = largest(sketch);

    const auto before = sketch.products().sprites;
    sketch.show({&launch, 1}, 1);
    const auto same = [](const auto& a, const auto& b) {
        return a.position.x == b.position.x && a.position.y == b.position.y && a.colour == b.colour;
    };
    require(std::ranges::equal(before, sketch.products().sprites, same), "it stands still with the clock");
    sketch.show({&launch, 1}, 1.1);
    require(!std::ranges::equal(before, sketch.products().sprites, same), "it stays in motion");

    // The explosion changes: other colours, other sizes, fewer kinds. A playing sketch follows at once.
    auto changed = std::make_shared<fx::EffectDefinition>(*burst);
    int kept = 0;
    std::erase_if(changed->emitters,
                  [&](const fx::EmitterDef& e) { return e.id.starts_with("shards-") && ++kept > 2; });
    for (auto& emitter : changed->emitters) {
        if (emitter.id.starts_with("shards-")) {
            emitter.particle.size = fx::Range::fixed(.4);
            for (auto& key : emitter.particle.colourOverLife.keys) {
                key.value = {key.value.b, key.value.g, key.value.r}; // red and orange to blues
            }
        }
    }
    const auto other = launchWith(changed);
    sketch.show({&other, 1}, 1.2);
    const auto blues = hues(sketch);
    require(blues.size() == 2 && std::ranges::all_of(blues, [](int hue) { return hue / 100 == 0; }),
            "the changed explosion's colours");
    require(largest(sketch) > usual * 1.5, "the changed explosion's sizes");
    for (auto& parameter : changed->parameters) {
        parameter.defaultValue = 0; // an explosion that throws none
    }
    sketch.show({&other, 1}, 1.3);
    require(sketch.empty(), "no shards in the explosion, none in the sketch");

    // Struck: all of it falls and is gone.
    LaunchSketch struck;
    play(struck, launch, 1);
    struck.show({}, 1 + 1 / 60.);
    require(!struck.empty(), "it crumbles");
    struck.show({}, 1.1 + LaunchSketch::crumbleSeconds);
    require(struck.empty(), "it is gone");

    // Nothing to run into: only the ring about the enemy in reach.
    LaunchSketch alone;
    const auto free = launchWith(burst, 0);
    play(alone, free, 1);
    require(!alone.empty() && std::ranges::all_of(alone.products().sprites,
                                                  [](const auto& s) {
                                                      const double far =
                                                          std::hypot(s.position.x, s.position.y);
                                                      return far > .15 && far < .5;
                                                  }),
            "a ring and no way");
    std::printf("game.launch-sketch: %d failed\n", failed);
    return failed != 0;
}
