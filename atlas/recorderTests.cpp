#include "atlas/recorder.hpp"
#include <fstream>
#include <stdexcept>
using namespace atlas;
#define CHECK(test)                                                                                          \
    do {                                                                                                     \
        if (!(test)) {                                                                                       \
            throw std::runtime_error(#test);                                                                 \
        }                                                                                                    \
    } while (false)
int main() {
    Recorder r("test-output");
    r.arm(true);
    Frame f{};
    f.ms = 26;
    for (Id i = 1; i <= 203; ++i) {
        f.key = {1, i, i};
        f.ns = i * 10000000;
        r.append(f, 16.67);
        if (i == 3) {
            CHECK(r.triggered() && r.trigger(i, f.ns) == Status::Busy);
        }
    }
    CHECK(!r.armed && r.live().frames.count == 0);
    r.append(f, 16.67);
    CHECK(r.live().frames.count == 1);
    r.wait();
    CHECK(r.outcome() == 1);
    std::ifstream in("test-output/atlas-2030000000/frames.csv");
    std::string line;
    int rows = 0;
    while (std::getline(in, line)) {
        ++rows;
    }
    CHECK(rows == 204);
    r.arm(true);
    f.ms = 36;
    r.append(f, 16.67);
    CHECK(r.triggered());
    r.arm(false);
    for (Id i = 0; i < 6000; ++i) {
        r.append(f, 16.67);
    }
    CHECK(r.live().frames.count == 3600 && r.live().frames.lost == 2402);
}
