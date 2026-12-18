/// @file
/// @brief The Course page's world: the course being edited, its rasterisation, and the play session on it.
/// @details A `Session` borrows the arena it plays in. The Course page edits the course while the game runs,
/// so the arena's solid is a `LiveSolid`: a stable object that answers from whichever rasterised course is
/// current. `edit` rasterises the polygons again (as the prototype's `rasterise` does) and swaps the map in;
/// the session - its batters, Crawlers and seeds - goes on playing on it without being reset. `load` (a
/// level, an import) and `rebuild` (other players) make the session anew, characters at the course's spawns.
///
/// The seeds' predicted paths are not recomputed by an edit (as in the prototype, they were made when the
/// seed was thrown or struck).
///
/// @code
///   puppetworks::SharedTuning tuning(assets / "seeds/kinds.json");
///   puppetworks::Playfield field(tuning, seedAndSprocket::play::loadCourse(assets /
///   "courses/test-level.json")); field.edit(editor.polygons());                    // a rectangle was added:
///   the game goes on field.session().step(1.0 / 60, sources); field.load(otherCourse); // everyone back at
///   the spawns
/// @endcode
#pragma once
#include "play/course.hpp"
#include "play/session.hpp"
#include "workbench/courseEditing.hpp"
#include "workbench/players.hpp"
#include "workbench/sharedTuning.hpp"

#include <memory>
#include <optional>

namespace puppetworks {

/// @return A course of a flat floor only, as the prototype's "Flat floor only": one slab from y = 560 down to
/// the bottom of the 3200 x 700 units, the spawns at their defaults.
seedAndSprocket::play::Course flatCourse();

/// @brief A solid that reads the course map currently in force.
struct LiveSolid {
    const prkos::collision::SolidMap* map = nullptr;
    bool operator()(double x, double y) const {
        return map->solid(x, y);
    }
};

class Playfield {
public:
    Playfield(SharedTuning& tuning, seedAndSprocket::play::Course course,
              PlayersSetup players = PlayersSetup::standard());
    Playfield(const Playfield&) = delete;
    Playfield& operator=(const Playfield&) = delete;

    seedAndSprocket::play::Session& session() {
        return *session_;
    }
    const seedAndSprocket::play::Session& session() const {
        return *session_;
    }
    const seedAndSprocket::play::Course& course() const {
        return course_;
    }
    const PlayersSetup& players() const {
        return players_;
    }

    /// @brief New polygons on the same course: rasterised again, the session untouched.
    void edit(Polygons polygons);
    /// @brief Another course: the session made anew with everyone at its spawns.
    void load(seedAndSprocket::play::Course course);
    /// @brief The same course with other players (counts or owners): the session made anew.
    void setPlayers(const PlayersSetup& players);
    /// @brief The session made anew on the same course.
    void restart();

    /// @brief The character the source drives (a batter or Crawler), if it drives one.
    std::optional<seedAndSprocket::play::CharacterRef> driven(int source) const;
    /// @brief Put a character at a point of the course (the Place player tool): a batter anew at rest, a
    /// Crawler out of the level upward over the ground below.
    void placeCharacter(seedAndSprocket::play::CharacterRef who, prkos::math::Vec2 at);
    /// @brief A character back at its spawn (R).
    void respawn(seedAndSprocket::play::CharacterRef who);
    /// @brief A Crawler pitches a seed to the batter nearest to it. @return The seed's id, 0 for none.
    std::uint32_t pitch(int crawler);
    /// @brief Remove every seed.
    void clearSeeds();

private:
    void rasterise();
    void makeSession();

    SharedTuning& tuning_;
    seedAndSprocket::play::Course course_;
    std::unique_ptr<seedAndSprocket::play::CourseMap> map_;
    LiveSolid live_;
    seedAndSprocket::play::Arena arena_;
    PlayersSetup players_;
    std::unique_ptr<seedAndSprocket::play::Session> session_;
};

} // namespace puppetworks
