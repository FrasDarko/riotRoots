// The library (02.1): effects, scenes and profiles of the content folder as the catalog indexed them, with
// search, filters, derived tags and status; double click opens, a row drags onto the viewport (the
// payload `effectPayload`), New / Open / Duplicate above the list.
#include "app/workbench.hpp"
#include "panels/panels.hpp"
#include "panels/style.hpp"
#include "view/fileDialogs.hpp"

#include <imgui.h>

#include <array>

namespace michelsonMorley {
namespace {
struct LibraryFilter {
    std::array<char, 96> text{};
    int kind = 1; ///< 0 all, 1 effects, 2 scenes, 3 profiles.
    bool broken = false;
    bool recent = false;
    bool templates = false;
};

ImU32 statusColour(EntryStatus s) {
    switch (s) {
    case EntryStatus::Valid:
        return style::good;
    case EntryStatus::ReadOnly:
        return style::faint;
    case EntryStatus::Problems:
    case EntryStatus::Unreadable:
        return style::error;
    default:
        return style::warning;
    }
}

const char* statusGlyph(EntryStatus s) {
    switch (s) {
    case EntryStatus::Valid:
        return "*";
    case EntryStatus::ReadOnly:
        return "o";
    case EntryStatus::Problems:
    case EntryStatus::Unreadable:
        return "x";
    default:
        return "!";
    }
}

std::string statusTip(const CatalogEntry& e) {
    std::string tip;
    auto line = [&](const std::string& text) { tip += (tip.empty() ? "" : "\n") + text; };
    for (const std::string& p : e.problems) {
        line("error: " + p);
    }
    if (e.problemCount > e.problems.size()) {
        line("... " + std::to_string(e.problemCount - e.problems.size()) + " more");
    }
    for (const std::string& f : e.missingFiles) {
        line("missing picture: " + f);
    }
    for (const std::string& f : e.missingEffects) {
        line("starts an effect that does not exist: " + f);
    }
    for (const std::string& f : e.duplicateOf) {
        line("the same id as " + f);
    }
    if (!e.readOnlyReason.empty()) {
        line("read only: " + e.readOnlyReason);
    }
    if (!e.unreadable.empty()) {
        line("unreadable: " + e.unreadable);
    }
    return tip.empty() ? "valid" : tip;
}

std::string joined(const std::vector<std::string>& items) {
    std::string text;
    for (const std::string& t : items) {
        text += (text.empty() ? "" : ", ") + t;
    }
    return text;
}
} // namespace

void drawLibrary(Workbench& bench) {
    static LibraryFilter filter;
    Catalog& catalog = bench.catalog();
    style::heading("Library");
    ImGui::SameLine();
    if (catalog.scanning()) {
        style::faintText("(scanning...)");
        ImGui::SameLine();
    }
    const float right = ImGui::GetContentRegionAvail().x;
    ImGui::SameLine(std::max(ImGui::GetCursorPosX(), right - 150.f));
    if (ImGui::SmallButton("New")) {
        bench.newEffect();
        bench.showWorkspace("Effect");
    }
    style::tip("A new effect from the template (assets/michelsonMorley/templates); Save asks nothing, it "
               "proposes effects/<id>.json");
    ImGui::SameLine();
    if (ImGui::SmallButton("Open")) {
        SDL_Window* window = bench.renderer() ? SDL_GetRenderWindow(bench.renderer()) : nullptr;
        view::askOpenFile(window, bench.contentRoot() / "effects", "open");
    }
    ImGui::SameLine();
    const DocumentId target = bench.activeDocument(DocumentKind::Effect);
    if (style::buttonOr("Dup", target != 0, "Open an effect first")) {
        bench.duplicate(target);
    }
    style::tip("Duplicate the open effect: a new id, its references to itself rewired");

    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextWithHint("##search", "search name, id or tag", filter.text.data(), filter.text.size());
    const char* kinds[] = {"All", "Effects", "Scenes", "Profiles"};
    ImGui::SetNextItemWidth(90);
    ImGui::Combo("##kind", &filter.kind, kinds, 4);
    ImGui::SameLine();
    ImGui::Checkbox("Broken", &filter.broken);
    style::tip("Only entries with missing pictures, missing effects or duplicate ids");
    ImGui::SameLine();
    ImGui::Checkbox("Recent", &filter.recent);
    ImGui::SameLine();
    ImGui::Checkbox("Templates", &filter.templates);

    CatalogQuery query;
    query.text = filter.text.data();
    if (filter.kind > 0) {
        query.kind = DocumentKind(filter.kind - 1);
    }
    query.brokenReferencesOnly = filter.broken;
    query.recent = filter.recent ? &bench.session().recentFiles : nullptr;
    query.includeTemplates = filter.templates;
    const std::vector<const CatalogEntry*> found = catalog.search(query);

    const ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY |
                                  ImGuiTableFlags_Resizable | ImGuiTableFlags_BordersInnerV |
                                  ImGuiTableFlags_Hideable;
    if (!ImGui::BeginTable("library", 6, flags, ImVec2(0, ImGui::GetContentRegionAvail().y))) {
        return;
    }
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch, 1.6f);
    ImGui::TableSetupColumn("St", ImGuiTableColumnFlags_WidthFixed, 22.f);
    ImGui::TableSetupColumn("Kind", ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_DefaultHide,
                            50.f);
    ImGui::TableSetupColumn("Id", ImGuiTableColumnFlags_WidthStretch | ImGuiTableColumnFlags_DefaultHide,
                            1.f);
    ImGui::TableSetupColumn("Path", ImGuiTableColumnFlags_WidthStretch | ImGuiTableColumnFlags_DefaultHide,
                            1.f);
    ImGui::TableSetupColumn("Tags", ImGuiTableColumnFlags_WidthStretch, 1.f);
    ImGui::TableHeadersRow();
    if (found.empty()) {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        style::faintText(catalog.scanning() ? "reading the content folder..." : "nothing matches");
    }
    for (const CatalogEntry* e : found) {
        ImGui::PushID(e->relativePath.c_str());
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        const Document* open = bench.store().findByPath(e->path);
        const bool active = open && bench.activeDocument(e->kind) == open->id();
        const std::string label = (e->name.empty() ? e->id : e->name) + (open ? "  (open)" : "");
        if (ImGui::Selectable(label.c_str(), active,
                              ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowDoubleClick)) {
            if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                bench.open(e->relativePath);
                if (e->kind == DocumentKind::Effect) {
                    bench.showWorkspace("Effect");
                }
            } else if (open) {
                bench.activate(open->id());
            }
        }
        if (e->kind == DocumentKind::Effect && !e->isTemplate &&
            ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceAllowNullID)) {
            ImGui::SetDragDropPayload(effectPayload, e->id.data(), e->id.size());
            ImGui::Text("%s", e->id.c_str());
            ImGui::EndDragDropSource();
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
            ImGui::BeginTooltip();
            ImGui::Text("%s  (%s, id %s)", e->relativePath.c_str(), std::string(kindName(e->kind)).c_str(),
                        e->id.c_str());
            if (!e->tags.empty()) {
                ImGui::Text("tags: %s", joined(e->tags).c_str());
                ImGui::TextDisabled("%s", derivedTagsNote);
            }
            if (!e->effects.empty()) {
                ImGui::Text("%s: %s", e->kind == DocumentKind::Scene ? "plays" : "starts",
                            joined(e->effects).c_str());
            }
            ImGui::Separator();
            ImGui::TextUnformatted(statusTip(*e).c_str());
            ImGui::TextDisabled("double click opens; drag onto the viewport in the Scene workspace");
            ImGui::EndTooltip();
        }
        ImGui::TableNextColumn();
        std::string glyphs;
        ImU32 colour = style::good;
        for (const EntryStatus s : e->statuses()) {
            glyphs += statusGlyph(s);
            if (s != EntryStatus::Valid) {
                colour = statusColour(s);
            }
        }
        ImGui::TextColored(style::toVec(colour), "%s", glyphs.c_str());
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(std::string(kindName(e->kind)).c_str());
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(e->id.c_str());
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(e->relativePath.c_str());
        ImGui::TableNextColumn();
        ImGui::TextDisabled("%s", joined(e->tags).c_str());
        ImGui::PopID();
    }
    ImGui::EndTable();
}
} // namespace michelsonMorley
