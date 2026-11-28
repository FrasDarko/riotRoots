#include "riot/buildInfo.hpp"

#include <cstdio>

int riot::printBuildInfo(const char* application) {
    return std::printf("%s %s (%s)\n", application, RIOT_VERSION, RIOT_PHASE) < 0 ? 1 : 0;
}
