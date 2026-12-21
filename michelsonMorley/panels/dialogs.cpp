// The window's popups (04, 13.1): the conflict of a local edit with an external change, unsaved documents on
// quitting, diagnostics (Copy, Export, Retry), recovery drafts found at start, one error to read; and the
// shortcuts shared by every workspace.
#include "app/workbench.hpp"
#include "panels/panels.hpp"
#include "panels/style.hpp"
#include "view/fileDialogs.hpp"

#include <imgui.h>

#include <algorithm>
#include <ctime>

namespace michelsonMorley {
namespace {
std::string shortJson(const std::optional<Json>& value) {
    if (!value) {
        return "(missing)";
    }
    std::string text = value->dump();
    if (text.size() > 48) {
        text = text.substr(0, 45) + "...";
    }
    return text;
}

std::string clockTime(std::int64_t secondsSince1970) {
    const std::time_t t = std::time_t(secondsSince1970);
    std::tm local{};
#if defined(_WIN32)
    localtime_s(&local, &t);
#else
    localtime_r(&t, &local);
#endif
    char text[32];
    std::strftime(text, sizeof text, "%Y-%m-%d %H:%M", &local);
    return text;
}

void diffTable(const FieldDiff& diff, float height) {
    const ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV |
                                  ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable;
    if (!ImGui::BeginTable("diff", 5, flags, ImVec2(0, height))) {
        return;
    }
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("Field", ImGuiTableColumnFlags_WidthStretch, 2.f);
    ImGui::TableSetupColumn("Base", ImGuiTableColumnFlags_WidthStretch, 1.f);
    ImGui::TableSetupColumn("Yours", ImGuiTableColumnFlags_WidthStretch, 1.f);
    ImGui::TableSetupColumn("External", ImGuiTableColumnFlags_WidthStretch, 1.f);
    ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 70.f);
    ImGui::TableHeadersRow();
    for (const FieldChange& c : diff.changes) {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(c.path.empty() ? "(whole document)" : c.path.c_str());
        style::tip(describe(c));
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(shortJson(c.base).c_str());
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(shortJson(c.local).c_str());
        if (c.localChange != ChangeKind::None) {
            style::tip(std::string("yours: ") + changeKindName(c.localChange));
        }
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(shortJson(c.external).c_str());
        if (c.externalChange != ChangeKind::None) {
            style::tip(std::string("external: ") + changeKindName(c.externalChange));
        }
        ImGui::TableNextColumn();
        if (c.conflict) {
            ImGui::TextColored(style::toVec(style::error), "x conflict");
        } else {
            ImGui::TextDisabled("-");
        }
    }
    ImGui::EndTable();
}

struct ConflictState {
    DocumentId shown = 0;
    bool compare = false;
    std::string outcome{};
};

void conflictDialog(Workbench& bench) {
    static ConflictState state;
    DialogRequests& r = bench.dialogs();
    if (r.conflict) {
        state = {*r.conflict, false, {}};
        r.conflict.reset();
        ImGui::OpenPopup("External change###conflict");
    }
    ImGui::SetNextWindowSize(ImVec2(820, 0), ImGuiCond_Appearing);
    if (!ImGui::BeginPopupModal("External change###conflict", nullptr, ImGuiWindowFlags_NoSavedSettings)) {
        return;
    }
    const Document* d = bench.store().find(state.shown);
    if (!d || !d->conflict()) {
        ImGui::TextUnformatted("The conflict is resolved.");
        if (ImGui::Button("Close")) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
        return;
    }
    const Conflict& c = *d->conflict();
    ImGui::Text("%s changed on disk while you have unsaved edits.", d->relativePath().c_str());
    if (!c.external.exists) {
        ImGui::TextColored(style::toVec(style::warning), "! The file was deleted on disk.");
    }
    if (!c.draft.empty()) {
        style::faintText("Your text is kept as a recovery draft too.");
    }
    if (c.diffAvailable) {
        ImGui::Text("%zu fields differ, %zu changed on both sides.", c.diff.changes.size(),
                    c.diff.conflicts());
    } else {
        style::faintText("One of the texts is not JSON: no field diff (compare the texts in an editor).");
    }
    ImGui::Separator();
    auto act = [&](ConflictAction action) {
        const ResolveResult res = bench.store().resolve(state.shown, action);
        state.outcome =
            res.message + (res.written.empty() ? "" : " (" + res.written.filename().string() + ")");
        bench.note(d->relativePath() + ": " + res.message,
                   res.ok ? Message::Level::Info : Message::Level::Error);
        return res.ok;
    };
    if (ImGui::Button("Keep Local") && act(ConflictAction::KeepLocal)) {
        ImGui::CloseCurrentPopup();
    }
    style::tip("Your text stays; saving later asks before it overwrites the external revision");
    ImGui::SameLine();
    if (style::buttonOr("Load External", c.external.exists,
                        "The file was deleted: there is nothing to load") &&
        act(ConflictAction::LoadExternal)) {
        ImGui::CloseCurrentPopup();
    }
    style::tip("The disk's text becomes yours (one history entry: Undo brings your text back)");
    ImGui::SameLine();
    if (ImGui::Button("Save Local Copy")) {
        act(ConflictAction::SaveLocalCopy);
    }
    style::tip("Your text to the local folder (outside the content); the conflict stays open");
    ImGui::SameLine();
    if (style::buttonOr("Compare", c.diffAvailable, "One of the texts is not JSON")) {
        act(ConflictAction::Compare);
        state.compare = !state.compare;
    }
    ImGui::SameLine();
    if (ImGui::Button("Later")) {
        ImGui::CloseCurrentPopup();
    }
    style::tip("Close this; the document keeps its conflict mark and the dialog comes back from its tab");
    if (!state.outcome.empty()) {
        style::note(state.outcome);
    }
    if (state.compare && c.diffAvailable) {
        diffTable(c.diff, 300);
    }
    ImGui::EndPopup();
}

void overwriteDialog(Workbench& bench) {
    static DocumentId shown = 0;
    DialogRequests& r = bench.dialogs();
    if (r.overwrite) {
        shown = *r.overwrite;
        r.overwrite.reset();
        ImGui::OpenPopup("Overwrite the file on disk?###overwrite");
    }
    ImGui::SetNextWindowSize(ImVec2(620, 0), ImGuiCond_Appearing);
    if (!ImGui::BeginPopupModal("Overwrite the file on disk?###overwrite", nullptr,
                                ImGuiWindowFlags_NoSavedSettings)) {
        return;
    }
    const Document* d = bench.store().find(shown);
    if (!d || !d->conflict() || !d->conflict()->keptLocal) {
        ImGui::TextUnformatted("Nothing to confirm any more: the conflict is resolved.");
        if (ImGui::Button("Close")) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
        return;
    }
    ImGui::TextWrapped("%s was changed on disk, and you chose Keep Local. Saving replaces that external "
                       "revision with your text.",
                       d->relativePath().c_str());
    if (!d->conflict()->external.exists) {
        style::faintText("The file was deleted on disk: saving writes it again.");
    }
    if (ImGui::Button("Overwrite")) {
        bench.save(shown, {.overwriteExternal = true});
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void unsavedDialog(Workbench& bench) {
    DialogRequests& r = bench.dialogs();
    if (r.unsaved && !ImGui::IsPopupOpen("Unsaved documents###unsaved")) {
        ImGui::OpenPopup("Unsaved documents###unsaved");
    }
    ImGui::SetNextWindowSize(ImVec2(640, 0), ImGuiCond_Appearing);
    if (!ImGui::BeginPopupModal("Unsaved documents###unsaved", nullptr, ImGuiWindowFlags_NoSavedSettings)) {
        return;
    }
    ImGui::TextUnformatted("These documents have changes that are not saved:");
    ImGui::Separator();
    bool allDecided = true, saving = false;
    for (const DocumentId id : bench.store().documents()) {
        Document* d = bench.store().find(id);
        if (!d || (r.closing && id != r.closing) || (!d->modified() && !d->flags().saving)) {
            continue;
        }
        ImGui::PushID(int(id));
        const bool discarded = r.discarded.contains(id);
        const DocumentFlags f = d->flags();
        saving = saving || f.saving;
        allDecided = allDecided && discarded;
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(documentLabel(*d).c_str());
        ImGui::SameLine(360);
        if (f.saving) {
            ImGui::TextDisabled("saving...");
        } else if (discarded) {
            ImGui::TextDisabled("discarded");
            ImGui::SameLine();
            if (ImGui::SmallButton("Keep")) {
                r.discarded.erase(id);
            }
        } else {
            // Another modal cannot open over this one, so a kept external revision is confirmed here.
            const std::optional<Conflict>& c = d->conflict();
            if (c && c->keptLocal) {
                if (ImGui::Button("Overwrite")) {
                    bench.save(id, {.overwriteExternal = true});
                }
                style::tip("You kept your text over a revision changed on disk: this replaces that revision");
            } else if (style::buttonOr("Save", !c.has_value(),
                                       "It changed on disk: Cancel, then resolve it from its tab")) {
                bench.save(id);
            }
            ImGui::SameLine();
            if (ImGui::Button("Discard")) {
                r.discarded.insert(id);
            }
            style::tip("Close without saving it (its last recovery draft stays in the local folder)");
        }
        ImGui::PopID();
    }
    ImGui::Separator();
    if (allDecided && !saving) {
        ImGui::CloseCurrentPopup();
        bench.finishQuit(true);
    } else {
        if (style::buttonOr(r.closing ? "Close" : "Quit", !saving, "A save is still being written")) {
            bool open = false;
            for (const DocumentId id : bench.store().documents()) {
                const Document* d = bench.store().find(id);
                open = open ||
                       ((!r.closing || r.closing == id) && d && d->modified() && !r.discarded.contains(id));
            }
            if (!open) {
                ImGui::CloseCurrentPopup();
                bench.finishQuit(true);
            }
        }
        style::tip("Close after saving or discarding the listed changes");
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) {
            ImGui::CloseCurrentPopup();
            bench.finishQuit(false);
        }
    }
    ImGui::EndPopup();
}

struct DiagnosticsState {
    DocumentId shown = 0;
    std::string text{};
    std::string outcome{};
};

void diagnosticsDialog(Workbench& bench) {
    static DiagnosticsState state;
    DialogRequests& r = bench.dialogs();
    if (r.diagnostics) {
        state = {*r.diagnostics, bench.diagnostics(*r.diagnostics).text, {}};
        r.diagnostics.reset();
        ImGui::OpenPopup("Diagnostics###diagnostics");
    }
    ImGui::SetNextWindowSize(ImVec2(760, 520), ImGuiCond_Appearing);
    if (!ImGui::BeginPopupModal("Diagnostics###diagnostics", nullptr, ImGuiWindowFlags_NoSavedSettings)) {
        return;
    }
    const Document* d = bench.store().find(state.shown);
    if (d) {
        ImGui::Text("%s", d->relativePath().c_str());
        ImGui::SameLine();
        style::faintText("(paths below the content root and your local folder are left out)");
    }
    ImGui::InputTextMultiline("##text", state.text.data(), state.text.size() + 1,
                              ImVec2(-1, ImGui::GetContentRegionAvail().y - 60),
                              ImGuiInputTextFlags_ReadOnly);
    if (ImGui::Button("Copy Diagnostics")) {
        ImGui::SetClipboardText(state.text.c_str());
        state.outcome = "Copied to the clipboard.";
    }
    ImGui::SameLine();
    if (style::buttonOr("Export Diagnostics", d != nullptr, "The document was closed")) {
        std::string error;
        const std::filesystem::path file = bench.exportDiagnostics(state.shown, &error);
        state.outcome = file.empty() ? "Export failed: " + error : "Written to " + file.string();
    }
    ImGui::SameLine();
    const bool canRetry = d && !d->modified();
    if (style::buttonOr("Retry", canRetry,
                        d ? "Your unsaved edits would be replaced: save them or use File > Revert"
                          : "The document was closed")) {
        bench.store().revert(state.shown);
        state.outcome = "Reading the file again; the diagnostics follow its new state.";
    }
    style::tip("Read the file again and validate it (after an AI tool or an editor fixed it)");
    ImGui::SameLine();
    if (ImGui::Button("Refresh") && d) {
        state.text = bench.diagnostics(state.shown).text;
    }
    ImGui::SameLine();
    if (ImGui::Button("Close")) {
        ImGui::CloseCurrentPopup();
    }
    if (!state.outcome.empty()) {
        style::note(state.outcome);
    }
    ImGui::EndPopup();
}

void recoveryDialog(Workbench& bench) {
    DialogRequests& r = bench.dialogs();
    if (r.recoveryDrafts) {
        r.recoveryDrafts = false;
        ImGui::OpenPopup("Recovery drafts###drafts");
    }
    ImGui::SetNextWindowSize(ImVec2(760, 0), ImGuiCond_Appearing);
    if (!ImGui::BeginPopupModal("Recovery drafts###drafts", nullptr, ImGuiWindowFlags_NoSavedSettings)) {
        return;
    }
    if (r.drafts.empty()) {
        ImGui::TextUnformatted("No recovery drafts in the local folder.");
    } else {
        ImGui::TextWrapped(
            "Working texts kept in your local folder (autosaves, conflicts, Save Draft). Open one "
            "as its own working copy: it is compared with the file on disk.");
    }
    std::optional<std::size_t> remove;
    if (!r.drafts.empty() &&
        ImGui::BeginTable("drafts", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV)) {
        ImGui::TableSetupColumn("Document", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Reason", ImGuiTableColumnFlags_WidthFixed, 110);
        ImGui::TableSetupColumn("Saved", ImGuiTableColumnFlags_WidthFixed, 130);
        ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 130);
        ImGui::TableHeadersRow();
        for (std::size_t i = 0; i < r.drafts.size(); ++i) {
            const Draft& draft = r.drafts[i];
            ImGui::PushID(int(i));
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(draft.relativePath.c_str());
            style::tip(std::to_string(draft.text.size()) + " bytes" +
                       (draft.base.exists ? "" : "; the document had never been saved"));
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(draft.reason.c_str());
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(clockTime(draft.savedAtSeconds).c_str());
            ImGui::TableNextColumn();
            if (ImGui::SmallButton("Open")) {
                const DocumentId id = bench.store().openDraft(draft);
                bench.focus(id);
                bench.note("Opened the draft of " + draft.relativePath + " as its own working copy");
                remove = i;
            }
            ImGui::SameLine();
            if (ImGui::SmallButton("Discard")) {
                bench.recovery().discard(draft);
                remove = i;
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    if (remove) {
        r.drafts.erase(r.drafts.begin() + std::ptrdiff_t(*remove));
    }
    if (ImGui::Button(r.drafts.empty() ? "Close" : "Later")) {
        ImGui::CloseCurrentPopup();
    }
    style::tip("The drafts stay in the local folder (Edit > Recovery Drafts... lists them again)");
    ImGui::EndPopup();
}

void errorDialog(Workbench& bench) {
    static std::string shown;
    DialogRequests& r = bench.dialogs();
    if (r.error) {
        shown = *r.error;
        r.error.reset();
        ImGui::OpenPopup("Error###error");
    }
    ImGui::SetNextWindowSize(ImVec2(560, 0), ImGuiCond_Appearing);
    if (ImGui::BeginPopupModal("Error###error", nullptr, ImGuiWindowFlags_NoSavedSettings)) {
        ImGui::TextColored(style::toVec(style::error), "x");
        ImGui::SameLine();
        ImGui::TextWrapped("%s", shown.c_str());
        if (ImGui::Button("OK") || ImGui::IsKeyPressed(ImGuiKey_Enter)) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}
} // namespace

void drawDialogs(Workbench& bench) {
    conflictDialog(bench);
    overwriteDialog(bench);
    unsavedDialog(bench);
    diagnosticsDialog(bench);
    recoveryDialog(bench);
    errorDialog(bench);
}

void handleShortcuts(Workbench& bench) {
    if (ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)) {
        return;
    }
    const ImGuiIO& io = ImGui::GetIO();
    const bool ctrl = io.KeyCtrl, shift = io.KeyShift;
    const DocumentId target = bench.saveTarget();
    Document* doc = bench.store().find(target);
    PreviewClock& clock = bench.preview().clock();
    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_S, false)) {
        if (shift && doc) {
            SDL_Window* window = bench.renderer() ? SDL_GetRenderWindow(bench.renderer()) : nullptr;
            view::askSaveFile(window, doc->path(), "save-as:" + std::to_string(target));
        } else if (doc) {
            bench.save(target);
        }
    } else if (ctrl && ImGui::IsKeyPressed(ImGuiKey_Z)) {
        if (doc) {
            shift ? doc->redo() : doc->undo();
        }
    } else if (ctrl && ImGui::IsKeyPressed(ImGuiKey_Y)) {
        if (doc) {
            doc->redo();
        }
    } else if (ctrl && ImGui::IsKeyPressed(ImGuiKey_Q, false)) {
        bench.requestQuit();
    } else if (!ctrl && ImGui::IsKeyPressed(ImGuiKey_Space, false)) {
        clock.playing() ? clock.pause() : clock.play();
    } else if (!ctrl && ImGui::IsKeyPressed(ImGuiKey_Period)) {
        clock.pause();
        clock.stepForward();
    } else if (!ctrl && ImGui::IsKeyPressed(ImGuiKey_Comma)) {
        clock.pause();
        clock.stepBack();
    } else if (!ctrl && ImGui::IsKeyPressed(ImGuiKey_Home, false)) {
        clock.restart();
    } else if (!ctrl && ImGui::IsKeyPressed(ImGuiKey_F, false)) {
        bench.layout().viewZoom = 1;
        bench.layout().viewPan = {};
    } else if (!ctrl && ImGui::IsKeyPressed(ImGuiKey_Tab, false)) {
        bench.layout().fullViewport = !bench.layout().fullViewport;
    }
}
} // namespace michelsonMorley
