#include "atlas/preview.hpp"
#include <fstream>
#include <iostream>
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
int main(int argc, char** argv) {
    CHECK(argc == 2);
    const std::filesystem::path root = argv[1];
    auto history = std::make_unique<History>();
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
        spawn("spark-burst");
        run(128);
        CHECK(preview.parameterPatch(h).empty());
        CHECK(preview.selected.index == h.index && preview.selected.generation != h.generation);
        controls.post(controls.make(Field::Kill, 0, h));
        run(128);
        CHECK(controls.responses.last().status == Status::Stale && preview.current());
        preview.clear();
        CHECK(!preview.any());
    }
}
