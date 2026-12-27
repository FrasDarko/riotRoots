/// @file
/// @brief The bar at the window's foot: the playback of every page (workbench/playback.hpp) and "Export as
/// default", which makes what is tuned on any of them the movement the programs start with
/// (workbench/movementExporter.hpp).
/// @details Pause and play, one frame, the speed as a slider and as buttons. Its keys work on every page
/// while no text field has the keyboard: P pauses and plays, `.` plays one frame, Page Down and Page Up go
/// through the speeds. The shell draws it under the open page.
///
/// @code
///   playbackKeys(playback);                              // before the page, inside an ImGui frame
///   page.frame(...);                                     // in what `playbackBarHeight` leaves
///   playbackBar(playback, exporter, tuning);
/// @endcode
#pragma once

namespace puppetworks {
class MovementExporter;
class Playback;
struct SharedTuning;

void playbackKeys(Playback& playback);
/// @return What the bar needs at the foot, the spacing above it included.
float playbackBarHeight();
void playbackBar(Playback& playback, MovementExporter& exporter, const SharedTuning& tuning);

} // namespace puppetworks
