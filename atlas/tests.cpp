#include "atlas/core.hpp"
#include <iostream>
#include <limits>
#include <memory>
#include <stdexcept>
using namespace atlas;
#define CHECK(test)                                                                                          \
    do {                                                                                                     \
        if (!(test)) {                                                                                       \
            throw std::runtime_error(#test);                                                                 \
        }                                                                                                    \
    } while (false)
int main() {
    Mailbox<int, 2> box;
    int output = 0;
    CHECK(box.publish(1) && box.publish(2) && !box.publish(3) && box.lost == 1);
    CHECK(box.take(output) && output == 1 && box.publish(4) && box.take(output) && output == 2);
    Controls c(9);
    auto apply = [](const Command&) { return Status::Applied; };
    auto a = c.make(Field::Scale, .5), b = c.make(Field::Scale, .75);
    CHECK(c.post(a) == Status::Pending);
    auto later = c.make(Field::Scale, 1);
    CHECK(c.post(b) == Status::Pending && c.post(later) == Status::Pending);
    c.drain(7, apply);
    auto old = c.make(Field::Step);
    old.target.world--;
    CHECK(c.post(old) == Status::Stale);
    CHECK(c.post(c.make(Field::Scale, std::numeric_limits<double>::quiet_NaN())) == Status::Invalid);
    auto once = c.make(Field::Spawn);
    CHECK(c.post(once) == Status::Pending && c.post(once) == Status::Duplicate);
    int spawns = 0;
    c.drain(8, [&](auto&) {
        ++spawns;
        return Status::Applied;
    });
    CHECK(spawns == 1);
    for (int i = 0; i < 200; ++i) {
        CHECK(c.post(c.make(Field::Budget, i % 129)) == Status::Pending);
    }
    c.drain(9, apply);
    CHECK(c.get(Field::Budget) == 70);
    auto pair = std::array{c.make(Field::Budget, 3), c.make(Field::Scale, 0)};
    CHECK(c.applyGroup(pair, 10) == Status::Invalid && c.get(Field::Budget) == 70);
    pair[1].value = .5;
    CHECK(c.applyGroup(pair, 10) == Status::Applied && c.get(Field::Budget) == 3);
    auto stale = c.make(Field::Budget, 8);
    --stale.revision;
    c.post(stale);
    c.drain(11, apply);
    CHECK(c.responses.last().status == Status::Conflict);
    for (int i = 0; i < 64; i++) {
        CHECK(c.post(c.make(Field::Step)) == Status::Pending);
    }
    CHECK(c.post(c.make(Field::Step)) == Status::Full);
    CHECK(c.post(c.make(Field::Shutdown)) == Status::Pending);
    c.drain(12, apply);
    CHECK(!c.overrides());
    auto h = std::make_unique<History>();
    auto& frames = h->frames;
    CHECK(chartCeiling(frames, 1200, 16) == 32);
    frames.push({.key = {}, .ms = 250});
    frames.push({.key = {}, .ms = 60.52, .gpu = 500, .gpuState = Validity::Pending});
    CHECK(chartCeiling(frames, 1, 16) == 72);
    frames.push({.key = {}, .ms = 6, .gpu = 111, .gpuState = Validity::Measured});
    CHECK(chartCeiling(frames, 2, 16) == 128);
    CHECK(chartCeiling(frames, 3, 16) > 250);
    frames.clear();
    for (Id world = 1; world <= 20; ++world) {
        Frame frame;
        frame.key = {world, 1, 1};
        frame.gpuState = Validity::Pending;
        h->frames.push(frame);
        CHECK(!h->resolve({world - 1, 1, 1}, 2, 2, 1.3) && !h->resolve(frame.key, 1, 2, 1.3));
        CHECK(h->resolve(frame.key, 2, 2, 1.3) && h->frames.last().gpu == 1.3);
    }
    std::cout << "Telemetry banks " << 2 * sizeof(History) << " bytes\n";
}
