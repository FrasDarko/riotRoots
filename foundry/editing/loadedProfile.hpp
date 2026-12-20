/// @file
/// @brief The movement profile the editor works with: read once from the file Puppetworks exported, kept for
/// the rulers and the playground generator, read again on request.
/// @details A file that is no valid profile leaves the last valid one in force and says which field is wrong.
/// No level depends on it: everything but the units and levels made from it works without one.
/// @code
///   foundry::LoadedProfile profile;
///   if (!profile.load("batter.json")) { message = profile.problem(); }
///   const foundry::SnapGrid snap = foundry::snapGrid(grid, profile.get());
/// @endcode
#pragma once
#include "prkos/motion/profile/movementProfile.hpp"

#include <exception>
#include <filesystem>
#include <optional>
#include <string>

namespace foundry {

class LoadedProfile {
public:
    /// @brief Read a file, the same one again included.
    /// @return Whether it is in force now; otherwise `problem` says why, and the last valid one stays.
    bool load(const std::filesystem::path& path) {
        try {
            profile_ = prkos::profile::load(path);
            path_ = path;
            problem_.clear();
            return true;
        } catch (const std::exception& error) {
            problem_ = error.what();
            return false;
        }
    }
    /// @return The profile in force, or null before the first valid one.
    const prkos::profile::MovementProfile* get() const {
        return profile_ ? &*profile_ : nullptr;
    }
    /// @return Where it came from.
    const std::filesystem::path& path() const {
        return path_;
    }
    /// @return Why the last attempt failed; empty after a success.
    const std::string& problem() const {
        return problem_;
    }

private:
    std::optional<prkos::profile::MovementProfile> profile_;
    std::filesystem::path path_;
    std::string problem_;
};

} // namespace foundry
