// The Profile panel (work order MM_10): Aether's profiles, the settings of the profile the preview uses
// (applied on release or by Apply, refused when invalid), what Aether accepted of them and the passes table
// of 10.2. The rules are in studio/profilePasses.hpp and studio/qualityProfile.hpp.
#include "app/workbench.hpp"
#include "panels/panels.hpp"
#include "panels/performance.hpp"
#include "panels/style.hpp"
#include "studio/hashing.hpp"
#include "view/fileDialogs.hpp"

#include "prkos/aether/library.hpp"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace michelsonMorley {
namespace aether = prkos::aether;
namespace {
std::string sizeText(aether::GridSize s) {
    return std::to_string(s.width) + " x " + std::to_string(s.height);
}

std::string mib(std::uint64_t bytes) {
    char text[32];
    std::snprintf(text, sizeof text, "%.2f MiB", double(bytes) / (1024.0 * 1024.0));
    return text;
}

std::string metres(double v, int decimals = 2) {
    char text[32];
    std::snprintf(text, sizeof text, "%.*f", decimals, v);
    return text;
}

std::string joined(const std::vector<std::string>& items, const char* between = ", ") {
    std::string out;
    for (const std::string& s : items) {
        out += (out.empty() ? "" : between) + s;
    }
    return out;
}

bool sameChoice(const QualityChoice& a, const QualityChoice& b) {
    return a.profile == b.profile && a.step == b.step && a.transfer == b.transfer &&
           a.memoryBytes == b.memoryBytes;
}

const char* title(aether::Profile p) {
    switch (p) {
    case aether::Profile::Low:
        return "Low";
    case aether::Profile::Medium:
        return "Medium";
    case aether::Profile::High:
        return "High";
    case aether::Profile::Ultra:
        return "Ultra";
    }
    return "?";
}

/// The profile the preview uses now, as a profile without a document.
QualityProfileDocument fromPreview(const Preview& preview) {
    QualityProfileDocument p;
    p.id = "preview";
    p.name = "Preview (not saved)";
    p.base = preview.quality().profile;
    p.step = preview.quality().step;
    p.transfer = preview.quality().transfer;
    p.memoryBytes = preview.quality().memoryBytes;
    p.output = preview.pausedOutput();
    p.marginM = preview.scene().marginM;
    return p;
}

std::vector<std::string> problemLines(const ProfileReadResult& read) {
    std::vector<std::string> lines;
    for (const ReadProblem& p : read.problems) {
        lines.push_back((p.path.empty() ? std::string("/") : p.path) + ": " + p.received + ", expected " +
                        p.expected);
    }
    if (read.ok()) {
        lines = checkProfile(read.profile);
    }
    return lines;
}

std::uint64_t profileKey(const QualityProfileDocument& p, aether::GridSize output,
                         const aether::PlaneRect& visible) {
    Hasher h;
    h.add(std::uint64_t(p.base)).add(std::uint64_t(p.step)).add(std::uint64_t(p.transfer));
    h.add(p.memoryBytes.value_or(0)).add(std::uint64_t(p.memoryBytes.has_value()));
    h.add(std::uint64_t(output.width)).add(std::uint64_t(output.height)).add(p.marginM);
    h.add(visible.left).add(visible.top).add(visible.right).add(visible.bottom);
    return h.value();
}

const TargetRow* rowNamed(const PlanComparison& plan, const std::string& name) {
    for (const TargetRow& r : plan.rows) {
        if (r.name == name) {
            return &r;
        }
    }
    return nullptr;
}

/// A badge whose text wraps in a narrow column.
void wrappedBadge(const char* glyph, const std::string& text, ImU32 colour) {
    ImGui::PushStyleColor(ImGuiCol_Text, style::toVec(colour));
    ImGui::TextWrapped("%s %s", glyph, text.c_str());
    ImGui::PopStyleColor();
}

void cell(const std::string& text, ImU32 colour = 0) {
    if (colour != 0) {
        ImGui::TextColored(style::toVec(colour), "%s", text.c_str());
    } else {
        ImGui::TextUnformatted(text.c_str());
    }
}
} // namespace

const QualityProfileDocument& ProfilePanel::applied() const {
    static const QualityProfileDocument none{};
    return edit ? edit->applied : none;
}

void ProfilePanel::follow(Workbench& bench) {
    Preview& preview = bench.preview();
    if (!edit) {
        edit.emplace(fromPreview(preview)); // the first time: what the preview uses now (Medium at the start)
        pushedChoice = edit->applied.choice();
        pushedOutput = edit->applied.output;
    }
    // Something else set the preview's quality or size (the session, another panel): the applied profile is
    // what the preview uses, so take it rather than fight it.
    if (!sameChoice(preview.quality(), pushedChoice) || !(preview.pausedOutput() == pushedOutput)) {
        QualityProfileDocument taken = edit->applied;
        taken.base = preview.quality().profile;
        taken.step = preview.quality().step;
        taken.transfer = preview.quality().transfer;
        taken.memoryBytes = preview.quality().memoryBytes;
        taken.output = preview.pausedOutput();
        const bool pending = edit->pending();
        edit->applied = taken;
        if (!pending) {
            edit->proposed = taken;
        }
        pushedChoice = preview.quality();
        pushedOutput = preview.pausedOutput();
    }

    const DocumentId active = bench.activeDocument(DocumentKind::Profile);
    Document* doc = bench.store().find(active);
    if (doc && !doc->flags().loading) {
        if (doc->id() != document || doc->textHash() != textRead) {
            const bool fresh = doc->id() != document;
            document = doc->id();
            textRead = doc->textHash();
            const ProfileReadResult read = readProfile(doc->text());
            if (std::vector<std::string> why = problemLines(read); !why.empty()) {
                refused = std::move(why);
                refusedWhat = doc->title() + " cannot be applied; the last valid profile stays:";
            } else {
                adopt(bench, read.profile, fresh || !doc->modified());
            }
        }
    } else if (!doc && document != 0) {
        document = 0; // closed: what is applied stays, tied to no document
        textRead = 0;
    }

    // The preview follows the applied profile: its quality (the simulation's part replays when it changes)
    // and the paused pictures' size. Panel sizes never enter here.
    const QualityChoice wanted = edit->applied.choice();
    if (!sameChoice(wanted, pushedChoice)) {
        preview.setQuality(wanted);
        pushedChoice = wanted;
    }
    if (!(edit->applied.output == pushedOutput)) {
        preview.setPausedOutput(edit->applied.output);
        pushedOutput = edit->applied.output;
    }
}

void ProfilePanel::adopt(Workbench& bench, const QualityProfileDocument& profile, bool fresh) {
    (void)bench;
    if (!(profile == edit->applied) || fresh) {
        const bool pending = edit->pending();
        edit->applied = profile;
        if (!pending || fresh) {
            edit->proposed = profile;
        }
        if (fresh) {
            edit->original = profile;
        }
    }
    refused.clear();
    refusedWhat.clear();
}

void ProfilePanel::apply(Workbench& bench) {
    const ProfileApply done = applyProposal(*edit);
    if (!done.applied) {
        refused = done.refused;
        refusedWhat = "Refused; the last valid profile stays applied:";
        return;
    }
    refused.clear();
    refusedWhat.clear();
    if (Document* doc = bench.store().find(document)) {
        if (doc->readOnly()) {
            bench.note(
                "The profile document is read only: the profile is applied to the preview, not written "
                "into it",
                Message::Level::Warning);
        } else if (const EditOutcome out = doc->edit("Apply profile", "", writeProfile(edit->applied));
                   !out) {
            bench.note("The profile could not be written into its document: " + out.error,
                       Message::Level::Warning);
        }
        textRead = doc->textHash();
    }
}

void ProfilePanel::released(Workbench& bench) {
    if (applyOnRelease && edit->pending()) {
        apply(bench);
    }
}

void ProfilePanel::applyMemory(Workbench& bench, std::optional<std::uint64_t> bytes) {
    follow(bench);
    edit->proposed.memoryBytes = bytes;
    apply(bench);
    follow(bench);
}

const PlanComparison& ProfilePanel::plan(Workbench& bench, const QualityProfileDocument& profile,
                                         bool proposal) {
    const SceneCamera& camera = bench.preview().scene().camera;
    const aether::PlaneRect visible = aether::visibleRect(sceneView(camera));
    const aether::GridSize output =
        planAtReference ? aether::GridSize{camera.viewportWidth, camera.viewportHeight} : profile.output;
    Cached& cache = proposal ? proposedPlan : appliedPlan;
    const std::uint64_t key = profileKey(profile, output, visible);
    if (cache.key != key) {
        cache.key = key;
        cache.plan = comparePlan(profile.choice(), output, visible, profile.marginM);
    }
    return cache.plan;
}

// ---- The Inspector ----------------------------------------------------------------------------------------

void ProfilePanel::inspector(Workbench& bench) {
    follow(bench);
    documentRow(bench);
    ImGui::Separator();
    settings(bench);
    ImGui::Separator();
    summary(bench);
}

void ProfilePanel::documentRow(Workbench& bench) {
    Document* doc = bench.store().find(document);
    style::faintText(doc ? documentLabel(*doc) : edit->applied.name + " - no profile document");
    style::tip(doc ? doc->relativePath()
                   : "The profile the preview uses, not in a document yet: New or Save Profile makes one in "
                     "michelsonMorley/profiles");
    auto next = [](const char* label) {
        const ImGuiStyle& st = ImGui::GetStyle();
        ImGui::SameLine();
        if (ImGui::GetContentRegionAvail().x < ImGui::CalcTextSize(label).x + st.FramePadding.x * 2) {
            ImGui::NewLine();
        }
    };
    const auto create = [&](const std::string& id) {
        QualityProfileDocument fresh = edit->applied;
        fresh.id = id;
        fresh.name = edit->applied.id == "preview" ? "New profile" : edit->applied.name + " copy";
        const DocumentId made = bench.store().create(DocumentKind::Profile, writeProfile(fresh), id);
        bench.activate(made);
        return made;
    };
    if (ImGui::Button("New")) {
        create("profile");
        bench.note("A new profile from the one applied now; Save Profile proposes "
                   "michelsonMorley/profiles/<id>.profile.json");
    }
    style::tip("New Profile: a document holding the profile applied now");
    next("Open");
    if (ImGui::Button("Open")) {
        SDL_Window* window = bench.renderer() ? SDL_GetRenderWindow(bench.renderer()) : nullptr;
        view::askOpenFile(window, bench.contentRoot() / "michelsonMorley" / "profiles", "open");
    }
    style::tip("Open Profile: a michelson-morley.profile/1 file; it becomes the profile the preview uses");
    next("Save");
    const bool canSave = !doc || (!doc->readOnly() && !doc->flags().loading);
    if (style::buttonOr("Save", canSave, "read only or loading")) {
        if (!doc) {
            bench.save(create(edit->applied.id == "preview" ? "profile" : edit->applied.id));
        } else {
            bench.save(doc->id());
        }
    }
    style::tip("Save Profile: only this profile (michelsonMorley/profiles); it never changes the game's "
               "settings");
    next("Revert");
    if (style::buttonOr("Revert", doc && doc->base().exists && doc->modified(), "Nothing to revert")) {
        bench.store().revert(doc->id());
    }
    style::tip("Back to the saved profile (one history entry: Undo brings the applied changes back)");

    CatalogQuery query;
    query.kind = DocumentKind::Profile;
    const std::vector<const CatalogEntry*> profiles = bench.catalog().search(query);
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::BeginCombo("##profiles", "Open a starting profile...")) {
        for (const CatalogEntry* e : profiles) {
            const std::string text = (e->name.empty() ? e->id : e->name) + "  (" + e->relativePath + ")";
            if (ImGui::Selectable(text.c_str())) {
                bench.activate(bench.open(e->relativePath));
            }
        }
        if (profiles.empty()) {
            ImGui::TextDisabled("no profiles in michelsonMorley/profiles");
        }
        ImGui::EndCombo();
    }
    style::faintText("Budget: " + budgetOriginLabel(edit->applied.budgetOrigin));
    style::tip(
        "Where the memory budget comes from. MichelsonMorley runs no regulation of quality of its own, "
        "and writing a profile never changes the game's settings");
}

void ProfilePanel::settings(Workbench& bench) {
    QualityProfileDocument& p = edit->proposed;
    bool releasedNow = false;

    style::heading("Aether's profile");
    const std::vector<ProfileRow> table = profileTable();
    for (const ProfileRow& row : table) {
        if (&row != &table.front()) {
            ImGui::SameLine();
        }
        if (ImGui::RadioButton(title(row.profile), p.base == row.profile)) {
            p.base = row.profile;
            releasedNow = true;
        }
    }
    style::tip("Aether's quality profiles (aether::Profile); the preview starts at Medium");
    constexpr ImGuiTableFlags shareFlags =
        ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp;
    if (ImGui::BeginTable("shares", 5, shareFlags)) {
        ImGui::TableSetupColumn("share", ImGuiTableColumnFlags_WidthStretch, 1.6f);
        for (const ProfileRow& row : table) {
            ImGui::TableSetupColumn(title(row.profile), ImGuiTableColumnFlags_WidthStretch, 1.f);
        }
        ImGui::TableHeadersRow();
        const auto line = [&](const char* name, auto value) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(name);
            for (const ProfileRow& row : table) {
                ImGui::TableNextColumn();
                if (row.profile == p.base) {
                    ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, style::tealDim);
                }
                ImGui::TextUnformatted(value(row.spec).c_str());
            }
        };
        const auto percent = [](double share) {
            char text[16];
            std::snprintf(text, sizeof text, "%g %%", share * 100);
            return std::string(text);
        };
        line("sharp", [&](const aether::ProfileSpec& s) { return percent(s.sharp); });
        line("soft", [&](const aether::ProfileSpec& s) { return percent(s.soft); });
        line("density", [&](const aether::ProfileSpec& s) { return percent(s.density); });
        line("velocity", [&](const aether::ProfileSpec& s) { return percent(s.velocity); });
        line("R-HRC (16:9)", [&](const aether::ProfileSpec& s) {
            return std::to_string(s.transfer.width) + "x" + std::to_string(s.transfer.height);
        });
        ImGui::EndTable();
    }
    style::tip("aether::profileSpec: shares of each side of the output before alignment and margin; the "
               "R-HRC size is for a 16:9 view before its margin. Aether's numbers, no second table");

    style::heading("Settings");
    ImGui::SetNextItemWidth(-90);
    ImGui::SliderInt("Quality step", &p.step, 0, aether::qualitySteps - 1);
    releasedNow |= ImGui::IsItemDeactivatedAfterEdit();
    style::tip("Steps below the profile (qualitySteps), in Aether's order: decorative particles and flipbook "
               "blending first, then soft sprites, density and velocity, then the transfer's resolution, at "
               "last the transfer itself. 0 is the profile as it is");
    {
        const PlanComparison& next = plan(bench, p, true);
        const aether::SimulationQuality& sim = next.accepted.simulation;
        char text[200];
        std::snprintf(text, sizeof text,
                      "simulation at this step: births kept %.2g / %.2g / %.2g / %.2g by priority, flipbook "
                      "blending %s, sub-emitter depth %d",
                      sim.keep[0], sim.keep[1], sim.keep[2], sim.keep[3], sim.frameBlending ? "on" : "off",
                      sim.subEmitterDepth);
        style::note(text);
    }
    if (ImGui::Checkbox("Light transfer allowed", &p.transfer)) {
        releasedNow = true;
    }
    style::tip("Budget::transfer: off, Aether runs ambient fog and the direct effects only");
    bool limited = p.memoryBytes.has_value();
    if (ImGui::Checkbox("Memory budget", &limited)) {
        p.memoryBytes = limited ? std::optional<std::uint64_t>(std::uint64_t(256) << 20) : std::nullopt;
        releasedNow = true;
    }
    style::tip("Budget::memoryBytes, for all of Aether's images and the transfer. Aether checks it before "
               "anything is allocated: a transfer that does not fit takes a smaller size or switches off, "
               "with a reason");
    if (p.memoryBytes) {
        ImGui::SameLine();
        int mibValue = int(std::min<std::uint64_t>(*p.memoryBytes >> 20, 4096));
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::SliderInt("##memory", &mibValue, 1, 1024, "%d MiB", ImGuiSliderFlags_Logarithmic)) {
            p.memoryBytes = std::uint64_t(std::max(mibValue, 0)) << 20;
        }
        releasedNow |= ImGui::IsItemDeactivatedAfterEdit();
    }
    int size[2] = {p.output.width, p.output.height};
    ImGui::SetNextItemWidth(-130);
    if (ImGui::InputInt2("Preview output", size)) {
        p.output = {size[0], size[1]};
    }
    releasedNow |= ImGui::IsItemDeactivatedAfterEdit();
    style::tip(
        "The size of the paused pictures (pixels). Aether plans at this size; the viewport's panel only "
        "scales the picture on the screen, so resizing panels never changes it");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::BeginCombo("##outputs", "16:9", ImGuiComboFlags_NoPreview)) {
        for (const aether::GridSize s :
             {aether::GridSize{480, 270}, aether::GridSize{640, 360}, aether::GridSize{960, 540},
              aether::GridSize{1280, 720}, aether::GridSize{1920, 1080}}) {
            if (ImGui::Selectable(sizeText(s).c_str(), s == p.output)) {
                p.output = s;
                releasedNow = true;
            }
        }
        ImGui::EndCombo();
    }
    float margin = float(p.marginM);
    ImGui::SetNextItemWidth(-130);
    if (ImGui::DragFloat("Margin (m)", &margin, .05f, 0, 50, "%.2f")) {
        p.marginM = double(margin);
    }
    releasedNow |= ImGui::IsItemDeactivatedAfterEdit();
    const double sceneMargin = bench.preview().scene().marginM;
    style::tip("How far beyond the view sources and obstacles count, and the transfer reaches. The passes "
               "table plans with it; the preview's run plays the scene's own margin (" +
               metres(sceneMargin) + " m), which is part of its history");
    if (std::abs(p.marginM - sceneMargin) > 1e-9) {
        style::badge("!", "the scene plays " + metres(sceneMargin) + " m: this margin plans the table only",
                     style::warning);
    }
    ImGui::BeginDisabled();
    bool shadows = false;
    ImGui::Checkbox("3D shadow resolution", &shadows);
    ImGui::EndDisabled();
    style::tip("Unavailable: no 3D renderer is linked to MichelsonMorley, so its shadow maps can be neither "
               "read nor sized here. Shrinking the R-HRC's optical mask is another experiment");
    ImGui::SameLine();
    style::faintText("unavailable (no renderer link)");

    ImGui::Checkbox("Apply on release", &applyOnRelease);
    style::tip("On: a slider is applied when it is let go, a choice at once. Off: every change waits for "
               "Apply. Changes that reallocate never apply while a slider is held");
    if (releasedNow) {
        released(bench);
    }

    if (edit->pending()) {
        style::badge("~", "proposed, not applied yet", style::warning);
        for (const std::string& c : edit->changes()) {
            ImGui::BulletText("%s", c.c_str());
        }
        const PlanComparison& now = plan(bench, edit->applied, false);
        const PlanComparison& next = plan(bench, edit->proposed, true);
        const ProposalEffect effect = proposalEffect(now, next, bench.preview().scene(),
                                                     edit->applied.choice(), edit->proposed.choice());
        for (const std::string& line : effect.lines) {
            wrappedBadge("~", "will change " + line, style::teal);
        }
        style::note(effect.replayNote);
    }
    if (style::buttonOr("Apply", edit->pending(), "Nothing proposed")) {
        apply(bench);
    }
    style::tip("Apply the proposal at the next frame boundary (refused when invalid: the last valid profile "
               "stays)");
    ImGui::SameLine();
    if (style::buttonOr("Revert", edit->pending(), "Nothing proposed")) {
        edit->revert();
        refused.clear();
    }
    style::tip("Drop the proposal: back to the profile applied now");
    ImGui::SameLine();
    if (style::buttonOr("Reset to Profile", !(edit->proposed == edit->original), "The profile as opened")) {
        edit->resetToProfile();
        released(bench);
    }
    style::tip("Back to the profile as it was opened (its document, or what the preview used at the start)");
    if (!refused.empty()) {
        wrappedBadge("x", refusedWhat, style::error);
        for (const std::string& r : refused) {
            ImGui::TextWrapped("  %s", r.c_str());
        }
    }
}

void ProfilePanel::summary(Workbench& bench) {
    const PlanComparison& now = plan(bench, edit->applied, false);
    style::heading("What Aether accepted");
    const std::vector<std::string> below = acceptedBelowRequest(now);
    if (below.empty()) {
        style::badge("*", "the request was taken as it is", style::good);
    }
    for (const std::string& line : below) {
        wrappedBadge("!", line, style::warning);
    }
    if (const auto& r = bench.preview().result(); r && r->frame) {
        const aether::TargetPlan& shown = r->frame->plan;
        std::string text = std::string("the picture shown was planned at ") +
                           aether::profileName(shown.profile) + ", step " + std::to_string(shown.step) +
                           ", " + sizeText(shown.output);
        if (!shown.limitedBy.empty()) {
            text += " (" + shown.limitedBy + ")";
        }
        style::note(text +
                    (bench.preview().clock().playing()
                         ? "; while playing, pictures are small and at Low so the CPU reference keeps up"
                         : ""));
    }

    style::heading("Memory, as planned");
    const PlannedMemory m = plannedMemory(now.accepted);
    ImGui::Text("images %s  |  R-HRC levels %s", mib(m.images).c_str(), mib(m.transferLevels).c_str());
    ImGui::Text("GPU plan %s after sharing (%s without)", mib(m.gpu).c_str(),
                mib(m.gpuWithoutSharing).c_str());
    ImGui::Text("kept between frames %s", mib(m.history).c_str());
    style::note("An estimate from Aether's plan (planTargets, planGpu): the margin, the lattice, the R-HRC's "
                "levels and the history are in it, so the R-HRC's width and height alone do not describe its "
                "memory. Nothing here is measured: the preview has no GPU path.");
}

// ---- The passes table ------------------------------------------------------------------------------------

void ProfilePanel::passes(Workbench& bench) {
    follow(bench);
    Preview& preview = bench.preview();
    const SceneCamera& camera = preview.scene().camera;
    const aether::PlaneRect visible = aether::visibleRect(sceneView(camera));
    const PlanComparison& now = plan(bench, edit->applied, false);
    const bool pending = edit->pending();
    const PlanComparison& next = pending ? plan(bench, edit->proposed, true) : now;

    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Plan at");
    ImGui::SameLine();
    if (ImGui::RadioButton(("the preview's output " + sizeText(edit->applied.output)).c_str(),
                           !planAtReference)) {
        planAtReference = false;
    }
    ImGui::SameLine();
    if (ImGui::RadioButton(("the game's reference viewport " + std::to_string(camera.viewportWidth) + " x " +
                            std::to_string(camera.viewportHeight))
                               .c_str(),
                           planAtReference)) {
        planAtReference = true;
    }
    style::tip("The preview draws at its output; the simulation's quality is always planned at the reference "
               "viewport, as the game would have it");
    ImGui::SameLine(0, 16);
    style::faintText(std::string(aether::profileName(now.accepted.profile)) + ", step " +
                     std::to_string(now.accepted.step) + "  |  visible " + metres(visible.width(), 1) +
                     " x " + metres(visible.height(), 1) + " m  |  margin " + metres(edit->applied.marginM) +
                     " m");

    const std::vector<TargetPass> passes = targetPasses(now.accepted);
    const auto& shownResult = bench.preview().result();
    const PreviewFrame* shownFrame = shownResult ? shownResult->frame.get() : nullptr;
    // The parts of the effects the preview plays, by target.
    std::map<std::string, std::vector<std::string>> parts;
    if (const auto& scenario = preview.scenario()) {
        for (const EffectText& e : scenario->effects) {
            auto found = components.find(e.revision);
            if (found == components.end()) {
                const aether::ParseResult parsed = aether::parseEffect(e.text, e.source);
                found = components
                            .emplace(e.revision, parsed.ok() ? targetComponents(*parsed.definition)
                                                             : std::vector<TargetComponents>{})
                            .first;
            }
            for (const TargetComponents& c : found->second) {
                for (const std::string& part : c.parts) {
                    parts[c.target].push_back(part + " (" + e.id + ")");
                }
            }
        }
    }

    constexpr ImGuiTableFlags flags = ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY |
                                      ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV |
                                      ImGuiTableFlags_Resizable | ImGuiTableFlags_SizingFixedFit;
    const char* columns[] = {"Target",    "Shares its grid", "Requested",      "Accepted",
                             "Proposed",  "Area (m)",        "Cell (m)",       "Margin",
                             "Memory",    "Format",          "Owner (passes)", "Reads",
                             "Frequency", "GPU ms",          "Why it differs", "Parts drawn into it"};
    std::string hovered;
    const float tableHeight =
        std::max(ImGui::GetFrameHeight() * 4,
                 ImGui::GetContentRegionAvail().y - ImGui::GetTextLineHeightWithSpacing() * 2.2f);
    if (ImGui::BeginTable("passes", int(std::size(columns)), flags, {0, tableHeight})) {
        ImGui::TableSetupScrollFreeze(1, 1);
        for (const char* c : columns) {
            ImGui::TableSetupColumn(c);
        }
        ImGui::TableHeadersRow();
        for (std::size_t i = 0; i < now.rows.size() && i < passes.size(); ++i) {
            const TargetRow& row = now.rows[i];
            const TargetPass& pass = passes[i];
            const TargetRow* proposed = rowNamed(next, row.name);
            const bool changes =
                pending && proposed &&
                (!(proposed->accepted == row.accepted) || proposed->acceptedUsed != row.acceptedUsed);
            ImGui::TableNextRow();
            if (changes) {
                ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, IM_COL32(232, 163, 58, 40));
            } else if (!row.group.empty() && row.group == hoveredGroup) {
                ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, style::tealDim);
            }
            ImGui::TableNextColumn();
            ImGui::Selectable(row.name.c_str(), false, ImGuiSelectableFlags_SpanAllColumns);
            if (ImGui::IsItemHovered()) {
                hovered = row.group;
            }
            ImGui::TableNextColumn();
            cell(row.group.empty() ? "-" : row.group, row.group.empty() ? style::faint : 0);
            ImGui::TableNextColumn();
            cell(row.requestedUsed ? sizeText(row.requested) : "off");
            ImGui::TableNextColumn();
            cell(row.acceptedUsed ? sizeText(row.accepted) : "off", row.reason.empty() ? 0 : style::warning);
            ImGui::TableNextColumn();
            if (!pending || !proposed) {
                cell("-", style::faint);
            } else {
                cell(proposed->acceptedUsed ? sizeText(proposed->accepted) : "off",
                     changes ? style::warning : 0);
            }
            ImGui::TableNextColumn();
            cell(row.acceptedUsed ? metres(row.area.width(), 1) + " x " + metres(row.area.height(), 1) : "-");
            ImGui::TableNextColumn();
            cell(row.acceptedUsed ? metres(row.cellM, 4) : "-");
            ImGui::TableNextColumn();
            if (!row.acceptedUsed) {
                cell("-");
            } else {
                const double beyond =
                    std::max({visible.left - row.area.left, row.area.right - visible.right,
                              visible.top - row.area.top, row.area.bottom - visible.bottom});
                cell(beyond > 1e-6 ? "+" + metres(beyond) + " m" : "none (the view)");
            }
            ImGui::TableNextColumn();
            cell(row.acceptedUsed ? mib(row.bytes) + " (" + std::to_string(row.copies) + " x " +
                                        std::to_string(row.bytesPerCell) + " B)"
                                  : "-");
            ImGui::TableNextColumn();
            cell(pass.format.empty() ? "-" : pass.format);
            ImGui::TableNextColumn();
            cell(pass.owners.empty() ? "-" : joined(pass.owners));
            ImGui::TableNextColumn();
            cell(pass.reads.empty() ? "-" : joined(pass.reads));
            ImGui::TableNextColumn();
            cell(pass.frequency + (pass.sharesWith.empty() ? "" : ", memory of " + pass.sharesWith));
            ImGui::TableNextColumn();
            const std::string measured = measuredGpuTime(pass, shownFrame);
            cell(measured, measured.rfind("N/A", 0) == 0 ? style::faint : 0);
            style::tip(std::string("Of the frame the preview shows, drawn on the GPU while paused: ") +
                       GpuTimes::method + ". Never shown as 0");
            ImGui::TableNextColumn();
            std::string why = row.reason;
            if (!pass.note.empty()) {
                why += (why.empty() ? "" : "; ") + pass.note;
            }
            cell(why.empty() ? "-" : why, row.reason.empty() ? style::faint : style::warning);
            ImGui::TableNextColumn();
            const auto found = parts.find(row.name);
            cell(found == parts.end() ? "-" : joined(found->second));
        }
        ImGui::EndTable();
    }
    hoveredGroup = hovered;
    std::string notes;
    for (const std::string& n : now.notes) {
        notes += (notes.empty() ? "" : "  |  ") + n;
    }
    style::note(notes + "  |  rows on one grid change together: hover one to see its group");
}
} // namespace michelsonMorley
