/// @file
/// @brief Quality presets (`michelson-morley.profile/1`) and what Aether's planner made of them: requested
/// and accepted images side by side, with the reason for every difference.
/// @details A preset names a base profile of Aether (`aether::Profile`), a quality step below it, whether the
/// light transfer may run, a memory budget, the preview's output size and the margin. MichelsonMorley keeps
/// no table of its own: the profiles' shares come from `aether::profileSpec`, the plan from
/// `aether::planTargets`, and every number shown is one of theirs.
///
/// `comparePlan` plans twice: the request (the base profile alone: step 0, no memory limit) and what Aether
/// accepts (with the step and the memory). For each target it shows both sizes, the area, metres per cell,
/// bytes and copies, and why they differ: the quality step at which the planner first changed that target
/// (found by planning each step in turn), or the memory limit (`TargetPlan::limitedBy`), or why the transfer
/// is off. Targets that share one grid are grouped: a change of one changes all of them.
///
/// Settings that reallocate (sizes, profile, step, memory) are edited as a proposal and applied on release or
/// by Apply (`ProfileEdit`); Revert and Reset to Profile are there too. The profile's budget origin is
/// labelled ("local", or a simulated SOKRAT budget); writing a profile never changes the game's settings.
/// 3D shadow resolution: unavailable (no renderer link).
///
/// @code
///   using namespace michelsonMorley;
///   ProfileReadResult read = readProfile(text);
///   PlanComparison plan = comparePlan(read.profile, aether::visibleRect(sceneView(scene.camera)));
///   for (const TargetRow& row : plan.rows) {
///       table(row.name, row.requested, row.accepted, row.bytes, row.reason);   // "light 512 x 288 -> 362 x
///       204"
///   }
///   ProfileEdit edit(read.profile);
///   edit.proposed.memoryBytes = 64u << 20;            // the slider moves: nothing reallocates yet
///   if (released) { edit.apply(); }                   // now the preview plans with it
/// @endcode
#pragma once
#include "studio/previewRun.hpp"
#include "studio/readFields.hpp"

#include "prkos/aether/quality.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace michelsonMorley {
inline constexpr std::string_view profileSchema = "michelson-morley.profile/1";

/// @brief A quality preset document.
struct QualityProfileDocument {
    std::string schema{profileSchema};
    std::string id = "medium", name = "Medium";
    prkos::aether::Profile base = prkos::aether::Profile::Medium; ///< The preview starts at Medium.
    int step = 0;
    bool transfer = true;
    std::optional<std::uint64_t> memoryBytes{};
    prkos::aether::GridSize output{960, 540}; ///< The preview's output (16:9 like the reference viewport).
    double marginM = 2;
    std::string budgetOrigin = "local"; ///< "local", or "sokrat (simulated)": where the budget comes from.
    nlohmann::ordered_json extras = nlohmann::ordered_json::object();

    QualityChoice choice() const {
        return {.profile = base, .step = step, .transfer = transfer, .memoryBytes = memoryBytes};
    }
    bool operator==(const QualityProfileDocument&) const = default;
};

struct ProfileReadResult {
    QualityProfileDocument profile;
    std::vector<ReadProblem> problems{};
    std::vector<std::string> unknownFields{};
    bool ok() const {
        return problems.empty();
    }
};
ProfileReadResult readProfile(std::string_view text);
/// @return Two-space indented JSON with a final newline, fixed key order, unknown fields kept.
std::string writeProfile(const QualityProfileDocument& profile);

/// @brief One of Aether's profiles as `profileSpec` gives it (for the table of 10.1).
struct ProfileRow {
    prkos::aether::Profile profile{};
    std::string name{};
    prkos::aether::ProfileSpec spec{};
};
/// @return Low, Medium, High, Ultra from Aether.
std::vector<ProfileRow> profileTable();

/// @brief One target of a plan, requested and accepted.
struct TargetRow {
    std::string name{};  ///< Aether's target name: sharp, soft, composite, density, velocity, emission, ...
    std::string group{}; ///< The targets sharing its grid, e.g. "emission + occlusion + light".
    bool requestedUsed = false, acceptedUsed = false;
    prkos::aether::GridSize requested{}, accepted{};
    prkos::aether::PlaneRect area{};  ///< Accepted.
    double cellM = 0;                 ///< Accepted metres per cell.
    int bytesPerCell = 0, copies = 0; ///< As planned for the GPU.
    std::uint64_t bytes = 0;          ///< Accepted; planned, not measured.
    std::string reason{};             ///< Why accepted differs from requested; empty when it does not.
};
/// @brief Targets that share one grid.
struct TargetGroup {
    std::string name{};
    std::vector<std::string> targets{};
};
struct PlanComparison {
    prkos::aether::TargetPlan requested{}, accepted{};
    std::vector<TargetRow> rows{};
    std::vector<TargetGroup> groups{};
    std::vector<std::string> notes{};
};
/// @brief Plan a preset for a view (see the file comment).
PlanComparison comparePlan(const QualityProfileDocument& profile, const prkos::aether::PlaneRect& visible);
/// @overload
PlanComparison comparePlan(const QualityChoice& choice, prkos::aether::GridSize output,
                           const prkos::aether::PlaneRect& visible, double marginM);

/// @brief A preset being edited: changes wait in `proposed` until `apply` (on release or Apply).
struct ProfileEdit {
    QualityProfileDocument applied, proposed, original;
    explicit ProfileEdit(QualityProfileDocument start) : applied(start), proposed(start), original(start) {}
    /// @return Whether the proposal differs from what is applied.
    bool pending() const {
        return !(proposed == applied);
    }
    /// @return The fields the proposal changes, "output: 960 x 540 -> 1920 x 1080", before applying them.
    std::vector<std::string> changes() const;
    void apply() {
        applied = proposed;
    }
    void revert() {
        proposed = applied;
    }
    /// @brief Back to the preset as opened (the base profile's values).
    void resetToProfile() {
        proposed = original;
    }
};
} // namespace michelsonMorley
