/// @file
/// @brief "Export as default": what is tuned now becomes the movement that the game, Foundry and Puppetworks
/// start with (play/defaultMovement.hpp).
/// @details An export takes the tuning as it is at the press, measures on a thread of its own what the batter
/// can do with it (PuppetMaster, a few seconds) and writes the folder; the pages go on meanwhile, and what
/// is changed on them then is not in it. The former default is kept in the folder's `backups`, by date and
/// time. Where she can no longer do what a level is made to, such as jump, the export goes through without
/// the measures and says so: Foundry has no default profile then.
///
/// @code
///   MovementExporter exporter(seedAndSprocket::play::defaultMovement(assets));
///   exporter.start(tuning);                    // the button
///   exporter.update();                         // each frame: takes a finished one
///   ImGui::TextUnformatted(exporter.message().c_str());
/// @endcode
#pragma once
#include "workbench/sharedTuning.hpp"

#include <filesystem>
#include <future>
#include <string>

namespace puppetworks {

class MovementExporter {
public:
    /// @param folder The default movement's.
    explicit MovementExporter(std::filesystem::path folder) : folder_(std::move(folder)) {}

    /// @brief Export the tuning as it is now. Nothing happens while one runs.
    void start(const SharedTuning& tuning);
    bool running() const {
        return pending_.valid();
    }
    /// @brief Take the result of an export that is done.
    void update();
    /// @brief Wait for the one that runs, then `update`.
    void finish();

    /// @return What became of the last export, for the user; empty before the first.
    const std::string& message() const {
        return message_;
    }
    /// @return Whether the last one failed: the default movement is the former one then.
    bool failed() const {
        return failed_;
    }
    const std::filesystem::path& folder() const {
        return folder_;
    }

private:
    std::filesystem::path folder_;
    std::future<std::string> pending_; ///< Its message.
    std::string message_;
    bool failed_ = false;
};

} // namespace puppetworks
