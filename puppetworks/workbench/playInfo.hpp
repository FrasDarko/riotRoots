/// @file
/// @brief The explanations the Course page's cards write under their sliders, from the numbers as they are:
/// the Crawler's size and gait, the swing's way of working, the pod's pitch and hit, and the hit timing's
/// window, ways, lead and wait.
/// @details The prototype's `crawlInfo`, the swing card's text, `ballInfo` and `timInfo`, ported with their
/// words. A text is a list of lines; a line has a bold lead-in (may be empty) and its text. Numbers are
/// written as the prototype's JavaScript does: whole numbers without decimals, fixed decimals where it
/// uses `toFixed`.
///
/// @code
///   const std::vector<puppetworks::InfoLine> lines =
///       puppetworks::timingInfo(session.tuning, kinds, help.lastWindow, session.timeScale,
///       reaction.spreadMs());
///   for (const auto& line : lines) { bold(line.lead); text(line.text); }
/// @endcode
#pragma once
#include "play/batter.hpp"
#include "play/seeds.hpp"
#include "play/session.hpp"

#include <optional>
#include <string>
#include <vector>

namespace puppetworks {

/// @brief One line of an explanation: a bold lead-in and the rest.
struct InfoLine {
    std::string lead;
    std::string text;
};

/// @return A number as JavaScript prints it in a string: `0.65`, `1`, `20`.
std::string plainNumber(double value);

/// @return The contact pattern shown in the Crawler card and the live course overlay.
const char* crawlerGaitName(prkos::crawler::GaitKind kind);
/// @return The machine's size and the gait it reaches on open ground.
std::vector<InfoLine> crawlerInfo(const prkos::crawler::Dimensions& dimensions,
                                  const seedAndSprocket::play::CrawlerTuning& steer, double batterWidthUnits);
/// @return How the swing works in the chosen mode.
std::string swingInfo(const seedAndSprocket::play::SwingSettings& settings, double twoHandsFrom);
/// @return What the pod card says of the pitch and the hit with the numbers set.
std::string podInfo(const seedAndSprocket::play::ThrowTuning& pitch,
                    const seedAndSprocket::play::ShotTuning& shot,
                    const seedAndSprocket::play::TimingTuning& timing);
/// @brief The Hit timing card's text.
/// @param window The last pod's window (`BattingHelp::lastWindow`), or none: a usual pitch.
/// @param timeScale The session's slow motion.
/// @param measuredSpreadMs The reaction test's spread, 0 for none.
std::vector<InfoLine> timingInfo(const seedAndSprocket::play::TimingTuning& timing,
                                 const seedAndSprocket::play::ShotTuning& shot,
                                 const std::optional<seedAndSprocket::play::WindowStat>& window,
                                 double timeScale, double measuredSpreadMs);

/// @return The preset the timing settings are, if any.
std::optional<seedAndSprocket::play::TimingPreset>
presetOf(const seedAndSprocket::play::TimingTuning& timing);

} // namespace puppetworks
