// Private to prkos::platformer: catching an edge a jump falls short of, and the pull-up onto it.
#pragma once
#include "stepFrame.hpp"

namespace prkos::platformer::detail {

// Falling, pressed against a face whose top is in reach and has room to stand: sets body.ledge and stops
// her there. Else it changes nothing.
void catchLedge(Body& body, const Frame& f);

// One step of the pull-up under way. Returns whether it went on: then the step is done; else she has let go
// (or the way is blocked) and falls from where she is.
// Precondition: body.ledge is set.
bool pullUp(Body& body, const Frame& f);

} // namespace prkos::platformer::detail
