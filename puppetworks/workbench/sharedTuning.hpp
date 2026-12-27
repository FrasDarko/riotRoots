/// @file
/// @brief The tuning the Curves and Course pages share: one struct, so a change on either page is the same
/// change.
/// @details The movement's numbers (`MovementTuning`, what the Curves page's charts and the physics panel
/// edit) and the play library's tunings (`SessionTuning`: the Crawler, the swing, the pitch, the shot, the
/// timing, the meet, the batter's motion) with the seed kinds. The batter's physics model - the engine
/// object the session steps her body with and the Curves page's charts read - is the one in
/// `session.batter.model`: the Curves page's `refreshModel` and the Course page's cards act on it alike.
/// The build's own numbers are kept beside for the panels' "Defaults" and marks. What the pages set of her
/// movement and play can be saved and opened again (play/tuningFile.hpp); a running game reads that file too.
/// The workbench starts from the default movement (play/defaultMovement.hpp).
///
/// It is not copyable or movable: the seed kinds borrow the behaviours and a session borrows all of it.
///
/// @code
///   puppetworks::SharedTuning tuning(assets / "seeds/kinds.json");
///   tuning.openMovement(seedAndSprocket::play::defaultMovement(assets));
///   puppetworks::refreshModel(tuning.model(), tuning.movement);      // after the movement was edited
///   tuning.session.timing.reactMs = 220;                              // the Course page's cards
/// @endcode
#pragma once
#include "play/session.hpp"
#include "workbench/movementTuning.hpp"

#include <filesystem>

namespace puppetworks {

struct SharedTuning {
    /// @param seedKinds The kinds' file; empty: the pod alone.
    /// @throws std::runtime_error for a file that cannot be read.
    explicit SharedTuning(const std::filesystem::path& seedKinds = {});
    SharedTuning(const SharedTuning&) = delete;
    SharedTuning& operator=(const SharedTuning&) = delete;

    MovementTuning movement;
    MovementTuning movementDefaults;
    seedAndSprocket::play::SessionTuning session;
    seedAndSprocket::play::SessionTuning sessionDefaults;
    seedAndSprocket::play::SeedBehaviours behaviours;
    seedAndSprocket::play::SeedKinds kinds;
    seedAndSprocket::play::SeedKinds kindsDefaults;
    /// Counts every edit of the movement tuning, on either page: what is derived from it is made again.
    std::uint64_t movementRevision = 0;

    /// @brief Open a file of play tunings, on both pages.
    /// @throws std::runtime_error naming what is wrong with it; nothing has changed then.
    void open(const std::filesystem::path& path);
    /// @brief Open a folder like the default movement's: the tunings and the layered animation, on every
    /// page.
    /// @throws std::runtime_error naming what is wrong with a file; nothing has changed then.
    void openMovement(const std::filesystem::path& folder);

    /// @return The batter's physics model: the movement tuning's, as the session steps with it.
    prkos::platformer::Model& model() {
        return session.batter.model;
    }

private:
    /// The pages' movement as the model has it.
    void takeModel();
};

} // namespace puppetworks
