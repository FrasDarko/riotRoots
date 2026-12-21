#include "studio/profilePasses.hpp"

#include "studio/previewRun.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>

namespace michelsonMorley {
namespace aether = prkos::aether;

namespace {
std::string sizeText(aether::GridSize s) {
    return std::to_string(s.width) + " x " + std::to_string(s.height);
}

void addOnce(std::vector<std::string>& list, std::string item) {
    if (std::find(list.begin(), list.end(), item) == list.end()) {
        list.push_back(std::move(item));
    }
}

std::vector<const aether::Target*> targetsOf(const aether::TargetPlan& p) {
    // comparePlan's row order.
    return {&p.sharp, &p.soft, &p.composite, &p.density, &p.velocity, &p.emission, &p.occlusion, &p.light};
}

int resourceNamed(const aether::GpuPlan& gpu, std::string_view name) {
    for (std::size_t i = 0; i < gpu.resources.size(); ++i) {
        if (gpu.resources[i].name == name) {
            return int(i);
        }
    }
    return -1;
}

bool contains(const std::vector<int>& list, int value) {
    return std::find(list.begin(), list.end(), value) != list.end();
}
} // namespace

const char* formatName(aether::GpuFormat format) {
    switch (format) {
    case aether::GpuFormat::Rgba16F:
        return "RGBA16F";
    case aether::GpuFormat::Rg16F:
        return "RG16F";
    case aether::GpuFormat::R16F:
        return "R16F";
    case aether::GpuFormat::R8:
        return "R8";
    case aether::GpuFormat::Buffer:
        return "buffer";
    }
    return "?";
}

std::vector<TargetPass> targetPasses(const aether::TargetPlan& plan) {
    // GPU particles are left out (0): the preview simulates every particle on the CPU.
    const aether::GpuPlan gpu = aether::planGpu(plan, 0);
    std::vector<TargetPass> out;
    // An unused target has no name in the plan: the row order names it.
    static constexpr const char* names[] = {"sharp",    "soft",     "composite", "density",
                                            "velocity", "emission", "occlusion", "light"};
    const std::vector<const aether::Target*> targets = targetsOf(plan);
    for (std::size_t i = 0; i < targets.size(); ++i) {
        const aether::Target* target = targets[i];
        TargetPass pass;
        pass.target = target->name[0] != '\0' ? target->name : names[i];
        int resource = resourceNamed(gpu, pass.target);
        if (resource < 0 && pass.target == "sharp" && target->used()) {
            // Drawn at the output's own size: straight onto the composite, no image of its own.
            resource = resourceNamed(gpu, "composite");
            pass.note =
                "no image of its own: drawn straight onto the composite (the same size as the output)";
        }
        if (resource < 0) {
            if (pass.note.empty()) {
                pass.note = !target->used() && !plan.transferOn && !plan.transferOff.empty()
                                ? "not planned: " + plan.transferOff
                                : "not in Aether's GPU plan";
            }
            pass.frequency = "-";
            out.push_back(std::move(pass));
            continue;
        }
        const aether::GpuResource& r = gpu.resources[std::size_t(resource)];
        if (pass.note.empty()) {
            pass.format = formatName(r.format);
            if (target->used() && aether::formatBytes(r.format) != target->bytesPerCell) {
                pass.note = "the GPU plan's format has " + std::to_string(aether::formatBytes(r.format)) +
                            " bytes a cell, the target plan " + std::to_string(target->bytesPerCell);
            }
        } else {
            pass.format = formatName(r.format);
        }
        pass.history = r.history;
        pass.frequency = r.history ? "every frame, kept between frames" : "every frame";
        if (r.aliasOf >= 0) {
            pass.sharesWith = gpu.resources[std::size_t(r.aliasOf)].name;
        }
        for (const aether::GpuPass& p : gpu.passes) {
            if (!contains(p.writes, resource)) {
                continue;
            }
            addOnce(pass.owners, p.name);
            for (const int read : p.reads) {
                const aether::GpuResource& in = gpu.resources[std::size_t(read)];
                addOnce(pass.reads, read == resource || (in.history && contains(p.writes, read))
                                        ? in.name + " (last)"
                                        : in.name);
            }
        }
        out.push_back(std::move(pass));
    }
    return out;
}

PlannedMemory plannedMemory(const aether::TargetPlan& plan) {
    PlannedMemory m;
    m.images = plan.imageBytes;
    m.transferLevels = plan.transferBytes;
    const aether::GpuPlan gpu = aether::planGpu(plan, 0);
    m.gpu = gpu.bytes;
    m.gpuWithoutSharing = gpu.bytesWithoutAliasing;
    for (const aether::GpuResource& r : gpu.resources) {
        if (r.history && !r.borrowed) {
            m.history += r.bytes;
        }
    }
    return m;
}

std::vector<std::string> checkProfile(const QualityProfileDocument& p) {
    std::vector<std::string> why;
    if (p.id.empty()) {
        why.push_back("the profile needs an id");
    }
    if (p.step < 0 || p.step >= aether::qualitySteps) {
        why.push_back("quality step " + std::to_string(p.step) + " is outside 0 to " +
                      std::to_string(aether::qualitySteps - 1));
    }
    if (p.output.width < 1 || p.output.height < 1 || p.output.width > 8192 || p.output.height > 8192) {
        why.push_back("output " + sizeText(p.output) + " is outside 1 to 8192 pixels a side");
    }
    if (!std::isfinite(p.marginM) || p.marginM < 0 || p.marginM > 50) {
        why.push_back("margin " + std::to_string(p.marginM) + " m is outside 0 to 50 m");
    }
    if (p.memoryBytes && *p.memoryBytes == 0) {
        why.push_back("a memory budget of 0 bytes: leave it unlimited, or give at least 1 MiB");
    }
    return why;
}

ProfileApply applyProposal(ProfileEdit& edit) {
    ProfileApply result;
    result.refused = checkProfile(edit.proposed);
    if (result.refused.empty()) {
        edit.apply();
        result.applied = true;
    }
    return result;
}

bool qualityReplaysHistory(const PreviewScene& scene, const QualityChoice& from, const QualityChoice& to) {
    return makeScenario(scene, {}, from).historyKey() != makeScenario(scene, {}, to).historyKey();
}

ProposalEffect proposalEffect(const PlanComparison& applied, const PlanComparison& proposed,
                              const PreviewScene& scene, const QualityChoice& from, const QualityChoice& to) {
    ProposalEffect effect;
    for (std::size_t i = 0; i < proposed.rows.size() && i < applied.rows.size(); ++i) {
        const TargetRow& a = applied.rows[i];
        const TargetRow& b = proposed.rows[i];
        if (a.accepted == b.accepted && a.acceptedUsed == b.acceptedUsed) {
            continue;
        }
        effect.targets.push_back({.target = b.name,
                                  .group = b.group.empty() ? a.group : b.group,
                                  .from = a.accepted,
                                  .to = b.accepted,
                                  .usedBefore = a.acceptedUsed,
                                  .usedAfter = b.acceptedUsed});
    }
    // One line per shared grid: a changed size changes every target on it.
    std::vector<std::string> done;
    for (const TargetChange& c : effect.targets) {
        const std::string name = c.group.empty() ? c.target : c.group;
        if (std::find(done.begin(), done.end(), name) != done.end()) {
            continue;
        }
        done.push_back(name);
        effect.lines.push_back(name + ": " + (c.usedBefore ? sizeText(c.from) : std::string("off")) + " -> " +
                               (c.usedAfter ? sizeText(c.to) : std::string("off")));
    }
    if (applied.accepted.transferOn != proposed.accepted.transferOn) {
        effect.lines.push_back(proposed.accepted.transferOn
                                   ? "light transfer: off -> on"
                                   : "light transfer: on -> off (" + proposed.accepted.transferOff + ")");
    }
    effect.replays = qualityReplaysHistory(scene, from, to);
    effect.replayNote = effect.replays
                            ? "the simulation's quality changes: the history is rebuilt from step 0 to the "
                              "same step (logical time, emitters and the order of events are kept)"
                            : "the simulation's quality stays: no replay, only the pictures are planned anew";
    return effect;
}

std::vector<std::string> acceptedBelowRequest(const PlanComparison& plan) {
    std::vector<std::string> lines;
    for (const TargetRow& row : plan.rows) {
        if (row.reason.empty()) {
            continue;
        }
        const std::string requested = row.requestedUsed ? sizeText(row.requested) : std::string("off");
        const std::string accepted = row.acceptedUsed ? sizeText(row.accepted) : std::string("off");
        lines.push_back(row.name + " " + requested + " -> " + accepted + ": " + row.reason);
    }
    if (!plan.accepted.transferOn && plan.requested.transferOn) {
        lines.push_back("light transfer off: " + plan.accepted.transferOff +
                        " (ambient fog and direct effects instead)");
    }
    if (plan.accepted.profile != plan.requested.profile) {
        lines.push_back(std::string("profile ") + aether::profileName(plan.requested.profile) + " -> " +
                        aether::profileName(plan.accepted.profile));
    }
    return lines;
}

std::string budgetOriginLabel(std::string_view origin) {
    if (origin.empty() || origin == "local") {
        return "local profile (MichelsonMorley), not SOKRAT";
    }
    if (origin.starts_with("sokrat")) {
        return "simulated SOKRAT budget, set by this profile (no SOKRAT is connected)";
    }
    return std::string(origin) + " (as the profile names it; no SOKRAT is connected)";
}

std::vector<TargetComponents> targetComponents(const aether::EffectDefinition& effect) {
    std::map<std::string, std::vector<std::string>> parts;
    for (const aether::EmitterDef& e : effect.emitters) {
        const std::string name = "emitter " + e.id;
        const aether::RenderDef& r = e.render;
        if (r.kind != aether::RenderKind::None && !r.onlyThroughMedium) {
            addOnce(parts[r.group == aether::ResolutionGroup::Soft ? "soft" : "sharp"], name);
            addOnce(parts["composite"], name);
        }
        if (r.emission.kind != aether::ChannelKind::None) {
            addOnce(parts["emission"], name);
        }
        if (r.density.kind != aether::ChannelKind::None) {
            addOnce(parts["density"], name + " (instant)");
        }
        if (!e.particle.densityOverLife.empty()) {
            addOnce(parts["density"], name + " (into the medium)");
        }
        if (r.occlusion.kind != aether::ChannelKind::None) {
            addOnce(parts["occlusion"], name);
        }
    }
    for (const aether::LightDef& l : effect.lights) {
        addOnce(parts["emission"], "light " + l.id);
        if (l.opaque) {
            addOnce(parts["occlusion"], "light " + l.id + " (opaque)");
        }
    }
    for (std::size_t i = 0; i < effect.medium.size(); ++i) {
        static constexpr const char* kinds[] = {"puff",      "source", "hollow", "impulse",
                                                "shockwave", "wind",   "vortex"};
        const aether::MediumKind kind = effect.medium[i].kind;
        const std::string name = "medium " + std::string(kinds[int(kind)]) + " #" + std::to_string(i + 1);
        const bool density = kind == aether::MediumKind::Puff || kind == aether::MediumKind::Source ||
                             kind == aether::MediumKind::Hollow;
        addOnce(parts[density ? "density" : "velocity"], name);
    }
    std::vector<TargetComponents> out;
    for (const char* target :
         {"sharp", "soft", "composite", "density", "velocity", "emission", "occlusion"}) {
        if (auto found = parts.find(target); found != parts.end()) {
            out.push_back({.target = target, .parts = found->second});
        }
    }
    return out;
}
std::string measuredGpuTime(const TargetPass& pass, const PreviewFrame* frame) {
    if (!frame || !frame->gpu) {
        return "N/A: drawn by the CPU reference";
    }
    if (frame->gpu->passes.empty()) {
        return "N/A: the GPU frame was not timed pass by pass";
    }
    double ms = 0;
    std::vector<std::string> found;
    for (const std::string& owner : pass.owners) {
        bool timed = false;
        for (const std::vector<GpuPassTime>* list : {&frame->gpu->passes, &frame->gpu->mediumPasses}) {
            for (const GpuPassTime& t : *list) {
                if (t.name == owner) {
                    ms += t.ms;
                    timed = true;
                }
            }
        }
        if (timed) {
            found.push_back(owner);
        }
    }
    if (found.empty()) {
        return "N/A: no pass of the shown frame writes it";
    }
    char text[48];
    std::snprintf(text, sizeof text, "%.2f ms", ms);
    std::string out = std::string(text) + " (fence: ";
    for (std::size_t k = 0; k < found.size(); ++k) {
        out += (k ? " + " : "") + found[k];
    }
    return out + ")";
}
} // namespace michelsonMorley
