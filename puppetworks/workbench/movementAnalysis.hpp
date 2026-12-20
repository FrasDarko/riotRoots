/// @file
/// @brief The Course page's Movement Analysis: PuppetMaster's measurement of the batter as tuned now, run
/// beside the page, kept with the tuning it belongs to, and written as the profile Foundry reads.
/// @details The measurement runs on a thread of its own with a copy of the tuning, in sessions and on courses
/// of its own: the page's course and the game on it go on untouched. A result is stale from the first edit of
/// the movement after it was started (`SharedTuning::movementRevision`); a stale one is still shown, and is
/// not exported. Everything here is kept in memory.
///
/// @code
///   MovementAnalysis analysis;
///   analysis.run(tuning);                                   // the button
///   analysis.update();                                      // each frame: takes a finished result
///   if (analysis.obstacle(tuning).empty()) { analysis.save(tuning, "batter.json"); }
/// @endcode
#pragma once
#include "puppetMaster/capabilities.hpp"
#include "puppetMaster/measurement.hpp"
#include "workbench/playInfo.hpp"
#include "workbench/sharedTuning.hpp"

#include <cstdint>
#include <filesystem>
#include <future>
#include <optional>
#include <string>
#include <vector>

namespace puppetworks {

class MovementAnalysis {
public:
    /// @brief Start measuring the batter as she is tuned now. Nothing happens while one runs.
    void run(const SharedTuning& tuning);
    bool running() const {
        return pending_.valid();
    }
    /// @brief Take the result of a measurement that is done; a failure is in `problem`.
    void update();
    /// @brief Wait for the one that runs, then `update`.
    void finish();

    /// @return The last result, or null before the first.
    const seedAndSprocket::puppetMaster::Analysis* result() const {
        return result_ ? &*result_ : nullptr;
    }
    /// @return Why the last measurement ended without a result; empty otherwise.
    const std::string& problem() const {
        return problem_;
    }
    /// @return Whether the movement was edited since the result was asked for.
    bool stale(const SharedTuning& tuning) const {
        return result_ && resultRevision_ != tuning.movementRevision;
    }
    /// @return Why the result cannot be exported now; empty when it can.
    std::string obstacle(const SharedTuning& tuning) const;
    /// @brief Write the profile. @throws std::runtime_error with the obstacle, or when it cannot be written.
    void save(const SharedTuning& tuning, const std::filesystem::path& path) const;

private:
    std::future<seedAndSprocket::puppetMaster::Analysis> pending_;
    std::uint64_t pendingRevision_ = 0, resultRevision_ = 0;
    std::optional<seedAndSprocket::puppetMaster::Analysis> result_;
    std::string problem_;
};

/// @return A result as the table shows it: "6.34 m", "not available" or "failed".
std::string shownValue(const seedAndSprocket::puppetMaster::Result& result);
/// @return What the Crawler can do, read off its tuning: its size, its speeds, its hold, no jump.
std::vector<InfoLine> crawlerAbilities(const seedAndSprocket::puppetMaster::Capabilities& machine);

} // namespace puppetworks
