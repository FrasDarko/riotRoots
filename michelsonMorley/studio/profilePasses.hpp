/// @file
/// @brief The Profile panel's rules (work order MM_10): the passes behind every planned target, what a
/// proposed change will do before it is applied, refusals that keep the last valid profile, what Aether
/// accepted below the request, the budget's origin, and which parts of an effect go into which target.
/// @details Everything here is read from Aether: the targets from `planTargets` (qualityProfile.hpp's
/// `comparePlan`), their passes, formats and lifetimes from `planGpu`, the simulation's quality from the
/// scenario `makeScenario` would build. Nothing is a second table of constants.
///
/// - **Passes** (10.2). For each target: the GPU passes that write it (its owner), the resources those
///   passes read (its dependencies; a resource read from its own last state is marked "(last)"), the
///   format and whether it is kept between frames, as planned. Sharp elements drawn at the output's size
///   have no image of their own (they go straight onto the composite); the transfer's targets have none
///   while the transfer is off. GPU time is "N/A" in the plan; `measuredGpuTime` reads it from a frame the
///   GPU drew pass by pass (fence times, labelled so).
/// - **Proposal** (10.3 point 1). `proposalEffect` lists the targets whose accepted grid would change,
///   grouped by the grid they share (one changed size changes the whole group), and whether the history
///   replays: the simulation's quality is part of a run's history (previewRun.hpp), so a new profile, step,
///   transfer or memory limit may rebuild the same step from step 0, while a new output size never does.
/// - **Refusal** (10.3 point 3). `applyProposal` applies only a valid proposal; otherwise the applied
///   profile stays and the reasons are returned. A budget too small for what was asked is not a refusal:
///   Aether plans less, and `acceptedBelowRequest` says what and why.
/// - **Budget origin** (10.3 point 6). A profile's budget is MichelsonMorley's own ("local") unless the
///   document says it simulates SOKRAT's input; no SOKRAT is connected either way and writing a profile
///   never changes the game's settings.
///
/// @code
///   using namespace michelsonMorley;
///   const PlanComparison now = comparePlan(edit.applied, visible), next = comparePlan(edit.proposed,
///   visible); for (const TargetPass& p : targetPasses(now.accepted)) { row(p.target, join(p.owners),
///   p.format); } const ProposalEffect effect = proposalEffect(now, next, scene, edit.applied.choice(),
///                                                edit.proposed.choice());
///   for (const std::string& line : effect.lines) { show(line); }    // "emission + occlusion + light: ..."
///   if (const ProfileApply done = applyProposal(edit); !done.applied) { show(done.refused); }
/// @endcode
#pragma once
#include "studio/previewRun.hpp"
#include "studio/previewScene.hpp"
#include "studio/qualityProfile.hpp"

#include "prkos/aether/definition.hpp"
#include "prkos/aether/gpuPlan.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace michelsonMorley {
/// @return "RGBA16F", "RG16F", "R16F", "R8" or "buffer".
const char* formatName(prkos::aether::GpuFormat format);

/// @brief Where one planned target comes from in Aether's GPU plan.
struct TargetPass {
    std::string target{}; ///< sharp, soft, composite, density, velocity, emission, occlusion, light.
    std::vector<std::string> owners{}; ///< The GPU passes that write it ("splats", "inputs").
    std::vector<std::string> reads{};  ///< What those passes read; "density (last)": its own last state.
    std::string format{};              ///< As planned ("RGBA16F"); empty without an image of its own.
    bool history = false;              ///< Kept from frame to frame (never shares memory).
    std::string frequency{};           ///< "every frame", "every frame, kept between frames".
    std::string sharesWith{};          ///< The resource whose memory it reuses (aliasing), if any.
    std::string note{};                ///< Why it has no image of its own, or a format that disagrees.
    std::string gpuTime = "N/A";       ///< The plan has no time: see `measuredGpuTime`.
};
/// @return One entry per target of `TargetPlan`, in comparePlan's row order.
std::vector<TargetPass> targetPasses(const prkos::aether::TargetPlan& plan);
/// @return The fence time of the passes that write a target in a frame the GPU drew pass by pass
/// ("0.42 ms (fence: splats + inputs)"), or "N/A: ..." with the reason (drawn by the CPU reference, not
/// timed pass by pass, no pass of the frame writes it).
std::string measuredGpuTime(const TargetPass& pass, const PreviewFrame* frame);

/// @brief A plan's memory, all of it planned (an estimate, never a measurement).
struct PlannedMemory {
    std::uint64_t images = 0;         ///< TargetPlan::imageBytes: the targets with their copies.
    std::uint64_t transferLevels = 0; ///< TargetPlan::transferBytes: the R-HRC levels.
    std::uint64_t gpu = 0;            ///< planGpu: every resource Aether creates, after sharing memory.
    std::uint64_t gpuWithoutSharing = 0;
    std::uint64_t history = 0; ///< Of `gpu`: what is kept from frame to frame.
};
PlannedMemory plannedMemory(const prkos::aether::TargetPlan& plan);

/// @return Why a profile cannot be applied; empty when it can.
std::vector<std::string> checkProfile(const QualityProfileDocument& profile);

/// @brief What `applyProposal` did.
struct ProfileApply {
    bool applied = false;
    std::vector<std::string> refused{}; ///< The reasons; the last valid profile stays applied.
};
/// @brief Apply the proposal when it is valid; otherwise keep what is applied and say why.
ProfileApply applyProposal(ProfileEdit& edit);

/// @brief One target whose accepted grid a proposal changes.
struct TargetChange {
    std::string target{}, group{};
    prkos::aether::GridSize from{}, to{};
    bool usedBefore = false, usedAfter = false;
};
/// @brief What applying a proposal would change, shown before it is applied.
struct ProposalEffect {
    std::vector<TargetChange> targets{}; ///< In table order.
    std::vector<std::string> lines{};    ///< Grouped: "emission + occlusion + light: 512 x 288 -> 362 x 204".
    bool replays = false;                ///< The history is rebuilt from step 0 to the same step.
    std::string replayNote{};            ///< Why, or why not, for people.
};
ProposalEffect proposalEffect(const PlanComparison& applied, const PlanComparison& proposed,
                              const PreviewScene& scene, const QualityChoice& from, const QualityChoice& to);

/// @return Whether a scenario of `scene` with quality `to` has another history than with `from`.
bool qualityReplaysHistory(const PreviewScene& scene, const QualityChoice& from, const QualityChoice& to);

/// @return One line per target Aether accepted below the request ("light 512 x 288 -> 362 x 204: memory:
/// ..."), and the transfer switched off with its reason; empty when the request was taken as it is.
std::vector<std::string> acceptedBelowRequest(const PlanComparison& plan);

/// @return The budget's origin for people: "local profile (MichelsonMorley), not SOKRAT" for "local".
std::string budgetOriginLabel(std::string_view origin);

/// @brief The parts of an effect that go into one target (10.2: "which components enter which target").
struct TargetComponents {
    std::string target{};
    std::vector<std::string> parts{}; ///< "emitter fire", "light flash", "medium puff".
};
/// @return Targets with the effect's emitters, lights and medium events that write them.
std::vector<TargetComponents> targetComponents(const prkos::aether::EffectDefinition& effect);
} // namespace michelsonMorley
