// Seed & Sprocket: process entry point. Everything interesting is in game/.
#include "game/game.hpp"
#include "prkos/core/buildInfo.hpp"

#include <cstdio>
#include <exception>

int main(int argc, char** argv) {
    try {
        seedAndSprocket::Options options = seedAndSprocket::parseOptions(argc, argv);
        if (options.version) {
            return prkos::printBuildInfo("seed-and-sprocket");
        }
        if (options.help) {
            std::fputs(seedAndSprocket::usage().c_str(), stdout);
            return 0;
        }
        for (;;) {
            seedAndSprocket::Game game(options);
            int result = game.run();
            if (result != 4) {
                return result;
            }
            options.level.clear();
            options.fullGrass = !options.fullGrass;
            options.grassMode.clear();
            options.focus.reset();
        }
    } catch (const std::invalid_argument& error) {
        std::fprintf(stderr, "seed-and-sprocket: %s\n\n%s", error.what(), seedAndSprocket::usage().c_str());
        return 2;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "seed-and-sprocket: %s\n", error.what());
        return 1;
    }
}
