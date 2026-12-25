// game.loading.progress: the share of a level's loading never goes back and ends at 1, a stage believes its
// own report, and the time left is known from the last loading or, before one, from the level's rooms.
#include "view/loadProgress.hpp"

#include <cmath>
#include <cstdio>
#include <initializer_list>

using namespace seedAndSprocket;

namespace {
int failed = 0;
void require(bool ok, const char* what) {
    if (!ok) {
        ++failed;
        std::fprintf(stderr, "FAILED %s\n", what);
    }
}
bool near(double a, double b) {
    return std::abs(a - b) < 1e-9;
}
} // namespace

int main() {
    LoadProgress first;
    first.begin(LoadStage::Terrain, 10);
    require(near(first.share(10), 0), "loading begins at nothing");
    require(!first.secondsLeft(10), "a level never loaded before promises no time");
    double before = 0;
    for (double now = 10; now < 40; now += .1) { // far longer than a typical terrain
        const double share = first.share(now);
        require(share >= before && share < .5, "a late stage waits short of its end");
        before = share;
    }

    LoadProgress large;
    large.begin(LoadStage::Terrain, 0);
    large.rooms(200);
    require(large.secondsLeft(0) && *large.secondsLeft(0) > 30, "many rooms take long");
    large.begin(LoadStage::Buildings, 1);
    require(large.share(1) < .1, "the rooms are most of the work");

    LoadProgress known(LoadProgress::Durations{2, 1, 1, 1, 1, 2, 2});
    known.rooms(500);
    known.begin(LoadStage::Terrain, 0);
    require(near(known.share(1), .1) && near(*known.secondsLeft(1), 9), "the clock moves a known stage");
    known.begin(LoadStage::Buildings, 1.5); // quicker than the last time
    require(near(known.share(1.5), .2) && near(*known.secondsLeft(1.5), 8), "a finished stage counts whole");
    known.begin(LoadStage::Rock, 3);
    known.report(.25);
    require(near(known.share(100), .85) && near(*known.secondsLeft(100), 1.5), "a stage's own report counts");
    known.report(.1);
    require(near(known.share(100), .85), "the share goes back");
    known.finish(5);
    require(near(known.share(5), 1) && !known.secondsLeft(5), "finished is all of it");
    require(near(known.durations()[0], 1.5) && near(known.durations()[1], 1.5) &&
                near(known.durations()[2], 0) && near(known.durations()[6], 2),
            "the durations are those measured");
    std::printf("game.loading.progress: %d failed\n", failed);
    return failed ? 1 : 0;
}
