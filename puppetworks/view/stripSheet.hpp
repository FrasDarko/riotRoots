/// @file
/// @brief The picture a strip is saved as: its moments side by side, shaded, and below them the same as black
/// silhouettes.
/// @code
///   StripSheet sheet;
///   sheet.set(i, count, view.photograph().get(), i == contact);    // for every one, in any order
///   sheet.save("strip.png");
/// @endcode
#pragma once
#include "prkos/platform/sdl.hpp"

#include <SDL3/SDL.h>

#include <string>

namespace puppetworks {

class StripSheet {
public:
    /// @brief The middle of a picture into its place.
    /// @param picture Clear where nothing was painted; as high as it shows of her.
    /// @param marked With a line under it: the contact.
    /// @throws std::runtime_error when SDL cannot.
    void set(int index, int count, SDL_Surface* picture, bool marked);
    void save(const std::string& path) const;

    static constexpr int cellWidth = 300, cellHeight = 240; ///< Of one moment, pixels.

private:
    prkos::platform::SdlOwner<SDL_Surface, SDL_DestroySurface> sheet_;
};

} // namespace puppetworks
