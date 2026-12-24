// The Effect workspace (03, 07, 08.1): the library and the effect's tree on the left; the Inspector on the
// right (Artist: parameters with their value sources; Advanced: every field of the selected nodes from the
// schema-driven descriptors; Text: the working text); the effect-level timeline and the curve editor at the
// bottom; Preview Solo, Replay to Current Time and the emitter commands in the toolbar. Edits are studio
// commands on the active effect document: a drag is one live edit (one history entry, Esc restores).
#include "app/workbench.hpp"
#include "panels/panels.hpp"
#include "panels/style.hpp"
#include "studio/effectModel.hpp"

#include "prkos/aether/flipbook.hpp"
#include "toolkit/graphEditor.hpp"

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>

namespace michelsonMorley {
namespace aether = prkos::aether;
namespace {
constexpr const char* workspaceName = "Effect";

void report(Workbench& bench, const EditOutcome& outcome) {
    if (!outcome.ok && !outcome.error.empty()) {
        bench.note(outcome.error, Message::Level::Warning);
    }
}

/// The value of a JSON number, or `fallback`.
double numberOr(const Json* value, double fallback) {
    return value && value->is_number() ? value->get<double>() : fallback;
}

double memberNumber(const Json& object, const char* key, double fallback) {
    if (!object.is_object()) {
        return fallback;
    }
    const auto at = object.find(key);
    return at != object.end() ? numberOr(&*at, fallback) : fallback;
}

/// The largest value a range field can take: a number, [low, high], or a binding at the parameter's default.
double rangeHigh(const Json& effect, const Json* value, double fallback) {
    if (!value) {
        return fallback;
    }
    if (value->is_number()) {
        return value->get<double>();
    }
    if (value->is_array() && value->size() == 2 && (*value)[1].is_number()) {
        return std::max(numberOr(&(*value)[0], 0), (*value)[1].get<double>());
    }
    if (value->is_object() && value->contains("param")) {
        for (const ArtistParameter& p : artistParameters(effect)) {
            if (valueOr(*value, "param", std::string()) == p.name) {
                return memberNumber(*value, "offset", 0) + memberNumber(*value, "scale", 1) * p.defaultValue;
            }
        }
    }
    return fallback;
}

double snapped(double seconds, double step) {
    const double s = step > 0 ? std::round(seconds / step) * step : seconds;
    return std::round(std::max(0.0, s) * 1e6) / 1e6;
}

std::string formatNumber(double v) {
    char text[32];
    std::snprintf(text, sizeof text, "%.4g", v);
    return text;
}

ImU32 displayColour(const Json& rgb) {
    auto channel = [&](std::size_t i) {
        const double linear =
            std::clamp(numberOr(rgb.is_array() && rgb.size() > i ? &rgb[i] : nullptr, 0), 0.0, 1.0);
        const double encoded =
            linear <= 0.0031308 ? 12.92 * linear : 1.055 * std::pow(linear, 1 / 2.4) - 0.055;
        return int(std::lround(encoded * 255));
    };
    return IM_COL32(channel(0), channel(1), channel(2), 255);
}

/// A widget that edits values as one live edit: pressed begins it, a change shows at once without a history
/// entry, release commits one entry, Esc restores the text from before.
void liveItem(Workbench& bench, Document& doc, const std::string& what, const std::string& target,
              const std::vector<std::string>& pointers, const std::optional<Json>& changed) {
    if (ImGui::IsItemActivated() && !doc.live()) {
        report(bench, doc.beginLive(what, target));
    }
    if (changed) {
        if (!doc.live()) {
            report(bench, doc.beginLive(what, target));
        }
        for (const std::string& p : pointers) {
            report(bench, doc.setLiveValue(p, *changed));
        }
        if (!ImGui::IsItemActive()) {
            doc.commitLive();
        }
    }
    if (ImGui::IsItemActive() && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        doc.cancelLive();
        ImGui::ClearActiveID();
    } else if (ImGui::IsItemDeactivated() && doc.live()) {
        doc.commitLive();
    }
}

/// Set one value at several pointers as one history entry.
void setAll(Workbench& bench, Document& doc, const std::vector<std::string>& pointers, const Json& value,
            const std::string& what) {
    if (pointers.size() == 1) {
        report(bench, doc.setValue(pointers[0], value, what));
        return;
    }
    const JsonText* json = doc.json();
    if (!json) {
        return;
    }
    std::optional<JsonText> text = *json;
    for (const std::string& p : pointers) {
        const JsonEdit e = text->set(p, value);
        if (!e) {
            bench.note(e.error, Message::Level::Warning);
            return;
        }
        text = JsonText::parse(e.text);
        if (!text) {
            return;
        }
    }
    report(bench,
           doc.edit(what, pointers.empty() ? "" : stablePathOf(json->value(), pointers[0]), text->text()));
}

std::optional<ItemKind> itemKindOf(NodeKind kind) {
    switch (kind) {
    case NodeKind::Parameter:
        return ItemKind::Parameter;
    case NodeKind::Texture:
        return ItemKind::Texture;
    case NodeKind::Emitter:
        return ItemKind::Emitter;
    case NodeKind::Light:
        return ItemKind::Light;
    default:
        return std::nullopt;
    }
}

/// Curve keys as the file writes them: a constant, [[t, v], ...] or {keys, interpolation}.
struct CurveKeys {
    std::vector<std::pair<double, Json>> keys;
    std::string interpolation = "linear";
    bool constant = false; ///< The file holds one value (shown as two equal keys).
};

CurveKeys readCurve(const Json* value, const Json& empty) {
    CurveKeys c;
    const Json* keys = value;
    if (value && value->is_object()) {
        c.interpolation = valueOr(*value, "interpolation", std::string("linear"));
        const auto at = value->find("keys");
        keys = at != value->end() ? &*at : nullptr;
    }
    const bool colourValue = keys && keys->is_array() && keys->size() == 3 && (*keys)[0].is_number();
    if (!keys || keys->is_number() || colourValue) {
        const Json v = keys ? *keys : empty;
        c.keys = {{0.0, v}, {1.0, v}};
        c.constant = true;
        return c;
    }
    if (keys->is_array()) {
        for (const Json& k : *keys) {
            if (k.is_array() && k.size() == 2 && k[0].is_number()) {
                c.keys.emplace_back(k[0].get<double>(), k[1]);
            }
        }
    }
    if (c.keys.empty()) {
        c.keys = {{0.0, empty}, {1.0, empty}};
        c.constant = true;
    }
    return c;
}

Json writeCurve(const CurveKeys& c) {
    Json keys = Json::array();
    for (const auto& [t, v] : c.keys) {
        keys.push_back(Json::array({std::round(t * 1e4) / 1e4, v}));
    }
    if (c.interpolation == "linear") {
        return keys;
    }
    return Json{{"keys", keys}, {"interpolation", c.interpolation}};
}

double curveAt(const CurveKeys& c, double t) {
    if (c.keys.empty()) {
        return 0;
    }
    if (t <= c.keys.front().first) {
        return numberOr(&c.keys.front().second, 0);
    }
    for (std::size_t i = 1; i < c.keys.size(); ++i) {
        const auto& [t0, v0] = c.keys[i - 1];
        const auto& [t1, v1] = c.keys[i];
        if (t <= t1) {
            const double a = numberOr(&v0, 0), b = numberOr(&v1, 0);
            if (c.interpolation == "step" || t1 <= t0) {
                return a;
            }
            double u = (t - t0) / (t1 - t0);
            if (c.interpolation == "smooth") {
                u = u * u * (3 - 2 * u);
            }
            return a + (b - a) * u;
        }
    }
    return numberOr(&c.keys.back().second, 0);
}

class EffectWorkspace final : public Workspace {
public:
    EffectWorkspace() {
        tools.push_back(makePanTool());
    }
    const char* name() const override {
        return workspaceName;
    }
    DocumentKind saves() const override {
        return DocumentKind::Effect;
    }
    const char* inspectorLabel(const Workbench& bench) const override {
        (void)bench;
        return "Effect";
    }
    void left(Workbench& bench) override;
    void right(Workbench& bench) override;
    void bottom(Workbench& bench) override;
    void toolbar(Workbench& bench) override;
    void dialogs(Workbench& bench) override;
    void shortcuts(Workbench& bench) override;

private:
    struct Item {
        ItemKind kind = ItemKind::Emitter;
        std::string id;
        std::string pointer;
        NodeKind node = NodeKind::Emitter;
    };

    Document* effect(Workbench& bench);
    const std::vector<OutlineNode>& nodes(const Document& doc);
    const OutlineNode* node(const std::string& identity) const;
    std::vector<const OutlineNode*> selectedNodes(Workbench& bench);
    std::optional<Item> selectedItem(Workbench& bench);

    void tree(Workbench& bench, Document& doc);
    void problems(Workbench& bench, Document& doc);
    void artist(Workbench& bench, Document& doc, const JsonText& json);
    void advanced(Workbench& bench, Document& doc, const JsonText& json);
    void field(Workbench& bench, Document& doc, const JsonText& json, const FieldDescriptor& f,
               const std::vector<std::string>& pointers, NodeKind kind);
    bool jsonEditor(Workbench& bench, Document& doc, const char* id, const std::vector<std::string>& pointers,
                    const Json* current, const std::string& what);
    void textView(Workbench& bench, Document& doc);
    void texturePanel(Workbench& bench, const Document& doc, const JsonText& json, const OutlineNode& n);
    void timeline(Workbench& bench, Document& doc, const JsonText& json);
    void curves(Workbench& bench, Document& doc, const JsonText& json);

    void duplicateSelected(Workbench& bench, Document& doc);
    void askRename(Workbench& bench);
    void askDelete(Workbench& bench, Document& doc);

    // Tree and inspector.
    std::vector<OutlineNode> outlineNodes;
    ContentHash outlineOf = 0;
    DocumentId outlineDoc = 0;
    std::set<std::string> collapsed;
    int inspectorTab = 0; ///< 0 Artist, 1 Advanced, 2 Text.
    bool tabChosen = false;
    bool temporary = false;
    std::map<ImGuiID, std::string> buffers;
    std::string text;
    ContentHash textOf = 0;
    DocumentId inspectorDocument = 0;
    // Bottom strip.
    std::string curveFocus;
    bool openCurve = false;
    std::size_t curveKey = 0;
    toolkit::GraphDrag graphDrag;
    toolkit::Graph graph;
    double timelineSpan = 0; ///< Seconds shown (0: fitted).
    struct BarDrag {
        std::string pointer;
        double from = 0;
    } barDrag;
    // Pictures of the texture panel.
    void missingPicture(Workbench& bench, const Document& doc, const std::string& pointer,
                        const std::string& path, const std::string& error);
    std::unique_ptr<view::ScreenTexture> atlas;
    std::uint64_t atlasTextures = 0; ///< The workbench's texture generation the atlas was made in.
    std::string atlasPath;
    std::uint64_t atlasStamp = 0;
    // Popups.
    std::optional<Item> renaming, deleting;
    std::string renameTo, renameError;
    std::vector<Reference> dangling;
    bool openRename = false, openDelete = false;

public:
    /// The tab the demo shows (0 Artist, 1 Advanced, 2 Text).
    void showTab(int tab) {
        inspectorTab = tab;
        tabChosen = true;
    }
    void focusCurve(std::string pointer) {
        curveFocus = std::move(pointer);
        curveKey = 0;
        openCurve = true;
    }
};

Document* EffectWorkspace::effect(Workbench& bench) {
    Document* d = bench.store().find(bench.activeDocument(DocumentKind::Effect));
    if (d && inspectorDocument != d->id()) {
        inspectorDocument = d->id();
        temporary = false;
        buffers.clear();
    }
    return d;
}

const std::vector<OutlineNode>& EffectWorkspace::nodes(const Document& doc) {
    if (outlineDoc != doc.id() || outlineOf != doc.textHash()) {
        outlineDoc = doc.id();
        outlineOf = doc.textHash();
        outlineNodes = doc.json() ? outline(doc.json()->value()) : std::vector<OutlineNode>{};
    }
    return outlineNodes;
}

const OutlineNode* EffectWorkspace::node(const std::string& identity) const {
    for (const OutlineNode& n : outlineNodes) {
        if (n.identity == identity) {
            return &n;
        }
    }
    return nullptr;
}

std::vector<const OutlineNode*> EffectWorkspace::selectedNodes(Workbench& bench) {
    std::vector<const OutlineNode*> out;
    for (const std::string& item : bench.selection(workspaceName).items) {
        if (const OutlineNode* n = node(item)) {
            out.push_back(n);
        }
    }
    return out;
}

std::optional<EffectWorkspace::Item> EffectWorkspace::selectedItem(Workbench& bench) {
    const std::vector<const OutlineNode*> picked = selectedNodes(bench);
    if (picked.size() != 1) {
        return std::nullopt;
    }
    const OutlineNode& n = *picked[0];
    if (const std::optional<ItemKind> k = itemKindOf(n.kind)) {
        return Item{*k, n.label, n.pointer, n.kind};
    }
    if (n.kind == NodeKind::MediumEvent || n.kind == NodeKind::Event) {
        return Item{ItemKind::Emitter, n.label, n.pointer, n.kind};
    }
    return std::nullopt;
}

// ---- Left: library and tree -------------------------------------------------------------------------------

void EffectWorkspace::left(Workbench& bench) {
    Layout& layout = bench.layout();
    const float total = ImGui::GetContentRegionAvail().y;
    const float libraryHeight = std::floor(total * layout.libraryShare);
    if (ImGui::BeginChild("library", {0, libraryHeight}, ImGuiChildFlags_None)) {
        drawLibrary(bench);
    }
    ImGui::EndChild();
    const ImVec2 at = ImGui::GetCursorScreenPos();
    style::splitter("##split-library", false, at, 5, ImGui::GetContentRegionAvail().x, layout.libraryShare,
                    total, .15f, .85f);
    ImGui::SetCursorScreenPos({at.x, at.y + 6});
    if (ImGui::BeginChild("tree", {0, 0}, ImGuiChildFlags_None)) {
        if (Document* doc = effect(bench)) {
            tree(bench, *doc);
        } else {
            style::heading("Effect");
            style::note("Click an effect in the library or use File > Open. Its parts show here.");
        }
    }
    ImGui::EndChild();
}

void EffectWorkspace::tree(Workbench& bench, Document& doc) {
    style::heading("Effect");
    ImGui::SameLine();
    style::faintText(documentLabel(doc));
    if (!doc.json()) {
        if (doc.jsonError()) {
            ImGui::TextColored(style::toVec(style::error), "x not JSON: %s", doc.jsonError()->text().c_str());
        } else {
            style::faintText(doc.flags().loading ? "reading..." : "no text");
        }
        return;
    }
    const std::vector<OutlineNode>& all = nodes(doc);
    Selection& selection = bench.selection(workspaceName);
    Preview& preview = bench.preview();
    const std::string effectId = doc.stableId();
    const std::set<std::string>& muted = preview.muted(effectId);
    const std::set<std::string>& soloed = preview.soloEmitters(effectId);

    // Problems by node: a mark on the node whose pointer holds the problem's.
    std::map<std::string, int> marks;
    for (const Problem& p : doc.problems()) {
        std::string best;
        for (const OutlineNode& n : all) {
            if (p.pointer.rfind(n.pointer, 0) == 0 && n.pointer.size() >= best.size()) {
                best = n.pointer;
            }
        }
        marks[best] += p.blocking ? 100 : 1;
    }

    int hiddenBelow = -1;
    for (std::size_t i = 0; i < all.size(); ++i) {
        const OutlineNode& n = all[i];
        if (hiddenBelow >= 0 && n.depth > hiddenBelow) {
            continue;
        }
        hiddenBelow = -1;
        const bool hasChildren = i + 1 < all.size() && all[i + 1].parent == int(i);
        ImGui::PushID(int(i));
        ImGui::Indent(float(n.depth) * 12.f);
        if (hasChildren) {
            const bool closed = collapsed.contains(n.identity);
            if (ImGui::ArrowButton("##open", closed ? ImGuiDir_Right : ImGuiDir_Down)) {
                closed ? (void)collapsed.erase(n.identity) : (void)collapsed.insert(n.identity);
            }
            ImGui::SameLine(0, 2);
            if (closed) {
                hiddenBelow = n.depth;
            }
        } else {
            ImGui::Dummy({ImGui::GetFrameHeight(), 1});
            ImGui::SameLine(0, 2);
        }
        std::string label = n.label;
        if (!n.present) {
            label += "  (defaults)";
        }
        if (n.kind == NodeKind::Emitter) {
            if (muted.contains(n.label)) {
                label += "  [muted]";
            }
            if (soloed.contains(n.label)) {
                label += "  [solo]";
            }
        }
        if (const auto m = marks.find(n.pointer); m != marks.end()) {
            label += m->second >= 100 ? "  x" : "  !";
        }
        const bool selected = selection.has(n.identity) || (selection.items.empty() && n.parent < 0);
        if (!n.present) {
            ImGui::PushStyleColor(ImGuiCol_Text, style::toVec(style::faint));
        }
        if (ImGui::Selectable(label.c_str(), selected)) {
            if (ImGui::GetIO().KeyCtrl) {
                selection.toggle(n.identity);
            } else {
                selection.only(n.identity);
            }
            if (!tabChosen && n.kind != NodeKind::Effect) {
                showTab(n.kind == NodeKind::Parameter ? 0 : 1);
            }
        }
        if (!n.present) {
            ImGui::PopStyleColor();
        }
        style::tip(std::string(nodeKindName(n.kind)) + "  " + (n.identity.empty() ? "(root)" : n.identity) +
                   (n.present ? "" : "\nnot in the file: its defaults apply; setting a field adds it"));
        if (ImGui::BeginPopupContextItem("node")) {
            selection.only(n.identity);
            if (ImGui::MenuItem("Copy path")) {
                ImGui::SetClipboardText(n.identity.c_str());
            }
            if (n.kind == NodeKind::Emitter) {
                ImGui::Separator();
                const bool isMuted = muted.contains(n.label);
                if (ImGui::MenuItem(isMuted ? "Unmute in preview" : "Mute in preview")) {
                    preview.setMuted(effectId, n.label, !isMuted);
                }
                const bool isSolo = soloed.contains(n.label);
                if (ImGui::MenuItem(isSolo ? "Unsolo in preview" : "Solo in preview")) {
                    std::set<std::string> next = soloed;
                    isSolo ? (void)next.erase(n.label) : (void)next.insert(n.label);
                    preview.setSoloEmitters(effectId, next);
                }
                ImGui::Separator();
                if (ImGui::MenuItem("Duplicate", "Ctrl+D")) {
                    duplicateSelected(bench, doc);
                }
            }
            if (itemKindOf(n.kind)) {
                if (ImGui::MenuItem("Rename...")) {
                    askRename(bench);
                }
            }
            if (itemKindOf(n.kind) || n.kind == NodeKind::MediumEvent || n.kind == NodeKind::Event) {
                if (ImGui::MenuItem("Delete...", "Delete")) {
                    askDelete(bench, doc);
                }
            }
            ImGui::EndPopup();
        }
        ImGui::Unindent(float(n.depth) * 12.f);
        ImGui::PopID();
    }
    style::note("Mute and Solo change the preview only; the file stays as it is.");
}

// ---- Right: the Inspector ---------------------------------------------------------------------------------

void EffectWorkspace::right(Workbench& bench) {
    Document* doc = effect(bench);
    if (!doc) {
        style::note("No effect open. The Inspector shows its parameters (Artist), every field (Advanced) and "
                    "its text.");
        return;
    }
    nodes(*doc);
    problems(bench, *doc);
    if (ImGui::BeginTabBar("inspector")) {
        const char* names[] = {"Artist", "Advanced", "Text"};
        for (int i = 0; i < 3; ++i) {
            const ImGuiTabItemFlags flags =
                tabChosen && inspectorTab == i ? ImGuiTabItemFlags_SetSelected : 0;
            if (ImGui::BeginTabItem(names[i], nullptr, flags)) {
                if (!tabChosen) {
                    inspectorTab = i;
                }
                ImGui::EndTabItem();
            }
        }
        tabChosen = false;
        ImGui::EndTabBar();
    }
    if (ImGui::BeginChild("inspector-body", {0, 0}, ImGuiChildFlags_None)) {
        const JsonText* json = doc->json();
        if (inspectorTab == 2) {
            textView(bench, *doc);
        } else if (!json) {
            ImGui::TextColored(style::toVec(style::error), "x The text is not JSON");
            if (doc->jsonError()) {
                ImGui::TextWrapped("%s", doc->jsonError()->text().c_str());
            }
            style::note("The preview keeps the last valid revision. Fix the file (or the Text tab) and it is "
                        "taken at once.");
        } else if (inspectorTab == 0) {
            artist(bench, *doc, *json);
        } else {
            advanced(bench, *doc, *json);
        }
    }
    ImGui::EndChild();
    if (doc->live() && !ImGui::IsAnyItemActive()) {
        doc->commitLive();
    }
}

void EffectWorkspace::problems(Workbench& bench, Document& doc) {
    const std::vector<Problem>& list = doc.problems();
    const DocumentFlags f = doc.flags();
    if (!doc.readOnlyReasons().empty()) {
        for (const ReadOnlyReason& r : doc.readOnlyReasons()) {
            style::badge("o", "read only: " + r.text, style::warning);
            if (r.cause == ReadOnlyReason::Cause::DuplicateId) {
                std::string& newId = buffers[ImGui::GetID("duplicate-id")];
                ImGui::SetNextItemWidth(-100);
                style::inputString("##new-id", newId);
                ImGui::SameLine();
                if (ImGui::Button("Change Id")) {
                    report(bench, bench.store().changeId(doc.id(), newId));
                    return;
                }
            }
        }
    }
    if (f.previewOutdated) {
        style::badge("~", "the preview plays the last valid revision", style::warning);
    }
    if (list.empty()) {
        return;
    }
    std::size_t errors = 0;
    for (const Problem& p : list) {
        errors += p.blocking ? 1 : 0;
    }
    const std::size_t warnings = list.size() - errors;
    const std::string title = std::to_string(errors) + (errors == 1 ? " error, " : " errors, ") +
                              std::to_string(warnings) + (warnings == 1 ? " warning" : " warnings") +
                              "###problems";
    ImGui::PushStyleColor(ImGuiCol_Text, style::toVec(errors ? style::error : style::warning));
    const bool open = ImGui::CollapsingHeader(title.c_str(), ImGuiTreeNodeFlags_DefaultOpen);
    ImGui::PopStyleColor();
    if (!open) {
        return;
    }
    const float height = std::min(ImGui::GetTextLineHeightWithSpacing() * float(list.size() + 1), 150.f);
    if (ImGui::BeginChild("problems", {0, height}, ImGuiChildFlags_None)) {
        for (std::size_t i = 0; i < list.size(); ++i) {
            const Problem& p = list[i];
            ImGui::PushID(int(i));
            const std::string line = std::string(p.blocking ? "x " : "! ") +
                                     (p.stablePath.empty() ? "(document)" : p.stablePath) + ": " + p.message;
            if (ImGui::Selectable(line.c_str())) {
                // Select the deepest node that holds the field and show it in Advanced.
                std::string best;
                for (const OutlineNode& n : outlineNodes) {
                    if (p.pointer.rfind(n.pointer, 0) == 0 && n.pointer.size() >= best.size()) {
                        best = n.identity;
                    }
                }
                bench.selection(workspaceName).only(best);
                showTab(1);
            }
            style::tip("received " + (p.received.empty() ? "-" : p.received) + "; expected " +
                       (p.expected.empty() ? "-" : p.expected) + " (line " + std::to_string(p.position.line) +
                       ")");
            ImGui::PopID();
        }
    }
    ImGui::EndChild();
}

void EffectWorkspace::artist(Workbench& bench, Document& doc, const JsonText& json) {
    Preview& preview = bench.preview();
    const std::string instance = preview.soloInstance();
    const std::vector<ArtistParameter> params = artistParameters(json.value());
    style::checkboxOr("Preview only", &temporary, !instance.empty(),
                      "Temporary values need Preview Solo (the scene's instances are tuned in the Scene "
                      "workspace)");
    style::tip(
        "On: values are temporary overrides on the preview's instance, never written to the file. Off: "
        "the slider writes the parameter's default in the definition (one history entry per drag).");
    if (params.empty()) {
        style::note("This effect has no parameters. Fields are in Advanced.");
        return;
    }
    const Selection& selection = bench.selection(workspaceName);
    for (std::size_t k = 0; k < params.size(); ++k) {
        const ArtistParameter& p = params[k];
        ImGui::PushID(int(k));
        ImGui::Separator();
        const std::string identity = "parameters[" + p.name + "]";
        const bool picked = selection.has(identity);
        if (picked) {
            ImGui::PushStyleColor(ImGuiCol_Text, style::toVec(style::teal));
        }
        ImGui::TextUnformatted(p.name.c_str());
        if (picked) {
            ImGui::PopStyleColor();
            if (ImGui::IsWindowAppearing()) {
                ImGui::SetScrollHereY();
            }
        }
        ImGui::SameLine();
        style::faintText(p.unit.empty() ? "" : "(" + p.unit + ")");
        const std::optional<double> previewValue =
            instance.empty() ? std::nullopt : preview.overrideOf(instance, p.name);
        const ValueChain chain = parameterValueChain(json.value(), p.name, std::nullopt, previewValue);
        double v = chain.value && chain.value->is_number() ? chain.value->get<double>() : p.defaultValue;
        ImGui::SetNextItemWidth(-70);
        const bool editable = p.tunable || !temporary;
        ImGui::BeginDisabled(!editable);
        const bool changed = ImGui::SliderScalar("##value", ImGuiDataType_Double, &v, &p.minimum, &p.maximum,
                                                 "%.4g", ImGuiSliderFlags_AlwaysClamp);
        ImGui::EndDisabled();
        if (!editable) {
            style::tip("Not tunable on instances (`tunable: false`): only code sets it");
        }
        style::tip("Range " + formatNumber(p.minimum) + " to " + formatNumber(p.maximum) +
                   ". Ctrl+click types a number; Esc while dragging restores.");
        if (temporary) {
            if (changed) {
                preview.setOverride(instance, p.name, v);
            }
        } else {
            liveItem(bench, doc, "Set " + p.name, identity + "/default", {p.pointer + "/default"},
                     changed ? std::optional<Json>(v) : std::nullopt);
        }
        ImGui::SameLine();
        const bool hasPreview = chain.source == ValueSource::PreviewOverride;
        if (style::buttonOr("Reset", hasPreview, chain.resetText.c_str())) {
            preview.setOverride(instance, p.name, std::nullopt);
        }
        if (hasPreview) {
            style::tip(chain.resetText);
        }
        // Source, policy, easing, bindings.
        ImGui::TextDisabled("%s", valueSourceName(chain.source));
        style::tip(chain.resetText);
        ImGui::SameLine();
        ImGui::TextDisabled("| live");
        style::tip(policyExplanation(ApplyPolicy::Live));
        ImGui::SameLine();
        if (p.interpolation == "step" || p.easeSeconds <= 0) {
            ImGui::TextDisabled("| at once");
        } else {
            ImGui::TextDisabled("| eases %s over %s s", p.interpolation.c_str(),
                                formatNumber(p.easeSeconds).c_str());
        }
        if (hasPreview) {
            ImGui::SameLine();
            if (ImGui::SmallButton("Promote to Definition")) {
                const ModelEdit e = promoteToDefinition(json, p.name, v);
                if (e) {
                    report(bench, doc.edit(e.description, e.target, e.text));
                    preview.setOverride(instance, p.name, std::nullopt);
                } else {
                    bench.note(e.error, Message::Level::Warning);
                }
            }
            style::tip("Write this value into the effect as the parameter's default (one history entry)");
        }
        if (!p.bindings.empty()) {
            const std::string header = std::to_string(p.bindings.size()) + " bound fields";
            if (ImGui::TreeNode(header.c_str())) {
                for (const ParameterBinding& b : p.bindings) {
                    ImGui::BulletText("%s = %s + %s x %s", b.stablePath.c_str(),
                                      formatNumber(b.offset).c_str(), formatNumber(b.scale).c_str(),
                                      p.name.c_str());
                }
                ImGui::TreePop();
            }
        } else {
            ImGui::TextDisabled("no field is bound to it");
        }
        ImGui::PopID();
    }
}

void EffectWorkspace::advanced(Workbench& bench, Document& doc, const JsonText& json) {
    std::vector<const OutlineNode*> picked = selectedNodes(bench);
    if (picked.empty() && !outlineNodes.empty()) {
        picked.push_back(&outlineNodes.front());
    }
    if (picked.empty()) {
        return;
    }
    const NodeKind kind = picked[0]->kind;
    for (const OutlineNode* n : picked) {
        if (n->kind != kind) {
            style::note(
                std::to_string(picked.size()) +
                " items of different kinds are selected: select items of one kind to edit them together.");
            return;
        }
    }
    style::heading(nodeKindName(kind));
    ImGui::SameLine();
    if (picked.size() == 1) {
        const std::string path = picked[0]->identity.empty() ? picked[0]->label : picked[0]->identity;
        ImGui::TextUnformatted(path.c_str());
        ImGui::SameLine();
        if (ImGui::SmallButton("Copy path")) {
            ImGui::SetClipboardText(picked[0]->identity.c_str());
        }
        style::tip("The stable path: it names the node by ids, so it survives reordering");
    } else {
        ImGui::Text("%zu selected (mixed values marked)", picked.size());
    }
    if (!picked[0]->present) {
        style::note("Not in the file: its defaults apply; setting a field adds it.");
    }
    if (kind == NodeKind::Light) {
        style::note(
            "The preview shows light in fog. In game, alsoIn3D can light surfaces with a "
            "non-directional disc. Duration 0 keeps the light at the first key while the effect plays.");
    }
    const std::vector<FieldDescriptor>& fields = fieldsOf(kind);
    if (fields.empty()) {
        style::note("A group: select one of its items.");
        return;
    }
    const ImGuiTableFlags flags =
        ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_Resizable;
    if (ImGui::BeginTable("fields", 3, flags)) {
        ImGui::TableSetupColumn("Field", ImGuiTableColumnFlags_WidthStretch, 1.3f);
        ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthStretch, 1.4f);
        ImGui::TableSetupColumn("Source", ImGuiTableColumnFlags_WidthFixed, 58.f);
        for (const FieldDescriptor& f : fields) {
            std::vector<std::string> pointers;
            for (const OutlineNode* n : picked) {
                pointers.push_back(pointerAppend(n->pointer, f.key));
            }
            ImGui::PushID(f.key.c_str());
            ImGui::TableNextRow();
            field(bench, doc, json, f, pointers, kind);
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    if (picked.size() == 1 && kind == NodeKind::Texture) {
        texturePanel(bench, doc, json, *picked[0]);
    }
}

bool EffectWorkspace::jsonEditor(Workbench& bench, Document& doc, const char* id,
                                 const std::vector<std::string>& pointers, const Json* current,
                                 const std::string& what) {
    const ImGuiID key = ImGui::GetID(id);
    std::string& buffer = buffers[key];
    if (ImGui::GetActiveID() != key) {
        buffer = current ? compactJson(*current) : "";
    }
    ImGui::SetNextItemWidth(-1);
    if (!style::inputString(id, buffer, ImGuiInputTextFlags_EnterReturnsTrue, "(default)")) {
        return false;
    }
    if (buffer.empty()) {
        for (const std::string& p : pointers) {
            if (doc.json() && doc.json()->find(p)) {
                report(bench, doc.removeValue(p, "Reset " + what));
            }
        }
        return true;
    }
    const Json parsed = Json::parse(buffer, nullptr, false);
    if (parsed.is_discarded()) {
        bench.note(what + ": \"" + buffer + "\" is not JSON (nothing changed)", Message::Level::Warning);
        return false;
    }
    setAll(bench, doc, pointers, parsed, "Set " + what);
    return true;
}

void EffectWorkspace::field(Workbench& bench, Document& doc, const JsonText& json, const FieldDescriptor& f,
                            const std::vector<std::string>& pointers, NodeKind kind) {
    std::vector<const Json*> values;
    for (const std::string& p : pointers) {
        values.push_back(json.find(p));
    }
    bool mixed = false;
    for (const Json* v : values) {
        mixed = mixed || ((v == nullptr) != (values[0] == nullptr)) || (v && values[0] && *v != *values[0]);
    }
    const Json* value = values[0];
    const std::string stable = stablePathOf(json.value(), pointers[0]);
    const std::string what = stable.empty() ? f.key : stable;

    // Problems on this field.
    std::string fieldProblems;
    bool blocking = false;
    for (const Problem& p : doc.problems()) {
        for (const std::string& ptr : pointers) {
            if (p.pointer == ptr || p.pointer.rfind(ptr + "/", 0) == 0) {
                fieldProblems += (fieldProblems.empty() ? "" : "\n") + p.message;
                blocking = blocking || p.blocking;
            }
        }
    }

    // Name, with the unit; the tooltip says everything the descriptor knows.
    ImGui::TableNextColumn();
    ImGui::AlignTextToFramePadding();
    const std::string label = f.key + (f.unit.empty() ? "" : " (" + f.unit + ")");
    if (!fieldProblems.empty()) {
        ImGui::TextColored(style::toVec(blocking ? style::error : style::warning), "%s %s",
                           blocking ? "x" : "!", label.c_str());
    } else if (!value) {
        ImGui::TextDisabled("%s", label.c_str());
    } else {
        ImGui::TextUnformatted(label.c_str());
    }
    if (ImGui::IsItemClicked()) {
        ImGui::SetClipboardText(what.c_str());
    }
    {
        std::string tip = f.description.empty() ? "" : f.description + "\n";
        tip += std::string("type ") + fieldTypeName(f.type) + " (" + f.schemaType + ")";
        if (f.minimum || f.maximum) {
            tip += "; limits " + (f.minimum ? formatNumber(*f.minimum) : "-") + " to " +
                   (f.maximum ? formatNumber(*f.maximum) : "-");
        }
        if (!f.choices.empty()) {
            tip += "; one of";
            for (const std::string& c : f.choices) {
                tip += " " + c;
            }
        }
        tip +=
            "\ndefault: " + (f.defaultValue.value ? compactJson(*f.defaultValue.value) : std::string("-")) +
            (f.defaultValue.note.empty() ? "" : " (" + f.defaultValue.note + ")");
        tip += "\napplies: " + std::string(policyName(f.policy)) + ": " + policyExplanation(f.policy);
        tip += "\n" + what + " (click the name to copy the path)";
        if (!fieldProblems.empty()) {
            tip += "\n\n" + fieldProblems;
        }
        style::tip(tip);
    }

    // Value.
    ImGui::TableNextColumn();
    if (mixed) {
        ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, true);
    }
    const double* lo = f.minimum ? &*f.minimum : nullptr;
    const double* hi = f.maximum ? &*f.maximum : nullptr;
    const Json shown = value ? *value : f.defaultValue.value.value_or(Json());
    auto number = [&](const char* id, double v, bool integer) {
        const double speed =
            lo && hi ? (*hi - *lo) / 300.0 : std::max(std::abs(v) * 0.01, integer ? 0.2 : 0.005);
        ImGui::SetNextItemWidth(-1);
        double next = v;
        const bool changed = ImGui::DragScalar(
            id, ImGuiDataType_Double, &next, float(speed), lo, hi, integer ? "%.0f" : "%.4g",
            lo && hi ? ImGuiSliderFlags_AlwaysClamp : ImGuiSliderFlags_None);
        std::optional<Json> out;
        if (changed && std::isfinite(next)) {
            out = integer ? Json(std::int64_t(std::llround(next))) : Json(next);
        }
        liveItem(bench, doc, "Set " + what, stable, pointers, out);
    };
    switch (f.type) {
    case FieldType::Number:
    case FieldType::Integer:
        if (shown.is_number() || shown.is_null()) {
            number("##n", numberOr(&shown, 0), f.type == FieldType::Integer);
        } else {
            jsonEditor(bench, doc, "##json", pointers, value, what);
        }
        break;
    case FieldType::Scalar:
    case FieldType::Range:
        if (shown.is_number() || shown.is_null()) {
            number("##n", numberOr(&shown, 0), false);
        } else if (shown.is_array() && shown.size() == 2 && shown[0].is_number() && shown[1].is_number()) {
            double pair[2] = {shown[0].get<double>(), shown[1].get<double>()};
            ImGui::SetNextItemWidth(-1);
            const bool changed =
                ImGui::DragScalarN("##r", ImGuiDataType_Double, pair, 2, 0.01f, lo, hi, "%.4g");
            liveItem(bench, doc, "Set " + what, stable, pointers,
                     changed ? std::optional<Json>(Json::array({pair[0], pair[1]})) : std::nullopt);
            style::tip("Drawn per particle between the two (low, high)");
        } else {
            if (shown.is_object() && shown.contains("param")) {
                ImGui::TextDisabled("= %s + %s x %s", formatNumber(memberNumber(shown, "offset", 0)).c_str(),
                                    formatNumber(memberNumber(shown, "scale", 1)).c_str(),
                                    valueOr(shown, "param", std::string("?")).c_str());
                style::tip("Bound to a parameter (Artist tunes it); edit the binding as JSON below");
            }
            jsonEditor(bench, doc, "##json", pointers, value, what);
        }
        break;
    case FieldType::Boolean: {
        bool b = shown.is_boolean() && shown.get<bool>();
        if (ImGui::Checkbox("##b", &b)) {
            setAll(bench, doc, pointers, b, "Set " + what);
        }
        break;
    }
    case FieldType::Choice:
    case FieldType::Reference: {
        std::vector<std::string> options = f.choices;
        if (f.type == FieldType::Reference) {
            options.clear();
            const Json& root = json.value();
            const char* list = f.referenceTo == "emitter"     ? "emitters"
                               : f.referenceTo == "texture"   ? "textures"
                               : f.referenceTo == "parameter" ? "parameters"
                                                              : nullptr;
            if (list && root.contains(list) && root[list].is_array()) {
                for (const Json& e : root[list]) {
                    options.push_back(elementIdentity(e));
                }
            } else if (f.referenceTo == "effect") {
                for (const std::string& id : bench.catalog().effectIds()) {
                    options.push_back(id);
                }
            }
        }
        const std::string current = shown.is_string() ? shown.get<std::string>() : compactJson(shown);
        ImGui::SetNextItemWidth(-1);
        if (ImGui::BeginCombo("##c", mixed ? "(mixed)" : current.empty() ? "(none)" : current.c_str())) {
            if (!f.required && value && ImGui::Selectable("(default)")) {
                for (const std::string& p : pointers) {
                    report(bench, doc.removeValue(p, "Reset " + what));
                }
            }
            for (const std::string& o : options) {
                if (ImGui::Selectable(o.c_str(), o == current)) {
                    setAll(bench, doc, pointers, o, "Set " + what);
                }
            }
            ImGui::EndCombo();
        }
        if (!shown.is_string() && !shown.is_null()) {
            jsonEditor(bench, doc, "##json", pointers, value, what);
        }
        break;
    }
    case FieldType::Id:
    case FieldType::String: {
        const ImGuiID key = ImGui::GetID("##s");
        std::string& buffer = buffers[key];
        if (ImGui::GetActiveID() != key) {
            buffer = shown.is_string() ? shown.get<std::string>() : "";
        }
        ImGui::SetNextItemWidth(-1);
        if (style::inputString("##s", buffer, ImGuiInputTextFlags_EnterReturnsTrue) && pointers.size() == 1) {
            const std::optional<ItemKind> item = itemKindOf(kind);
            if (f.type == FieldType::Id && item && value && value->is_string()) {
                const ModelEdit e = renameItem(json, *item, value->get<std::string>(), buffer);
                e ? report(bench, doc.edit(e.description, e.target, e.text))
                  : bench.note(e.error, Message::Level::Warning);
            } else {
                setAll(bench, doc, pointers, buffer, "Set " + what);
            }
        }
        if (f.type == FieldType::Id) {
            style::tip("Enter renames it and rewrites every reference to it (one history entry)");
        }
        break;
    }
    case FieldType::Point: {
        double pair[2] = {shown.is_array() && shown.size() == 2 ? numberOr(&shown[0], 0) : 0,
                          shown.is_array() && shown.size() == 2 ? numberOr(&shown[1], 0) : 0};
        ImGui::SetNextItemWidth(-1);
        const bool changed =
            ImGui::DragScalarN("##p", ImGuiDataType_Double, pair, 2, 0.01f, nullptr, nullptr, "%.4g");
        liveItem(bench, doc, "Set " + what, stable, pointers,
                 changed ? std::optional<Json>(Json::array({pair[0], pair[1]})) : std::nullopt);
        break;
    }
    case FieldType::Colour: {
        if (shown.is_array() && shown.size() == 3) {
            float rgb[3] = {float(numberOr(&shown[0], 0)), float(numberOr(&shown[1], 0)),
                            float(numberOr(&shown[2], 0))};
            ImGui::SetNextItemWidth(-1);
            const bool changed =
                ImGui::ColorEdit3("##rgb", rgb, ImGuiColorEditFlags_Float | ImGuiColorEditFlags_HDR);
            liveItem(bench, doc, "Set " + what, stable, pointers,
                     changed ? std::optional<Json>(Json::array({rgb[0], rgb[1], rgb[2]})) : std::nullopt);
            style::tip("Linear RGB; above 1 is HDR. The swatch is for display only (clamped).");
        } else {
            jsonEditor(bench, doc, "##json", pointers, value, what);
        }
        break;
    }
    case FieldType::FloatCurve:
    case FieldType::ColourCurve: {
        const CurveKeys c = readCurve(value, f.defaultValue.value.value_or(Json(1)));
        const std::string summary = c.constant ? "constant " + compactJson(c.keys[0].second)
                                               : std::to_string(c.keys.size()) + " keys, " + c.interpolation;
        if (ImGui::SmallButton(("Edit curve##" + f.key).c_str())) {
            focusCurve(pointers[0]);
        }
        style::tip("Edit it in the bottom strip's Curves tab (over normalised age: 0 at birth, 1 at death)");
        ImGui::SameLine();
        ImGui::TextDisabled("%s", summary.c_str());
        break;
    }
    case FieldType::Object: {
        const std::string child = stablePathOf(json.value(), pointers[0]);
        if (f.child && node(child)) {
            const std::string openLabel = "Open " + f.key;
            const bool narrow =
                ImGui::CalcTextSize(openLabel.c_str()).x + 16 > ImGui::GetContentRegionAvail().x;
            if (ImGui::SmallButton(narrow ? "Open" : openLabel.c_str())) {
                bench.selection(workspaceName).only(child);
            }
        } else {
            jsonEditor(bench, doc, "##json", pointers, value, what);
        }
        break;
    }
    case FieldType::Channel:
    case FieldType::List:
        if (f.type == FieldType::List && shown.is_array()) {
            ImGui::TextDisabled("%zu entries", shown.size());
        }
        jsonEditor(bench, doc, "##json", pointers, value, what);
        break;
    }
    if (mixed) {
        ImGui::PopItemFlag();
    }

    // Source and Reset.
    ImGui::TableNextColumn();
    const ValueChain chain = fieldValueChain(json.value(), pointers[0]);
    const bool canReset = value && !f.required;
    if (canReset) {
        if (ImGui::SmallButton("Reset")) {
            if (pointers.size() == 1) {
                report(bench, doc.removeValue(pointers[0], "Reset " + what));
            } else {
                const JsonText* now = doc.json();
                std::optional<JsonText> edited = now ? std::optional<JsonText>(*now) : std::nullopt;
                for (const std::string& p : pointers) {
                    if (edited && edited->find(p)) {
                        const JsonEdit e = edited->remove(p);
                        edited = e ? JsonText::parse(e.text) : std::nullopt;
                    }
                }
                if (edited) {
                    report(bench, doc.edit("Reset " + what, stable, edited->text()));
                }
            }
        }
        style::tip(chain.resetText);
    } else {
        ImGui::TextDisabled("%s", value ? "required" : "default");
        style::tip(value ? "Required by the format: it has no default to go back to" : chain.resetText);
    }
}

void EffectWorkspace::textView(Workbench& bench, Document& doc) {
    if (textOf != doc.textHash()) {
        text = doc.text();
        textOf = doc.textHash();
    }
    style::note("Edits apply immediately. Ctrl+S saves the file.");
    if (doc.jsonError()) {
        ImGui::TextWrapped("%s", doc.jsonError()->text().c_str());
    }
    // Keep ImGui's internal edit state separate even when two tabs have identical text.
    ImGui::PushID(int(doc.id()));
    ImGuiInputTextFlags flags = ImGuiInputTextFlags_AllowTabInput;
    if (doc.flags().loading || (doc.readOnly() && !doc.live())) {
        flags |= ImGuiInputTextFlags_ReadOnly;
    }
    if (style::inputLines("##text", text, {-1, -1}, flags)) {
        if (!doc.live()) {
            report(bench, doc.beginLive("Edit text", ""));
        }
        if (doc.live()) {
            report(bench, doc.setLive(text));
        }
        textOf = contentHash(text);
    }
    if (ImGui::IsItemDeactivated() && doc.live()) {
        doc.commitLive();
    }
    ImGui::PopID();
}

void EffectWorkspace::missingPicture(Workbench& bench, const Document& doc, const std::string& pointer,
                                     const std::string& path, const std::string& error) {
    // 13.1: only this texture is affected; Aether refuses the effect while it is missing, so the preview
    // keeps its last valid revision and the other documents stay usable.
    style::badge("!", path + ": " + error + ". The preview keeps the effect's last valid revision",
                 style::error);
    if (ImGui::SmallButton("Reload Picture")) {
        bench.reloadPicture(path);
    }
    style::tip("Read the file again (after it was added or fixed outside)");
    ImGui::SameLine();
    const std::filesystem::path folder = bench.contentRoot() / std::filesystem::path(path).parent_path();
    if (ImGui::BeginCombo("##relink", "Link to another picture...")) {
        std::error_code failed;
        std::vector<std::string> pictures;
        for (const auto& item : std::filesystem::directory_iterator(folder, failed)) {
            if (item.path().extension() == ".png") {
                pictures.push_back(contentRelative(item.path(), bench.contentRoot()));
            }
        }
        std::sort(pictures.begin(), pictures.end());
        if (pictures.empty()) {
            ImGui::TextDisabled("no PNG in %s", contentRelative(folder, bench.contentRoot()).c_str());
        }
        for (const std::string& picture : pictures) {
            if (ImGui::Selectable(picture.c_str(), false)) {
                if (Document* editable = bench.store().find(doc.id())) {
                    editable->setValue(pointer + "/path", picture, "Link texture to " + picture);
                }
            }
        }
        ImGui::EndCombo();
    }
    style::tip("Pictures in the same folder; the texture's path changes (one history entry)");
}

void EffectWorkspace::texturePanel(Workbench& bench, const Document& doc, const JsonText& json,
                                   const OutlineNode& n) {
    ImGui::Separator();
    style::heading("Texture");
    const Json* t = json.find(n.pointer);
    if (!t || !t->is_object()) {
        return;
    }
    const std::string path = valueOr(*t, "path", std::string());
    const int columns = std::max(1, int(memberNumber(*t, "columns", 1)));
    const int rows = std::max(1, int(memberNumber(*t, "rows", 1)));
    const int first = int(memberNumber(*t, "first", 0));
    const int frames = int(memberNumber(*t, "frames", double(columns * rows - first)));
    const int padding = int(memberNumber(*t, "padding", 0));
    ImGui::TextWrapped("%s  |  %d x %d cells, frames %d to %d, padding %d px", path.c_str(), columns, rows,
                       first, first + frames - 1, padding);
    if (path.empty()) {
        return;
    }
    std::shared_ptr<const view::StoredPicture> picture = bench.pictures().stored(path);
    if (!picture) {
        if (const std::string error = bench.pictures().error(path); !error.empty()) {
            missingPicture(bench, doc, n.pointer, path, error);
            return;
        }
        bench.pictures().prefetch(path, bench.jobs());
        style::faintText("decoding...");
        return;
    }
    if (!atlas) {
        atlas = std::make_unique<view::ScreenTexture>(bench.renderer());
    }
    if (atlasPath != path || atlasStamp != picture->stamp || atlasTextures != bench.textureGeneration()) {
        atlasTextures = bench.textureGeneration();
        atlas->upload(picture->width, picture->height, picture->rgba, valueOr(*t, "sharp", false));
        atlasPath = path;
        atlasStamp = picture->stamp;
    }
    std::string format = picture->format;
    if (format.rfind("SDL_PIXELFORMAT_", 0) == 0) {
        format = format.substr(16);
    }
    ImGui::TextWrapped("%d x %d px, %s, %s, %s alpha", picture->width, picture->height, format.c_str(),
                       valueOr(*t, "colourSpace", std::string("srgb")).c_str(),
                       valueOr(*t, "alpha", std::string("straight")).c_str());
    if (atlas->empty()) {
        ImGui::TextColored(style::toVec(style::error), "x %s", atlas->error().c_str());
        return;
    }
    const float width = ImGui::GetContentRegionAvail().x;
    const float height = width * float(picture->height) / float(std::max(1, picture->width));
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(at, {at.x + width, at.y + height}, IM_COL32(40, 40, 40, 255));
    for (int y = 0; y < int(height); y += 12) {
        for (int x = (y / 12) % 2 * 12; x < int(width); x += 24) {
            draw->AddRectFilled(
                {at.x + float(x), at.y + float(y)},
                {std::min(at.x + width, at.x + float(x + 12)), std::min(at.y + height, at.y + float(y + 12))},
                IM_COL32(60, 60, 60, 255));
        }
    }
    ImGui::Image(atlas->id(), {width, height});

    // Grid overlay: valid cells, the padding inset, the cell of Frame Info.
    const aether::TextureDef* def = nullptr;
    const aether::EffectDefinition* effectDef = doc.active() ? doc.active()->definition.get() : nullptr;
    if (effectDef) {
        for (const aether::TextureDef& d : effectDef->textures) {
            def = d.id == n.label ? &d : def;
        }
    }
    const float cw = width / float(columns), ch = height / float(rows);
    for (int cell = 0; cell < columns * rows; ++cell) {
        const int cx = cell % columns, cy = cell / columns;
        const ImVec2 a{at.x + float(cx) * cw, at.y + float(cy) * ch};
        const bool valid = cell >= first && cell < first + frames;
        draw->AddRect(a, {a.x + cw, a.y + ch}, valid ? style::tealDim : IM_COL32(120, 60, 60, 160));
        if (def && padding > 0) {
            const aether::FrameRect r = aether::frameRect(*def, cell, {picture->width, picture->height});
            draw->AddRect({at.x + r.u0 * width, at.y + r.v0 * height},
                          {at.x + r.u1 * width, at.y + r.v1 * height}, IM_COL32(255, 255, 255, 40));
        }
        draw->AddText({a.x + 3, a.y + 2}, valid ? style::faint : IM_COL32(150, 80, 80, 255),
                      std::to_string(cell).c_str());
    }

    // Frame Info: what a particle of each emitter using this texture shows at the clock's time.
    ImGui::Separator();
    style::heading("Frame Info");
    if (!effectDef || !def) {
        style::note("Needs a valid revision of the effect (its loader fixes the cells).");
        return;
    }
    const int textureIndex = int(def - effectDef->textures.data());
    const double now = bench.preview().clock().seconds();
    std::vector<double> params;
    for (const aether::Parameter& p : effectDef->parameters) {
        params.push_back(p.defaultValue);
    }
    bool any = false;
    for (const aether::EmitterDef& e : effectDef->emitters) {
        if (e.render.texture != textureIndex) {
            continue;
        }
        any = true;
        const double born = e.timing.start + (e.timing.bursts.empty() ? 0 : e.timing.bursts.front().at);
        const double lifetime = std::max(
            1e-6, .5 * (e.particle.lifetime.low.value(params) + e.particle.lifetime.high.value(params)));
        const double age = now - born;
        if (age < 0) {
            ImGui::TextWrapped("%s: its first particle is born at %.3f s", e.id.c_str(), born);
            continue;
        }
        const aether::FlipbookFrame frame = aether::flipbookFrame(*def, e.render.animation, age, lifetime, 0);
        if (!frame.visible || age > lifetime) {
            ImGui::Text("%s: at %.3f s its first particle (born %.3f s, life %.3f s) shows nothing",
                        e.id.c_str(), now, born, lifetime);
            continue;
        }
        char line[160];
        std::snprintf(line, sizeof line, "%s: age %.3f s of %.3f s: cell %d", e.id.c_str(), age, lifetime,
                      frame.a);
        std::string info = line;
        if (frame.blend > 0) {
            std::snprintf(line, sizeof line, " + cell %d (blend %.2f)", frame.b, frame.blend);
            info += line;
        }
        ImGui::TextWrapped("%s", info.c_str());
        const int cx = frame.a % columns, cy = frame.a / columns;
        const ImVec2 a{at.x + float(cx) * cw, at.y + float(cy) * ch};
        draw->AddRect(a, {a.x + cw, a.y + ch}, style::teal, 0, 0, 2.f);
    }
    if (!any) {
        style::note("No emitter draws with this texture.");
    } else {
        style::faintText(
            "For a particle born at the emitter's first emission, parameters at their defaults.");
    }
}

// ---- Bottom: the effect-level timeline and the curves ----------------------------------------------------

void EffectWorkspace::bottom(Workbench& bench) {
    Document* doc = effect(bench);
    if (!doc || !doc->json()) {
        style::note(doc ? "The effect's text is not JSON: the timeline needs it." : "No effect open.");
        return;
    }
    if (ImGui::BeginTabBar("bottom")) {
        if (ImGui::BeginTabItem("Timeline (effect level)")) {
            timeline(bench, *doc, *doc->json());
            ImGui::EndTabItem();
        }
        const ImGuiTabItemFlags curveFlags = openCurve ? ImGuiTabItemFlags_SetSelected : 0;
        openCurve = false;
        if (ImGui::BeginTabItem("Curves", nullptr, curveFlags)) {
            curves(bench, *doc, *doc->json());
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
}

void EffectWorkspace::timeline(Workbench& bench, Document& doc, const JsonText& json) {
    const Json& root = json.value();
    PreviewClock& clock = bench.preview().clock();
    const double dt = clock.stepSeconds();
    Selection& selection = bench.selection(workspaceName);

    struct Bar {
        std::string label, identity, startPointer, lengthPointer;
        double start = 0, length = 0; ///< length 0: until stopped (drawn to the end).
        double tail = 0;              ///< Expected particle life after the emission ends.
        std::vector<std::pair<double, std::string>> marks; ///< Bursts and events: time, pointer of `at`.
        bool spawned = false, endless = false;
        ImU32 colour = IM_COL32(127, 176, 200, 220);
    };
    std::vector<Bar> bars;
    double end = 1;
    auto list = [&](const char* key) -> const Json* {
        return root.contains(key) && root[key].is_array() ? &root[key] : nullptr;
    };
    if (const Json* emitters = list("emitters")) {
        for (std::size_t i = 0; i < emitters->size(); ++i) {
            const Json& e = (*emitters)[i];
            Bar b;
            const std::string at = pointerAppend("/emitters", i);
            b.label = elementIdentity(e);
            b.identity = "emitters[" + b.label + "]";
            b.startPointer = at + "/start";
            b.lengthPointer = at + "/duration";
            b.start = memberNumber(e, "start", 0);
            b.length = memberNumber(e, "duration", 0);
            b.spawned = valueOr(e, "spawnedOnly", false);
            const bool rate = e.contains("rate");
            b.endless = rate && b.length <= 0;
            const Json* particle = e.contains("particle") ? &e["particle"] : nullptr;
            b.tail = rangeHigh(
                root, particle && particle->contains("lifetime") ? &(*particle)["lifetime"] : nullptr, 1);
            if (e.contains("bursts") && e["bursts"].is_array()) {
                for (std::size_t k = 0; k < e["bursts"].size(); ++k) {
                    b.marks.emplace_back(b.start + memberNumber(e["bursts"][k], "at", 0),
                                         pointerAppend(at + "/bursts", k) + "/at");
                }
            }
            if (!rate) {
                b.length = 0;
            }
            end = std::max(end, b.start + b.length + b.tail);
            for (const auto& m : b.marks) {
                end = std::max(end, m.first + b.tail);
            }
            bars.push_back(std::move(b));
        }
    }
    if (const Json* lights = list("lights")) {
        for (std::size_t i = 0; i < lights->size(); ++i) {
            const Json& l = (*lights)[i];
            Bar b;
            const std::string at = pointerAppend("/lights", i);
            b.label = "light " + elementIdentity(l);
            b.identity = "lights[" + elementIdentity(l) + "]";
            b.startPointer = at + "/start";
            b.lengthPointer = at + "/duration";
            b.start = memberNumber(l, "start", 0);
            b.length = memberNumber(l, "duration", 0);
            b.endless = b.length <= 0;
            b.colour = IM_COL32(232, 200, 110, 220);
            end = std::max(end, b.start + b.length);
            bars.push_back(std::move(b));
        }
    }
    if (const Json* medium = list("medium")) {
        for (std::size_t i = 0; i < medium->size(); ++i) {
            const Json& m = (*medium)[i];
            Bar b;
            const std::string at = pointerAppend("/medium", i);
            b.label = "medium " + valueOr(m, "kind", std::string("?"));
            b.identity = stablePathOf(root, at);
            b.startPointer = at + "/at";
            b.lengthPointer = at + "/duration";
            b.start = memberNumber(m, "at", 0);
            b.length = memberNumber(m, "duration", 0);
            b.colour = IM_COL32(150, 150, 220, 220);
            if (b.length <= 0) {
                b.marks.emplace_back(b.start, b.startPointer);
            }
            end = std::max(end, b.start + b.length);
            bars.push_back(std::move(b));
        }
    }
    const double fitted = std::clamp(end * 1.1, 1.0, 30.0);
    const double span = timelineSpan > 0 ? timelineSpan : fitted;

    // Header: what is edited, the time under the clock, zoom.
    ImGui::TextDisabled("Editing the effect level of %s  |  seconds after the instance starts  |  snap %s s",
                        doc.stableId().c_str(), formatNumber(dt).c_str());
    ImGui::SameLine();
    if (ImGui::SmallButton("Fit")) {
        timelineSpan = 0;
    }
    style::tip(
        "Ctrl+wheel zooms; click the ruler to move the time; drag a bar to move its start, its right edge "
        "to trim it, a mark to move a burst; Esc while dragging restores. Bars: emission; pale: expected "
        "particle life after it; marks: bursts and instant medium events; teal: the clock (double click a "
        "mark to jump to it).");

    const float labelWidth = 110;
    const float rowHeight = std::round(ImGui::GetFontSize() + 4);
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float width = std::max(50.f, ImGui::GetContentRegionAvail().x - labelWidth - 8);
    const float x0 = origin.x + labelWidth;
    auto xOf = [&](double t) { return x0 + float(t / span) * width; };
    ImDrawList* draw = ImGui::GetWindowDrawList();

    // Ruler.
    const float rulerHeight = 16;
    ImGui::SetCursorScreenPos({x0, origin.y});
    ImGui::InvisibleButton("ruler", {width, rulerHeight});
    if (ImGui::IsItemActive()) {
        const double t = std::clamp(double(ImGui::GetIO().MousePos.x - x0) / width * span, 0.0, span);
        clock.pause();
        clock.seekSeconds(t);
    }
    if (ImGui::IsItemHovered() && ImGui::GetIO().KeyCtrl && ImGui::GetIO().MouseWheel != 0) {
        timelineSpan = std::clamp(span * (ImGui::GetIO().MouseWheel > 0 ? .8 : 1.25), .1, 60.0);
    }
    double tick = 0.1;
    while (span / tick > 12) {
        tick *= tick * 10 < span / 6 ? 5 : 2;
    }
    for (double t = 0; t <= span + 1e-9; t += tick) {
        const float x = xOf(t);
        draw->AddLine({x, origin.y}, {x, origin.y + rulerHeight}, style::separator);
        draw->AddText({x + 3, origin.y}, style::faint, formatNumber(t).c_str());
    }
    const float rowsTop = origin.y + rulerHeight + 2;

    for (std::size_t i = 0; i < bars.size(); ++i) {
        const Bar& b = bars[i];
        ImGui::PushID(int(i));
        const float y = rowsTop + float(i) * rowHeight;
        const bool picked = selection.has(b.identity);
        if (picked) {
            draw->AddRectFilled({origin.x, y}, {x0 + width, y + rowHeight - 1}, IM_COL32(46, 196, 182, 30));
        }
        ImGui::SetCursorScreenPos({origin.x, y});
        if (ImGui::Selectable(b.label.c_str(), picked, 0, {labelWidth - 6, rowHeight - 2})) {
            selection.only(b.identity);
        }
        auto dragged = [&](const char* id, ImVec2 a, ImVec2 size, const std::string& pointer, double value,
                           const std::string& what) {
            ImGui::SetCursorScreenPos(a);
            ImGui::InvisibleButton(id, {std::max(size.x, 4.f), size.y});
            if (ImGui::IsItemHovered() || ImGui::IsItemActive()) {
                ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
            }
            if (ImGui::IsItemActivated()) {
                selection.only(b.identity);
                barDrag = {pointer, value};
                report(bench, doc.beginLive(what, b.identity));
            }
            if (ImGui::IsItemActive() && barDrag.pointer == pointer) {
                if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
                    doc.cancelLive();
                    ImGui::ClearActiveID();
                    barDrag = {};
                    return;
                }
                const double delta =
                    double(ImGui::GetMouseDragDelta(ImGuiMouseButton_Left, 0).x) / width * span;
                const double next = snapped(barDrag.from + delta, dt);
                if (doc.live() && std::abs(next - value) > 1e-9) {
                    report(bench, doc.setLiveValue(pointer, next));
                }
            }
            if (ImGui::IsItemDeactivated() && barDrag.pointer == pointer) {
                doc.commitLive();
                barDrag = {};
            }
            if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                clock.pause();
                clock.seekSeconds(value);
            }
        };
        const float barTop = y + 2, barBottom = y + rowHeight - 3;
        if (b.length > 0 || b.endless) {
            const float a = xOf(b.start);
            const float e = b.endless ? x0 + width : xOf(b.start + b.length);
            draw->AddRectFilled({a, barTop}, {e, barBottom},
                                b.spawned ? IM_COL32(127, 176, 200, 90) : b.colour, 2);
            if (b.tail > 0 && !b.endless) {
                draw->AddRectFilled({e, barTop + 3}, {xOf(b.start + b.length + b.tail), barBottom - 3},
                                    IM_COL32(127, 176, 200, 60));
            }
            if (b.endless) {
                draw->AddText({e - 70, barTop - 2}, IM_COL32(20, 30, 36, 255), "until stopped");
            }
            dragged("move", {a, barTop}, {std::max(4.f, e - a - 6), barBottom - barTop}, b.startPointer,
                    b.start, "Move " + b.label);
            if (!b.endless) {
                dragged("trim", {e - 5, barTop}, {8, barBottom - barTop}, b.lengthPointer, b.length,
                        "Trim " + b.label);
            }
        }
        for (std::size_t k = 0; k < b.marks.size(); ++k) {
            const auto& [t, pointer] = b.marks[k];
            const float x = xOf(t);
            draw->AddTriangleFilled({x, barTop}, {x + 5, (barTop + barBottom) * .5f}, {x, barBottom},
                                    style::warning);
            draw->AddTriangleFilled({x, barTop}, {x - 5, (barTop + barBottom) * .5f}, {x, barBottom},
                                    style::warning);
            if (b.tail > 0 && b.length <= 0 && !b.endless) {
                draw->AddRectFilled({x + 5, barTop + 3}, {xOf(t + b.tail), barBottom - 3},
                                    IM_COL32(127, 176, 200, 60));
            }
            ImGui::PushID(int(k));
            const double relative = pointer == b.startPointer ? t : t - b.start;
            dragged("mark", {x - 5, barTop}, {10, barBottom - barTop}, pointer, relative,
                    "Move burst of " + b.label);
            ImGui::PopID();
        }
        if (b.spawned && b.marks.empty() && b.length <= 0) {
            draw->AddText({x0 + 4, y + 1}, style::faint, "spawned by events only");
        }
        ImGui::PopID();
    }
    // The clock's time, and the loop.
    const float bottomY = rowsTop + float(bars.size()) * rowHeight;
    const float cx = xOf(clock.seconds());
    if (clock.looping()) {
        draw->AddRectFilled({xOf(double(clock.loopIn()) * dt), origin.y},
                            {xOf(double(clock.loopOut()) * dt), origin.y + 4}, style::tealDim);
    }
    draw->AddLine({cx, origin.y}, {cx, bottomY}, style::teal, 1.5f);
    ImGui::SetCursorScreenPos({origin.x, bottomY + 2});
    ImGui::Dummy({1, 1});
}

void EffectWorkspace::curves(Workbench& bench, Document& doc, const JsonText& json) {
    // The curves of the selected emitter (its particle) or light.
    struct Option {
        std::string pointer, label;
        const FieldDescriptor* field;
    };
    std::vector<Option> options;
    for (const OutlineNode* n : selectedNodes(bench)) {
        const OutlineNode* owner = n;
        while (owner && owner->kind != NodeKind::Emitter && owner->kind != NodeKind::Light &&
               owner->parent >= 0) {
            owner = &outlineNodes[std::size_t(owner->parent)];
        }
        if (!owner) {
            continue;
        }
        const NodeKind kind = owner->kind == NodeKind::Emitter ? NodeKind::Particle : owner->kind;
        const std::string base =
            owner->kind == NodeKind::Emitter ? owner->pointer + "/particle" : owner->pointer;
        for (const FieldDescriptor& f : fieldsOf(kind)) {
            if (f.type == FieldType::FloatCurve || f.type == FieldType::ColourCurve) {
                options.push_back({pointerAppend(base, f.key), owner->label + " " + f.key, &f});
            }
        }
        break;
    }
    // Follow the selected light or emitter. An old index may point at a different light after deletion.
    if (options.empty() && !curveFocus.empty() && json.find(curveFocus)) {
        if (const std::optional<std::pair<NodeKind, std::string>> at = fieldAt(curveFocus)) {
            if (const FieldDescriptor* f = fieldOf(at->first, at->second)) {
                options.insert(options.begin(), {curveFocus, stablePathOf(json.value(), curveFocus), f});
            }
        }
    }
    if (options.empty()) {
        style::note("Select an emitter, its particle or a light: its curves over normalised age (or over the "
                    "light's time) are edited here.");
        return;
    }
    if (std::none_of(options.begin(), options.end(),
                     [&](const Option& o) { return o.pointer == curveFocus; })) {
        curveFocus = options[0].pointer;
        curveKey = 0;
    }
    const Option* option = &options[0];
    for (const Option& o : options) {
        option = o.pointer == curveFocus ? &o : option;
    }
    ImGui::SetNextItemWidth(220);
    if (ImGui::BeginCombo("##curve", option->label.c_str())) {
        for (const Option& o : options) {
            const Json* v = json.find(o.pointer);
            if (ImGui::Selectable((o.label + (v ? "" : "  (default)")).c_str(), o.pointer == curveFocus)) {
                curveFocus = o.pointer;
                curveKey = 0;
            }
        }
        ImGui::EndCombo();
    }
    const FieldDescriptor& f = *option->field;
    const Json* value = json.find(curveFocus);
    const bool colour = f.type == FieldType::ColourCurve;
    CurveKeys c = readCurve(value, f.defaultValue.value.value_or(colour ? Json::array({1, 1, 1}) : Json(1)));
    const std::string what = stablePathOf(json.value(), curveFocus);
    curveKey = std::min(curveKey, c.keys.size() - 1);

    ImGui::SameLine();
    ImGui::SetNextItemWidth(90);
    if (ImGui::BeginCombo("##interp", c.interpolation.c_str())) {
        for (const char* i : {"step", "linear", "smooth"}) {
            if (ImGui::Selectable(i, c.interpolation == i)) {
                c.interpolation = i;
                report(bench, doc.setValue(curveFocus, writeCurve(c), "Interpolate " + what + " " + i));
            }
        }
        ImGui::EndCombo();
    }
    style::tip("Aether's interpolations only: step, linear, smooth (smoothstep between keys)");
    ImGui::SameLine();
    if (ImGui::SmallButton("Add key")) {
        std::size_t widest = 1;
        for (std::size_t i = 1; i < c.keys.size(); ++i) {
            if (c.keys[i].first - c.keys[i - 1].first > c.keys[widest].first - c.keys[widest - 1].first) {
                widest = i;
            }
        }
        const double t = .5 * (c.keys[widest].first + c.keys[widest - 1].first);
        const Json v = colour ? c.keys[widest - 1].second : Json(curveAt(c, t));
        c.keys.insert(c.keys.begin() + std::ptrdiff_t(widest), {t, v});
        curveKey = widest;
        report(bench, doc.setValue(curveFocus, writeCurve(c), "Add key to " + what));
    }
    ImGui::SameLine();
    if (style::buttonOr("Remove key", c.keys.size() > 2,
                        "A curve keeps at least two keys (Reset makes it the default)")) {
        c.keys.erase(c.keys.begin() + std::ptrdiff_t(curveKey));
        curveKey = std::min(curveKey, c.keys.size() - 1);
        report(bench, doc.setValue(curveFocus, writeCurve(c), "Remove key from " + what));
    }
    ImGui::SameLine();
    if (style::buttonOr("Reset", value != nullptr, "Already the default")) {
        report(bench, doc.removeValue(curveFocus, "Reset " + what));
    }
    ImGui::SameLine();
    ImGui::TextDisabled("x: %s", f.key == "overTime" ? "the light's time, 0 to 1 of its duration"
                                                     : "normalised age, 0 at birth, 1 at death");

    // The selected key, by number.
    {
        auto& [t, v] = c.keys[curveKey];
        double tv = t;
        ImGui::SetNextItemWidth(90);
        const double tMin = curveKey > 0 ? c.keys[curveKey - 1].first : 0.0;
        const double tMax = curveKey + 1 < c.keys.size() ? c.keys[curveKey + 1].first : 1.0;
        const bool movedT = ImGui::DragScalar("t##key", ImGuiDataType_Double, &tv, .005f, &tMin, &tMax,
                                              "%.3f", ImGuiSliderFlags_AlwaysClamp);
        std::optional<Json> next;
        if (movedT) {
            t = tv;
            next = writeCurve(c);
        }
        liveItem(bench, doc, "Edit " + what, what, {curveFocus}, next);
        ImGui::SameLine();
        if (colour) {
            float rgb[3] = {float(numberOr(v.is_array() && v.size() == 3 ? &v[0] : nullptr, 0)),
                            float(numberOr(v.is_array() && v.size() == 3 ? &v[1] : nullptr, 0)),
                            float(numberOr(v.is_array() && v.size() == 3 ? &v[2] : nullptr, 0))};
            ImGui::SetNextItemWidth(260);
            const bool changed =
                ImGui::ColorEdit3("value##key", rgb, ImGuiColorEditFlags_Float | ImGuiColorEditFlags_HDR);
            std::optional<Json> out;
            if (changed) {
                v = Json::array({rgb[0], rgb[1], rgb[2]});
                out = writeCurve(c);
            }
            liveItem(bench, doc, "Edit " + what, what, {curveFocus}, out);
            style::tip("Linear RGB, HDR above 1; the swatches are for display only (clamped, sRGB)");
        } else {
            double vv = numberOr(&v, 0);
            ImGui::SetNextItemWidth(90);
            const bool changed =
                ImGui::DragScalar("value##key", ImGuiDataType_Double, &vv, .01f, nullptr, nullptr, "%.4g");
            std::optional<Json> out;
            if (changed) {
                v = vv;
                out = writeCurve(c);
            }
            liveItem(bench, doc, "Edit " + what, what, {curveFocus}, out);
        }
        ImGui::SameLine();
        ImGui::TextDisabled("key %zu of %zu%s", curveKey + 1, c.keys.size(),
                            c.constant ? " (a constant now)" : "");
    }

    if (colour) {
        // A gradient strip of display swatches, keys as ticks; click a tick to pick the key.
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const float width = ImGui::GetContentRegionAvail().x - 8, height = 26;
        ImDrawList* draw = ImGui::GetWindowDrawList();
        for (int i = 0; i < 64; ++i) {
            const double t = (double(i) + .5) / 64.0;
            Json rgb = c.keys.front().second;
            for (std::size_t k = 1; k < c.keys.size(); ++k) {
                if (t >= c.keys[k - 1].first && t <= c.keys[k].first) {
                    const double span = std::max(1e-9, c.keys[k].first - c.keys[k - 1].first);
                    double u = c.interpolation == "step" ? 0 : (t - c.keys[k - 1].first) / span;
                    u = c.interpolation == "smooth" ? u * u * (3 - 2 * u) : u;
                    rgb = Json::array();
                    for (std::size_t ch = 0; ch < 3; ++ch) {
                        const double a = numberOr(&c.keys[k - 1].second[ch], 0),
                                     b = numberOr(&c.keys[k].second[ch], 0);
                        rgb.push_back(a + (b - a) * u);
                    }
                } else if (t > c.keys.back().first) {
                    rgb = c.keys.back().second;
                }
            }
            draw->AddRectFilled({at.x + width * float(i) / 64.f, at.y},
                                {at.x + width * float(i + 1) / 64.f, at.y + height}, displayColour(rgb));
        }
        for (std::size_t k = 0; k < c.keys.size(); ++k) {
            const float x = at.x + width * float(c.keys[k].first);
            draw->AddTriangleFilled({x, at.y + height}, {x - 5, at.y + height + 8},
                                    {x + 5, at.y + height + 8}, k == curveKey ? style::teal : style::faint);
            ImGui::SetCursorScreenPos({x - 6, at.y + height});
            ImGui::PushID(int(k));
            if (ImGui::InvisibleButton("key", {12, 10})) {
                curveKey = k;
            }
            ImGui::PopID();
        }
        ImGui::SetCursorScreenPos({at.x, at.y + height + 12});
        return;
    }

    // A float curve on the graph editor: keys as handles.
    double lo = 0, hi = 1;
    for (const auto& k : c.keys) {
        lo = std::min(lo, numberOr(&k.second, 0));
        hi = std::max(hi, numberOr(&k.second, 0));
    }
    hi = hi + (hi - lo) * .1;
    graph.x.minimum = 0;
    graph.x.maximum = 1;
    graph.x.gridStep = .25;
    graph.x.unit = f.key == "overTime" ? "time" : "age";
    graph.x.decimals = 2;
    graph.y.minimum = lo;
    graph.y.maximum = hi;
    graph.traces.resize(1);
    graph.traces[0].points.clear();
    for (int i = 0; i <= 96; ++i) {
        const double t = double(i) / 96.0;
        graph.traces[0].points.push_back({t, curveAt(c, t)});
    }
    graph.traces[0].colour = toolkit::Rgba::hex(0x2ec4b6);
    graph.handles.clear();
    for (std::size_t k = 0; k < c.keys.size(); ++k) {
        toolkit::GraphHandle h;
        h.at = {c.keys[k].first, numberOr(&c.keys[k].second, 0)};
        h.colour = k == curveKey ? toolkit::Rgba::hex(0x2ec4b6) : toolkit::Rgba::hex(0xffffff);
        h.limits.minX = k > 0 ? c.keys[k - 1].first : 0.0;
        h.limits.maxX = k + 1 < c.keys.size() ? c.keys[k + 1].first : 1.0;
        if (f.minimum) {
            h.limits.minY = *f.minimum;
        }
        if (f.maximum) {
            h.limits.maxY = *f.maximum;
        }
        h.name = "key";
        graph.handles.push_back(h);
    }
    const ImVec2 room = ImGui::GetContentRegionAvail();
    const toolkit::GraphEvents events =
        toolkit::graphEditor("curve", graph, graphDrag, room.x - 4, std::max(60.f, room.y - 4));
    if (events.grabbed) {
        curveKey = *events.grabbed;
        report(bench, doc.beginLive("Edit " + what, what));
    }
    if (events.dragged && doc.live()) {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            doc.cancelLive();
            graphDrag.handle.reset();
        } else {
            c.keys[*events.dragged].first = events.value.x;
            c.keys[*events.dragged].second = std::round(events.value.y * 1e4) / 1e4;
            report(bench, doc.setLiveValue(curveFocus, writeCurve(c)));
        }
    }
    if (events.released && doc.live()) {
        doc.commitLive();
    }
}

// ---- Toolbar, popups, shortcuts ---------------------------------------------------------------------------

void EffectWorkspace::toolbar(Workbench& bench) {
    Document* doc = effect(bench);
    Preview& preview = bench.preview();
    const bool solo = doc && preview.mode() == PreviewMode::Solo && preview.soloEffect() == doc->stableId();
    if (style::buttonOr("Preview Solo", doc && !solo,
                        doc ? "Already playing alone" : "Open an effect first")) {
        bench.focus(doc->id());
    }
    style::tip("Show just this effect in the current environment. Scene restores the scene's instances.");
    ImGui::SameLine();
    if (style::buttonOr("Replay to Current Time", preview.hasLiveRevisions(),
                        "Nothing to replay: no change waits for living particles")) {
        preview.replayToCurrentTime();
    }
    style::tip(
        "Edits made while playing reach new births only; this replays the history with them up to now");
    ImGui::SameLine(0, 16);
    const bool editable = doc && doc->json() && !doc->flags().readOnly;
    const auto add = [&](const ModelEdit& e) {
        if (!e) {
            bench.note(e.error, Message::Level::Warning);
            return;
        }
        const auto result = doc->edit(e.description, e.target, e.text);
        if (!result) {
            report(bench, result);
            return;
        }
        bench.selection(workspaceName).only(e.target);
        nodes(*doc);
        if (const auto* added = node(e.target)) {
            for (int p = added->parent; p >= 0; p = outlineNodes[std::size_t(p)].parent) {
                collapsed.erase(outlineNodes[std::size_t(p)].identity);
            }
            showTab(1);
            if (added->kind == NodeKind::Light) {
                focusCurve(added->pointer + "/overTime");
            }
        }
    };
    if (style::buttonOr("+ Emitter", editable, "Open an editable effect with valid JSON")) {
        add(addEmitter(*doc->json()));
    }
    ImGui::SameLine();
    if (style::buttonOr("+ Light", editable, "Open an editable effect with valid JSON")) {
        add(addEffectLight(*doc->json()));
    }
    style::tip("Add a warm flash at the effect origin. Edit its duration and fade in Advanced and Curves.");
    const std::optional<Item> item = doc && doc->json() ? selectedItem(bench) : std::nullopt;
    const bool emitter = item && item->node == NodeKind::Emitter;
    ImGui::SameLine();
    if (style::buttonOr("Duplicate", emitter, "Select one emitter")) {
        duplicateSelected(bench, *doc);
    }
    ImGui::SameLine();
    if (style::buttonOr("Rename", item && itemKindOf(item->node),
                        "Select one parameter, texture, emitter or light")) {
        askRename(bench);
    }
    ImGui::SameLine();
    if (style::buttonOr("Delete", item.has_value(), "Select one item")) {
        askDelete(bench, *doc);
    }
    ImGui::SameLine(0, 16);
    const std::string effectId = doc ? doc->stableId() : "";
    const bool isMuted = emitter && preview.muted(effectId).contains(item->id);
    if (style::buttonOr(isMuted ? "Unmute" : "Mute", emitter, "Select one emitter")) {
        preview.setMuted(effectId, item->id, !isMuted);
    }
    style::tip("Preview only: the emitter emits nothing (the file is not changed)");
    ImGui::SameLine();
    const bool isSolo = emitter && preview.soloEmitters(effectId).contains(item->id);
    if (style::buttonOr(isSolo ? "Unsolo" : "Solo", emitter, "Select one emitter")) {
        std::set<std::string> next = preview.soloEmitters(effectId);
        isSolo ? (void)next.erase(item->id) : (void)next.insert(item->id);
        preview.setSoloEmitters(effectId, next);
    }
    style::tip("Preview only: every other emitter is muted, but those it spawns into");
}

void EffectWorkspace::duplicateSelected(Workbench& bench, Document& doc) {
    const std::optional<Item> item = doc.json() ? selectedItem(bench) : std::nullopt;
    if (!item || item->node != NodeKind::Emitter) {
        return;
    }
    const ModelEdit e = duplicateEmitter(*doc.json(), item->id);
    if (e) {
        report(bench, doc.edit(e.description, e.target, e.text));
        bench.selection(workspaceName).only(e.target);
    } else {
        bench.note(e.error, Message::Level::Warning);
    }
}

void EffectWorkspace::askRename(Workbench& bench) {
    renaming = selectedItem(bench);
    if (renaming && itemKindOf(renaming->node)) {
        renameTo = renaming->id;
        renameError.clear();
        openRename = true;
    }
}

void EffectWorkspace::askDelete(Workbench& bench, Document& doc) {
    deleting = doc.json() ? selectedItem(bench) : std::nullopt;
    if (!deleting) {
        return;
    }
    if (deleting->node == NodeKind::MediumEvent || deleting->node == NodeKind::Event) {
        report(bench, doc.removeValue(deleting->pointer, "Delete " + deleting->id));
        bench.selection(workspaceName).items.clear();
        deleting.reset();
        return;
    }
    const ModelEdit e = deleteItem(*doc.json(), deleting->kind, deleting->id);
    if (e) {
        report(bench, doc.edit(e.description, e.target, e.text));
        bench.selection(workspaceName).items.clear();
        deleting.reset();
    } else if (!e.dangling.empty()) {
        dangling = e.dangling;
        openDelete = true;
    } else {
        bench.note(e.error, Message::Level::Warning);
        deleting.reset();
    }
}

void EffectWorkspace::dialogs(Workbench& bench) {
    Document* doc = bench.store().find(bench.activeDocument(DocumentKind::Effect));
    if (openRename) {
        ImGui::OpenPopup("Rename###rename");
        openRename = false;
    }
    if (ImGui::BeginPopupModal("Rename###rename", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("New id for %s:", renaming ? renaming->id.c_str() : "?");
        if (ImGui::IsWindowAppearing()) {
            ImGui::SetKeyboardFocusHere();
        }
        ImGui::SetNextItemWidth(260);
        const bool enter = style::inputString("##id", renameTo, ImGuiInputTextFlags_EnterReturnsTrue);
        if (!renameError.empty()) {
            ImGui::TextColored(style::toVec(style::error), "x %s", renameError.c_str());
        }
        style::faintText("Every reference to it is rewritten (events, followEmitter, textures, bindings).");
        if ((ImGui::Button("Rename") || enter) && doc && doc->json() && renaming) {
            const ModelEdit e = renameItem(*doc->json(), renaming->kind, renaming->id, renameTo);
            if (e) {
                report(bench, doc->edit(e.description, e.target, e.text));
                bench.selection(workspaceName).only(e.target);
                ImGui::CloseCurrentPopup();
            } else {
                renameError = e.error;
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    if (openDelete) {
        ImGui::OpenPopup("Delete###delete");
        openDelete = false;
    }
    if (ImGui::BeginPopupModal("Delete###delete", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("Other parts of the effect refer to %s:", deleting ? deleting->id.c_str() : "?");
        for (const Reference& r : dangling) {
            ImGui::BulletText("%s (%s)", r.description.c_str(), r.stablePath.c_str());
        }
        style::faintText(
            "Remove them too: events to it go, followEmitter and texture members are dropped, channels "
            "reading a deleted texture become alpha, bindings are frozen at the parameter's default.");
        if (ImGui::Button("Delete with references") && doc && doc->json() && deleting) {
            const ModelEdit e =
                deleteItem(*doc->json(), deleting->kind, deleting->id, DanglingReferences::Remove);
            e ? report(bench, doc->edit(e.description, e.target, e.text))
              : bench.note(e.error, Message::Level::Warning);
            bench.selection(workspaceName).items.clear();
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

void EffectWorkspace::shortcuts(Workbench& bench) {
    Document* doc = effect(bench);
    if (!doc || ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)) {
        return;
    }
    if (ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_D, false)) {
        duplicateSelected(bench, *doc);
    } else if (!ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Delete, false)) {
        askDelete(bench, *doc);
    }
}
} // namespace

std::unique_ptr<Workspace> makeEffectWorkspace() {
    return std::make_unique<EffectWorkspace>();
}

void showEffectTab(Workspace& workspace, int tab) {
    if (auto* effect = dynamic_cast<EffectWorkspace*>(&workspace)) {
        effect->showTab(tab);
    }
}

void focusEffectCurve(Workspace& workspace, std::string pointer) {
    if (auto* effect = dynamic_cast<EffectWorkspace*>(&workspace)) {
        effect->focusCurve(std::move(pointer));
    }
}
} // namespace michelsonMorley
