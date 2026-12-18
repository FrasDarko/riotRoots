/// @file
/// @brief Who plays in the Course page's session: how many batters and Crawlers, and which control source
/// owns which character.
/// @details The play library lets any number of batters and Crawlers play, each driven by at most one
/// control source (`seedAndSprocket::play::ControlAssignment`). The prototype had one of each and one
/// keyboard whose Tab switched between them (`setCtl`: "Drive: her / Drive: Crawler"). This is that,
/// generalised: a count of each kind, up to `maxSources` sources (the keyboard, then gamepad 1 ...) and for
/// every character the source that owns it (or none). A source drives the first character it owns until it
/// is told (or its switch key tells it) to drive another it owns.
///
/// The standard setting is the library's: source n owns batter n and Crawler n, batters first.
///
/// @code
///   puppetworks::PlayersSetup players = puppetworks::PlayersSetup::standard(2, 1);   // two batters, a
///   Crawler players.setOwner({CharacterKind::Batter, 1}, /*source=*/1);                      // the pad
///   plays the second players.apply(session.controls());
/// @endcode
#pragma once
#include "play/controls.hpp"
#include "play/session.hpp"

#include <string>
#include <vector>

namespace puppetworks {

class PlayersSetup {
public:
    static constexpr int maxPerKind = 4;
    static constexpr int maxSources = 2;

    /// @brief `batters` and `crawlers` (each 0 .. `maxPerKind`) with source n owning batter n and Crawler n.
    static PlayersSetup standard(int batters = 1, int crawlers = 1, int sources = maxSources);

    int batters() const {
        return int(batterOwner_.size());
    }
    int crawlers() const {
        return int(crawlerOwner_.size());
    }
    int sources() const {
        return sources_;
    }
    /// @brief Set the counts (held to 0 .. `maxPerKind`). A new character's owner is source n for its n-th
    /// of its kind when there is one, else none; the others keep theirs.
    void setCounts(int batters, int crawlers);
    /// @return The source that owns the character, -1 none.
    int ownerOf(seedAndSprocket::play::CharacterRef character) const;
    /// @brief Let `source` (-1: none) own the character.
    void setOwner(seedAndSprocket::play::CharacterRef character, int source);
    /// @return What each source owns, batters first, in the order of their indices.
    std::vector<std::vector<seedAndSprocket::play::CharacterRef>> owned() const;
    /// @brief Give a session's control assignment this setting (each source drives its first character).
    void apply(seedAndSprocket::play::ControlAssignment& controls) const;
    /// @return The session setup these counts make.
    seedAndSprocket::play::SessionSetup sessionSetup() const;

    bool operator==(const PlayersSetup&) const = default;

private:
    std::vector<int> batterOwner_, crawlerOwner_;
    int sources_ = maxSources;
};

/// @return "Batter 1", "Crawler 2": a character's name for a button.
std::string characterName(seedAndSprocket::play::CharacterRef character);
/// @return "Keyboard", "Gamepad 1": a control source's name.
std::string sourceName(int source);

} // namespace puppetworks
