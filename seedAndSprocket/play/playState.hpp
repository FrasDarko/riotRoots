/// @file
/// @brief The state of play as numbers, to compare two sessions: the same numbers, bit for bit, mean that
/// play stands the same and will go on the same with the same commands.
/// @details Every batter's body, swing and aim, every Crawler's pose and every seed, in their order. Not in
/// it: what only a drawer reads. A digest of it, carried on from frame to frame, says in one number whether
/// two runs were the same all the way.
///
/// @code
///   std::uint64_t digest = digestStart;
///   session.step(frameSeconds, sources);
///   digest = digestOf(playState(session), digest);
/// @endcode
#pragma once
#include <cstdint>
#include <span>
#include <vector>

namespace seedAndSprocket::play {
class Session;

/// @return The state of every character and seed. Its length changes with their number.
std::vector<double> playState(const Session& session);
/// @return What happened in the last step (Session::events), each event with all it says, in their order.
std::vector<double> playEvents(const Session& session);

/// The digest of nothing.
inline constexpr std::uint64_t digestStart = 0xcbf29ce484222325u;
/// @return A digest of the bits of `state` and of all before it (FNV-1a).
std::uint64_t digestOf(std::span<const double> state, std::uint64_t before = digestStart);
} // namespace seedAndSprocket::play
