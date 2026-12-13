// Riot Roots: process entry point. Everything interesting is in game/.
#include "game/game.hpp"
#include "riot/core/buildInfo.hpp"

#include <cstdio>
#include <exception>

int main(int argc, char** argv) {
    try {
        const riotRoots::Options options = riotRoots::parseOptions(argc, argv);
        if (options.version) {
            return riot::printBuildInfo("riot-roots");
        }
        if (options.help) {
            std::fputs(riotRoots::usage().c_str(), stdout);
            return 0;
        }
        riotRoots::Game game(options);
        return game.run();
    } catch (const std::invalid_argument& error) {
        std::fprintf(stderr, "riot-roots: %s\n\n%s", error.what(), riotRoots::usage().c_str());
        return 2;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "riot-roots: %s\n", error.what());
        return 1;
    }
}
