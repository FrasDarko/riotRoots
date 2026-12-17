/// @file
/// @brief Scope-bound ownership and error reporting for SDL resources.
/// @details SDL hands out raw pointers that must be released with a matching function. SdlOwner ties
/// that release to scope, so a throw or early return can never leak a window, texture or device.
///
/// @code
///   using prkos::platform::SdlOwner;
///   using prkos::platform::checkSdl;
///
///   SdlOwner<SDL_Surface, SDL_DestroySurface> image(SDL_LoadPNG("plate.png"));
///   checkSdl(image != nullptr, "Load plate");      // throws "Load plate: <SDL reason>"
///   // image is destroyed automatically at the end of the scope
/// @endcode
#pragma once
#include <SDL3/SDL.h>
#include <memory>

namespace prkos::platform {
/// @brief Invoke the matching SDL destruction function when a resource leaves scope.
template <auto destroy> struct SdlDelete {
    template <class Resource> void operator()(Resource* resource) const {
        destroy(resource);
    }
};

/// @brief Move-only owner of an SDL resource with its specific destruction operation.
template <class Resource, auto destroy> using SdlOwner = std::unique_ptr<Resource, SdlDelete<destroy>>;

/// @brief Throw std::runtime_error carrying the SDL diagnostic when a named operation failed.
/// @param success Result of the SDL call.
/// @param operation Short English description used as the message prefix.
void checkSdl(bool success, const char* operation);
} // namespace prkos::platform
