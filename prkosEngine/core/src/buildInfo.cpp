#include "prkos/core/buildInfo.hpp"

#include <cstdio>

int prkos::printBuildInfo(const char* application) {
    return std::printf("%s %s\n", application, PRKOS_VERSION) < 0 ? 1 : 0;
}
