// Seed & Sprocket: process entry point. Everything interesting is in game/.
#include "game/game.hpp"
#include "prkos/core/buildInfo.hpp"

#include <cstdio>
#include <exception>

int main(int argc, char** argv) {
    try {
        const seedAndSprocket::Options options = seedAndSprocket::parseOptions(argc, argv);
        if (options.version) {
            return prkos::printBuildInfo("seed-and-sprocket");
        }
        if (options.help) {
            std::fputs(seedAndSprocket::usage().c_str(), stdout);
            return 0;
        }
        seedAndSprocket::Game game(options);
        return game.run();
    } catch (const std::invalid_argument& error) {
        std::fprintf(stderr, "seed-and-sprocket: %s\n\n%s", error.what(), seedAndSprocket::usage().c_str());
        return 2;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "seed-and-sprocket: %s\n", error.what());
        return 1;
    }
}
