#include "atlas/preview.hpp"
#include <cmath>
#include <fstream>
#include <iostream>
#include <limits>
#include <memory>
#include <sstream>
#include <stdexcept>
using namespace atlas;
#define CHECK(test)                                                                                          \
    do {                                                                                                     \
        if (!(test)) {                                                                                       \
            throw std::runtime_error(#test);                                                                 \
        }                                                                                                    \
    } while (false)
void environmentAndStress(const std::filesystem::path& root, History& history) {
    Preview preview(root);
    Controls controls;
    fx::FrameContext frame{};
    frame.elapsedSeconds = 1. / 120;
    CHECK(!preview.hasFog());
    auto fog = controls.make(Field::Fog);
    fog.fog = {.density = .3f, .gradient = .2f, .referenceY = 2., .colour = {.2f, .4f, .6f}};
    CHECK(controls.post(fog) == Status::Pending);
    auto light = controls.make(Field::Light, 0, {}, 2);
    light.light = {.position = {0, 2}, .reachM = 2, .strength = 2, .radiusM = .15f, .colour = {1, 0, 0}};
    CHECK(controls.post(light) == Status::Pending);
    controls.drain(0, [&](auto& cmd) { return preview.apply(cmd); });
    const auto& products = preview.advance(frame, 128, history);
    CHECK(!preview.any() && preview.hasFog() && preview.overrides() == 2);
    CHECK(std::abs(preview.medium().atmosphereAt({0, 3}) - .5f) < .001f);
    CHECK(products.sources.size() == 1 && products.sources[0].id == 3 && preview.stats.sources == 1);
    CHECK(products.sources[0].radius == light.light.radiusM);
    // Test the same R-HRC transfer and occlusion mask as the GPU against an opaque vertical wall.
    auto quality = controls.make(Field::Quality);
    quality.quality.thinKeep = .8f;
    quality.quality.sharpness = 12;
    quality.quality.lightLimit = 96;
    quality.quality.simulationWidth = 127;
    CHECK(preview.apply(quality) == Status::Invalid);
    quality.quality.simulationWidth = 769;
    CHECK(preview.apply(quality) == Status::Invalid);
    quality.quality.simulationWidth = 256;
    CHECK(preview.quality().edges == fx::FogEdges::Adaptive);
    quality.quality.edges = fx::FogEdges(-1);
    CHECK(preview.apply(quality) == Status::Invalid);
    quality.quality.edges = fx::FogEdges::Sdf;
    CHECK(controls.post(quality) == Status::Pending);
    const auto revision = controls.revision();
    controls.drain(0, [&](auto& cmd) { return preview.apply(cmd); });
    CHECK(controls.revision() > revision && preview.quality() == quality.quality);
    std::vector<std::vector<prkos::Ring>> structures{{{{.6, -10}, {1.4, -10}, {1.4, 10}, {.6, 10}}}};
    fx::WorldMasks masks({.structures = structures});
    const auto lamps = products.sources;
    auto lightBehind = [&] {
        const auto target = fx::worldTargets(frame, preview.quality());
        fx::FrameInputs inputs{};
        inputs.sources = lamps;
        inputs.obstacles =
            masks.prepare(target, frame.frame, {}, {.opacity = preview.quality().shadows ? 1.f : 0.f});
        const auto& p = preview.advance(frame, 128, history, controls.revision(), &inputs, &target);
        const auto& plan = preview.targets();
        const auto settings = preview.lighting();
        CHECK(plan.transferOn && plan.light.map.size.width <= 96);
        CHECK(settings.thinKeep == .8f && settings.edges.sharpness == 12);
        const auto grid = fx::rasteriseTransfer(plan.light.map, p.sources, p.splats, preview.blockers(),
                                                &preview.medium(), settings.look, settings.thinKeep);
        const auto received = fx::transferLight(grid.image, plan.transferCellM);
        return fx::upsampleLight(received, grid.coverage, grid.map, {2, 2}, 0, settings.edges).r;
    };
    const float shadow = lightBehind();
    CHECK(preview.blockers().light.sample({1, 2}) > .99f);
    quality.quality.shadows = false;
    CHECK(preview.apply(quality) == Status::Applied);
    const float lit = lightBehind();
    CHECK(preview.blockers().light.empty() && lit > 0 && shadow < .1f * lit);
    quality.quality.shadows = true;
    quality.quality.step = fx::qualitySteps - 1;
    CHECK(preview.apply(quality) == Status::Applied);
    preview.advance(frame, 128, history);
    CHECK(!preview.targets().transferOn &&
          preview.medium().density().size == preview.targets().simulation.mediumDensity);
    quality.quality.step = fx::qualitySteps;
    CHECK(preview.apply(quality) == Status::Invalid);
    quality.quality.step = 0;
    quality.quality.profile = int(fx::Profile::High);
    CHECK(preview.apply(quality) == Status::Applied);
    auto obstacle = controls.make(Field::Obstacle);
    obstacle.position = {1, 2};
    CHECK(preview.apply(obstacle) == Status::Applied);
    preview.advance(frame, 128, history);
    CHECK(preview.blockers().light.sample({1, 2}) > .99f);
    CHECK(preview.targets().profile == fx::Profile::High);
    light.light.strength = std::numeric_limits<float>::quiet_NaN();
    CHECK(preview.apply(light) == Status::Invalid && preview.lights[2]->strength == 2);
    CHECK(preview.apply(controls.make(Field::Light, 0, {}, Preview::maxLights)) == Status::Invalid);
    fog.fog.density = -1;
    CHECK(preview.apply(fog) == Status::Invalid && preview.fog().density == .3f);

    Preview test(root);
    test.copyEnvironment(preview);
    std::vector<int> copies(test.ids.size());
    auto count = [&](std::string_view id) -> int& {
        return copies.at(size_t(std::ranges::find(test.ids, id) - test.ids.begin()));
    };
    CHECK(!test.planStress(copies).groups);
    count("furnace-burst") = 1;
    count("spark-burst") = 2;
    count("crawler-lamp") = 1;
    const auto plan = test.planStress(copies);
    CHECK(plan.instances == 4 && plan.groups == 2);
    CHECK(test.startStage(copies, 3, {}) == Status::Capacity && !test.any());
    CHECK(test.startStage(copies, 2, {}) == Status::Applied);
    history.events.clear();
    const auto& mixed = test.advance(frame, 128, history);
    CHECK(test.stats.instances == 8 && mixed.sources.size() == 5 && test.fog() == preview.fog());
    CHECK(test.quality() == preview.quality() && test.blockers().light.sample({1, 2}) > .99f);
    // Both burst definitions and both groups must emit on the very first fixed tick.
    int furnaces = 0, sparks = 0;
    for (const auto& item : test.items) {
        if (item.handle && item.definition->id != "crawler-lamp") {
            CHECK(item.latest.tick == 1 && item.active > 0);
            furnaces += item.definition->id == "furnace-burst";
            sparks += item.definition->id == "spark-burst";
        }
    }
    CHECK(furnaces == 2 && sparks == 4);
    CHECK(test.startStage(copies, 1, {}) == Status::Applied);
    test.advance(frame, 128, history);
    CHECK(test.stats.instances == 4 && !preview.any());
    CHECK(preview.apply(controls.make(Field::RemoveLight, 0, {}, 2)) == Status::Applied);
    CHECK(preview.advance(frame, 128, history).sources.empty());
    CHECK(preview.apply(controls.make(Field::Light)) == Status::Applied);
    CHECK(preview.apply(controls.make(Field::ResetModule, 0, {}, int(Module::Aether))) == Status::Applied);
    CHECK(!preview.overrides() && !preview.hasFog() && !preview.lights[0] &&
          preview.quality() == PreviewQuality{});
    CHECK(!preview.medium().atmosphereAt({0, 3}));
    PreviewQuality governed;
    governed.step = 2;
    preview.defaults({.density = .2f}, governed, {-.7, .4});
    CHECK(!preview.overrides() && preview.quality().step == 2 && preview.medium().settings().wind.x == -.7);
    CHECK(preview.apply(quality) == Status::Applied);
    governed.step = 3;
    preview.defaults({.density = .2f}, governed, {-.7, .4});
    CHECK(preview.quality() == quality.quality);
    CHECK(preview.apply(controls.make(Field::ResetModule, 0, {}, int(Module::Aether))) == Status::Applied);
    CHECK(!preview.overrides() && preview.quality().step == 3 && preview.fog().density == .2f);
    quality.quality = governed;
    quality.quality.edges = fx::FogEdges::Native;
    CHECK(preview.apply(quality) == Status::Applied);
    governed.step = 4;
    governed.outputWidth = 256;
    preview.defaults(preview.fog(), governed, {-.7, .4});
    CHECK(preview.quality().edges == fx::FogEdges::Native && preview.quality().step == 4 &&
          preview.quality().outputWidth == 256);
}
int main(int argc, char** argv) {
    CHECK(argc == 2);
    const std::filesystem::path root = argv[1];
    auto history = std::make_unique<History>();
    environmentAndStress(root, *history);
    for (auto capacity : {2048, 5}) {
        Preview preview(root, capacity);
        Controls controls;
        fx::FrameContext frame{};
        frame.elapsedSeconds = 1. / 120;
        auto& events = history->events;
        events.clear();
        auto run = [&](int limit) {
            ++frame.frame;
            controls.drain(frame.frame, [&](auto& c) { return preview.apply(c); });
            preview.advance(frame, limit, *history, controls.revision());
        };
        auto spawn = [&](const std::string& id) {
            auto pos = std::ranges::find(preview.ids, id);
            CHECK(pos != preview.ids.end());
            auto cmd = controls.make(Field::Spawn, 0, {}, int(pos - preview.ids.begin()));
            CHECK(controls.post(cmd) == Status::Pending);
        };
        spawn("furnace-burst");
        run(128);
        auto h = preview.selected;
        CHECK(preview.current() && preview.stats.particles > 0);
        auto& observation = *preview.current();
        int demand = 0, born = 0, capacityLoss = 0;
        for (size_t i = 0; i < events.count; i++) {
            const auto& d = events[i];
            demand += d.demand;
            born += d.born;
            capacityLoss += d.capacity;
            CHECK(d.demand == d.granted && d.granted == d.born + d.capacity && d.instance == h);
        }
        CHECK(demand > 24 && born == preview.stats.particles && born <= capacity);
        CHECK((capacityLoss > 0) == (capacity == 5));
        std::cout << "seed=42 pool=" << capacity << " demand=" << demand << " born=" << born
                  << " capacityRejected=" << capacityLoss << "\n";
        controls.post(controls.make(Field::Restart, 0, h));
        events.clear();
        run(4);
        CHECK(preview.stats.particles == 4 && preview.stats.thinned[1] == demand - 4);
        CHECK(events[1].reason == prkos::sokrat::Grant::Reason::Limited);
        CHECK(events[1].granted == 3 && events[1].demand == 24 && events[1].born == 3);
        controls.post(controls.make(Field::Parameter, 2, h, 1));
        controls.post(controls.make(Field::Parameter, 1.5, h, 2));
        controls.post(controls.make(Field::Parameter, 12, h, 3));
        controls.post(controls.make(Field::Freeze, 0, h));
        run(128);
        CHECK(preview.overrides() == 3 && !preview.updates && observation.paused);
        const auto patch = preview.parameterPatch(h);
        CHECK(patch.find("/parameters/3/default") != std::string::npos &&
              patch.find("replace") != std::string::npos);
        CHECK(preview.reload("{", "furnace-burst") == Status::BadAsset);
        std::ifstream input(root / "effects/furnace-burst.json");
        std::ostringstream json;
        json << input.rdbuf();
        auto valid = json.str();
        valid.replace(valid.find("1.6"), 3, "1.7");
        CHECK(preview.reload(valid, "furnace-burst") == Status::Applied);
        controls.post(controls.make(Field::ResetField, 0, h, 1));
        run(128);
        CHECK(observation.effective[1] == 1.7 && preview.overrides() == 2);
        controls.post(controls.make(Field::Resume, 0, h));
        controls.post(controls.make(Field::Obstacle));
        run(128);
        CHECK(preview.obstacle && preview.updates > 0);
        controls.post(controls.make(Field::Obstacle));
        controls.post(controls.make(Field::Kill, 0, h));
        run(128);
        CHECK(!preview.any() && !preview.stats.instances && !preview.stats.particles);
        auto low = controls.make(Field::Quality);
        low.quality.step = 5;
        controls.post(low);
        spawn("spark-burst");
        frame.elapsedSeconds = 8. / 120;
        run(128);
        CHECK(preview.stats.thinned[3] > 0);
        CHECK(preview.granted ==
              unsigned(preview.stats.particles + preview.stats.rejected[3] + preview.stats.thinned[3]));
        CHECK(preview.parameterPatch(h).empty());
        CHECK(preview.selected.index == h.index && preview.selected.generation != h.generation);
        controls.post(controls.make(Field::Kill, 0, h));
        run(128);
        CHECK(controls.responses.last().status == Status::Stale && preview.current());
        preview.clear();
        CHECK(!preview.any());
    }
}
