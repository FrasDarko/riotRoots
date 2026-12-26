/// @file
/// @brief A strip of what the Layers page shows: twelve moments of it, one after the other.
/// @details What is laid out follows the state. A strike goes from its press past its contact, over the state
/// she is in and with the turn she is in the middle of: the angle set is that of the contact. Without one a
/// run is laid out over a stride, a turn over all the way round, a leap from wall to wall, the air from the
/// jump's full speed upwards to the same speed down, and what is left over a second and a bit. She is played
/// there, step by step, at the game's speed, so every picture is the one the game would show.
///
/// @code
///   puppetworks::LayerStrip strip(animation, bench.controls);
///   do {
///       draw(strip.bench().solved());            // strip.picture() of LayerStrip::pictures
///   } while (strip.next());
/// @endcode
#pragma once
#include "workbench/layerBench.hpp"

namespace puppetworks {

class LayerStrip {
public:
    static constexpr int pictures = 12;
    /// Which picture of a strike is its contact.
    static constexpr int contactPicture = 5;

    /// @param animation Borrowed. @param shown What the page shows.
    LayerStrip(const prkos::layers::Animation& animation, const LayerControls& shown);
    /// @brief On to the next picture. @return Whether there was one.
    bool next();
    /// @return The number of this picture, from 0.
    int picture() const {
        return picture_;
    }
    const LayerBench& bench() const {
        return bench_;
    }

private:
    void play(double seconds);
    /// The state and the vertical speed of a jump at this picture.
    void setFlight();

    const prkos::layers::Animation* animation_;
    LayerBench bench_;
    bool flies_ = false;
    int picture_ = 0;
};

} // namespace puppetworks
