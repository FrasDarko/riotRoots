#include "prkos/platform/sdl.hpp"

#include <stdexcept>
#include <string>

namespace prkos::platform {
void checkSdl(bool success, const char* operation) {
    if (!success) {
        throw std::runtime_error(std::string(operation) + ": " + SDL_GetError());
    }
}
} // namespace prkos::platform
