#include "view/assembly.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <imgui.h>

namespace nursery {
namespace {
constexpr ImVec4 mint{.69f, .90f, .59f, 1}, dim{.64f, .76f, .7f, 1}, gold{1, .79f, .42f, 1};
constexpr ImU32 line = IM_COL32(124, 175, 149, 135), text = IM_COL32(218, 237, 228, 255);
using Kind = veg::OrganKind;
std::string label(const veg::Organ& n) {
    switch (n.kind) {
    case Kind::Stem:
        return "Stem";
    case Kind::Head:
        return "Flower head";
    case Kind::Centre:
        return "Centre";
    case Kind::Petal:
        return "Petal " + std::to_string(n.slot);
    default:
        return "Leaf " + std::to_string(n.slot);
    }
}
void title(const char* s) {
    ImGui::Spacing();
    ImGui::TextColored(mint, "%s", s);
    ImGui::Separator();
}
bool slider(const char* s, double& x, double a, double b) {
    ImGui::SetNextItemWidth(-81);
    return ImGui::SliderScalar(s, ImGuiDataType_Double, &x, &a, &b, "%.3f", ImGuiSliderFlags_AlwaysClamp);
}
bool bloomControls(veg::Blueprint& next) {
    bool enabled = next.bloom.has_value(), changed = false;
    int& count = next.species.petals;
    if (ImGui::Checkbox("Layered bloom", &enabled)) {
        if (enabled) {
            next.bloom.emplace().layers.push_back({count});
        } else {
            next.bloom.reset();
        }
        changed = true;
    }
    if (!enabled) {
        return changed;
    }
    auto& b = *next.bloom;
    changed |= ImGui::Checkbox("Spiral", &b.spiral);
    changed |= slider("Openness", b.openness, 0, 1);
    changed |= slider("Variation", b.variation, 0, .5);
    if (ImGui::TreeNode("Head curve")) {
        for (int i = 0; i < 3; ++i) {
            ImGui::PushID(i);
            ImGui::TextUnformatted(i == 0 ? "Outer" : i == 1 ? "Middle" : "Inner");
            auto& v = b.envelope[i];
            changed |= slider("Radius", v.x, .1, 1.5);
            changed |= slider("Height", v.y, -1, 1);
            changed |= slider("Depth", v.z, -1, 1);
            ImGui::PopID();
        }
        ImGui::TreePop();
    }
    for (size_t i = 0; i < b.layers.size(); ++i) {
        ImGui::PushID(int(i));
        auto& layer = b.layers[i];
        if (ImGui::TreeNode("layer", "Layer %zu    %d petals", i + 1, layer.count)) {
            int other = count - layer.count;
            ImGui::SetNextItemWidth(-81);
            if (ImGui::SliderInt("Count", &layer.count, std::max(1, 3 - other), 32 - other, "%d",
                                 ImGuiSliderFlags_AlwaysClamp)) {
                count = other + layer.count;
                changed = true;
            }
            changed |= slider("Rotation", layer.angle, -360, 360);
            changed |= slider("Length", layer.length, .25, 1.5);
            changed |= slider("Overlap", layer.overlap, .2, 2);
            changed |= slider("Tilt", layer.tilt, -85, 85);
            changed |= slider("Height", layer.height, -1, 1);
            if (other >= 3 && ImGui::SmallButton("Remove layer")) {
                b.layers.erase(b.layers.begin() + i);
                count = other;
                changed = true;
            }
            ImGui::TreePop();
        }
        ImGui::PopID();
    }
    if (b.layers.size() < 8 && count < 32 && ImGui::Button("Add layer")) {
        int add = std::min(5, 32 - count);
        b.layers.push_back({add, 180. / add});
        count += add;
        changed = true;
    }
    return changed;
}
bool blade(const veg::Organ& n) {
    return n.kind == Kind::Petal || n.kind == Kind::Leaf;
}
} // namespace
void AssemblyEditor::replace(veg::Blueprint next) {
    library.ensureAssets();
    library.library.validate(next.petals, library.materials);
    library.library.validate(next.leaves, library.materials);
    for (auto& [key, edit] : next.edits) {
        if (edit.surface) {
            library.library.validate(*edit.surface, library.materials);
        }
    }
    auto full = veg::assemble(next, false, library.materials);
    auto reduced = veg::assemble(next, true, library.materials);
    std::optional<CentreKey> key;
    if (next.centre) {
        key = CentreKey{*next.centre, next.species.seed, full.find("centre")->pigment};
    }
    if (centreKey != key) {
        for (auto& m : centreMeshes) {
            if (m.handle) {
                library.models().releaseModel(m.handle);
                m = {};
            }
        }
        centreKey = key;
    }
    // Group matching materials once per edit. Zoom only changes the largest
    // visible footprint in each group, independent of geometry or organ tint.
    mapGroups.clear();
    surfaceUses.clear();
    bool reverse = next.bloom && full.find("centre")->depth >= 0;
    for (size_t i = 0; i < full.organs.size(); ++i) {
        const auto& organ = full.organs[i];
        if (!organ.visible || !blade(organ)) {
            continue;
        }
        const auto e = next.edits.find(organ.id);
        const auto& r = e != next.edits.end() && e->second.surface ? *e->second.surface
                        : organ.kind == Kind::Petal                ? next.petals
                                                                   : next.leaves;
        reverse = reverse && r.layers.opacity == 1;
        auto material = build::mapRecipe(r);
        auto it = std::ranges::find(mapGroups, material, &MapGroup::key);
        surfaceUses.push_back({i, size_t(it - mapGroups.begin())});
        if (it == mapGroups.end()) {
            mapGroups.push_back({std::move(material)});
        }
    }
    // Find the closest overlapping petal once after an edit. Per-frame work is linear.
    for (auto& use : surfaceUses) {
        const auto& a = full.organs[use.organ];
        if (a.kind != Kind::Petal || !next.bloom) {
            continue;
        }
        double best = -.4;
        for (const auto& other : surfaceUses) {
            const auto& b = full.organs[other.organ];
            if (b.kind != Kind::Petal || b.depth < a.depth || use.organ == other.organ) {
                continue;
            }
            double x = a.tip.x, y = a.tip.y, u = b.tip.x, v = b.tip.y;
            double score = (x * u + y * v) / std::max(1e-10, std::hypot(x, y) * std::hypot(u, v));
            if (score > best) {
                best = score;
                use.neighbour = other.organ;
            }
        }
    }
    // The GPU index order is part of the cached geometry. Changing opacity can change that order.
    if (reverseOpaque != reverse) {
        if (stem) {
            library.models().releaseModel(stem);
            stem = {};
        }
        for (const auto& m : models) {
            library.models().releaseModel(m.full);
            library.models().releaseModel(m.coarse);
        }
        models.clear();
        reverseOpaque = reverse;
    }
    motion = {};
    plant = std::move(full);
    small = std::move(reduced);
    draft = std::move(next);
    if (!plant.find(selection)) {
        selection = "head";
    }
    uploaded = false;
}
void AssemblyEditor::start(const veg::Species& s) {
    if (plant.mesh.empty()) {
        replace({s, {}});
    }
    active = true;
}
void AssemblyEditor::open(const std::filesystem::path& file) {
    replace(veg::loadAssembly(file));
    active = true;
    path = file;
    camera = {};
    scroll = true;
}
void AssemblyEditor::files(const veg::Species& s) {
    for (int i = 0; i < 3; ++i) {
        ImGui::SameLine();
        if (ImGui::Button(i == 0 ? "Open" : i == 1 ? "Save as" : "Rebuild", {82, 0})) {
            message.clear();
            overwrite = false;
            if (i == 2) {
                ImGui::OpenPopup("Rebuild assembly");
                continue;
            }
            save = i == 1;
            auto suggested = path;
            if (save && !path.string().ends_with(".assembly.json")) {
                suggested = std::filesystem::current_path() / "flower.assembly.json";
            }
            std::snprintf(filename, sizeof(filename), "%s", suggested.string().c_str());
            ImGui::OpenPopup("Assembly file");
        }
    }
    if (ImGui::BeginPopupModal("Rebuild assembly", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("Replace edits with %s?", s.id.c_str());
        if (ImGui::Button("Rebuild from species")) {
            try {
                replace({s, {}});
                camera = {};
                path.clear();
                scroll = true;
            } catch (const std::exception& e) {
                message = e.what();
            }
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    if (ImGui::BeginPopupModal("Assembly file", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted(save ? "Save a self-contained .assembly.json file"
                                    : "Open an assembly or a v4 species");
        if (!save) {
            for (auto name : {"aster", "flower", "poppy", "iris", "tulip", "daisy", "rose"}) {
                ImGui::SameLine();
                if (ImGui::Button(name)) {
                    const std::string id(name);
                    const auto suffix = id == "aster" || id == "flower" ? ".plant.json" : ".assembly.json";
                    auto file = assets / "vegetation" / (id + suffix);
                    std::snprintf(filename, sizeof(filename), "%s", file.string().c_str());
                }
            }
        }
        ImGui::SetNextItemWidth(585);
        if (ImGui::InputText("##file", filename, sizeof(filename))) {
            overwrite = false;
        }
        if (!message.empty()) {
            ImGui::TextWrapped("%s", message.c_str());
        }
        if (ImGui::Button(save ? (overwrite ? "Replace file" : "Save") : "Open file")) {
            try {
                if (save && !std::string_view(filename).ends_with(".assembly.json")) {
                    throw std::runtime_error("Choose a .assembly.json filename");
                }
                if (save && std::filesystem::exists(filename) && !overwrite) {
                    overwrite = true;
                } else {
                    if (save) {
                        veg::saveAssembly(draft, filename);
                        path = filename;
                    } else {
                        open(filename);
                    }
                    message = std::string(save ? "Saved " : "Opened ") + path.filename().string();
                    ImGui::CloseCurrentPopup();
                }
            } catch (const std::exception& e) {
                message = e.what();
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) {
            message.clear();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}
void AssemblyEditor::hierarchy(float w, float h) {
    ImGui::BeginChild("Hierarchy", {w, h}, ImGuiChildFlags_AlwaysUseWindowPadding);
    title("Plant structure");
    ImGui::TextColored(dim, "%s", draft.species.id.c_str());
    ImGui::Text("%zu parts    /    %zu edited", plant.organs.size(), draft.edits.size());
    ImGui::Checkbox("Connection graph", &graph);
    ImGui::BeginChild("Tree", {0, 0});
    auto* list = ImGui::GetWindowDrawList();
    // Display the crown before its children, then the leaves in source node order.
    auto row = [&](const veg::Organ& n) {
        float depth = n.parent.empty() ? 0 : n.parent == "head" ? 2 : 1;
        ImGui::PushID(n.id.c_str());
        auto a = ImGui::GetCursorScreenPos();
        float left = 8 + depth * 16;
        if (depth > 0) {
            list->AddLine({a.x + left - 16, a.y - 5}, {a.x + left - 16, a.y + 13}, line);
            list->AddLine({a.x + left - 16, a.y + 13}, {a.x + left - 5, a.y + 13}, line);
        }
        if (ImGui::Selectable("##part", n.id == selection, 0, {0, 26})) {
            selection = n.id;
        }
        if (scroll && selection == n.id) {
            ImGui::SetScrollHereY(.3f);
            scroll = false;
        }
        auto c = n.pigment;
        list->AddCircleFilled({a.x + left + 4, a.y + 13}, 5, ImColor(c[0], c[1], c[2]));
        list->AddText({a.x + left + 17, a.y + 5}, n.visible ? text : line, label(n).c_str());
        if (draft.edits.contains(n.id)) {
            list->AddText({a.x + w - 55, a.y + 5}, ImColor(gold), n.visible ? "*" : "off");
        }
        ImGui::PopID();
    };
    row(*plant.find("stem"));
    row(*plant.find("head"));
    row(*plant.find("centre"));
    for (auto kind : {Kind::Petal, Kind::Leaf}) {
        for (auto& n : plant.organs) {
            if (n.kind == kind) {
                row(n);
            }
        }
    }
    ImGui::EndChild();
    ImGui::EndChild();
}
void AssemblyEditor::inspector(float w, float h) {
    ImGui::BeginChild("Properties", {w, h}, ImGuiChildFlags_AlwaysUseWindowPadding);
    const auto& n = *plant.find(selection);
    auto e = draft.edits.contains(selection) ? draft.edits.at(selection) : veg::Adjustment{};
    auto next = draft;
    bool changed = false;
    title("Selected part");
    ImGui::TextColored(gold, "%s", label(n).c_str());
    if (!n.parent.empty()) {
        ImGui::TextColored(dim, "Attached to %s", n.parent.c_str());
        ImGui::Text("Stem position   %.3f m", n.anchor.arc);
    } else {
        ImGui::TextColored(dim, "4 connected sections");
    }
    const bool canEditSurface = device && surfaces && (blade(n) || n.kind == Kind::Head);
    if (canEditSurface) {
        if (ImGui::RadioButton("Shape", !surfacePanel)) {
            surfacePanel = false;
        }
        ImGui::SameLine();
        if (ImGui::RadioButton("Surface", surfacePanel)) {
            surfacePanel = true;
        }
    }
    if (!canEditSurface || !surfacePanel) {
        title("Shape");
        if (n.kind == Kind::Stem) {
            changed |= slider("Radius", next.species.radius, .001, next.species.height * .1);
            changed |= slider("Curve", next.species.curvature, 0, 2);
        } else {
            changed |= slider(n.kind == Kind::Centre ? "Size" : "Length", e.length, .35, 1.65);
            if (n.kind == Kind::Centre) {
                bool enabled = next.centre.has_value();
                if (ImGui::Checkbox("Stamens and pistil", &enabled)) {
                    if (enabled) {
                        next.centre.emplace();
                    } else {
                        next.centre.reset();
                    }
                    changed = true;
                }
                if (next.centre) {
                    auto& c = *next.centre;
                    ImGui::SetNextItemWidth(-81);
                    changed |=
                        ImGui::SliderInt("Stamens", &c.stamens, 1, 64, "%d", ImGuiSliderFlags_AlwaysClamp);
                    changed |= slider("Pistil", c.pistil, .18, .65);
                    changed |=
                        ImGui::ColorEdit3("Pistil colour", c.colour.data(), ImGuiColorEditFlags_NoInputs);
                }
            }
            if (n.kind != Kind::Centre) {
                changed |= slider("Width", e.width, .3, 2);
                changed |= slider("Angle", e.angle, -180, 180);
            }
            if (blade(n)) {
                changed |= ImGui::Checkbox("Visible", &e.visible);
            }
            if (n.kind == Kind::Head) {
                int before = next.species.petals;
                changed |= bloomControls(next);
                ImGui::SetNextItemWidth(-81);
                if (!next.bloom && ImGui::SliderInt("Petals", &next.species.petals, 3, 32, "%d",
                                                    ImGuiSliderFlags_AlwaysClamp)) {
                    changed = true;
                }
                if (before != next.species.petals) {
                    for (int j = next.species.petals + 1; j <= 32; ++j) {
                        next.edits.erase("petal." + std::to_string(j));
                    }
                    changed = true;
                }
            }
        }
        title("Pigment");
        auto c = n.pigment;
        if (ImGui::ColorEdit3("##colour", c.data(), ImGuiColorEditFlags_NoInputs)) {
            e.pigment = c;
            changed = true;
        }
        ImGui::SameLine();
        ImGui::TextColored(dim, "%s", e.pigment ? "Local colour" : "Inherited");
        if (ImGui::Button("Reset part", {-1, 0})) {
            e = {};
            if (n.kind == Kind::Centre) {
                next.centre.reset();
            }
            if (n.kind == Kind::Head) {
                next.bloom.reset();
            }
            changed = true;
        }
        title("View");
        if (ImGui::Button("Fit plant", {(w - 32) / 2, 0})) {
            camera = {};
        }
        ImGui::SameLine();
        if (ImGui::Button("Flower", {-1, 0})) {
            bloom = true;
        }
        ImGui::SetNextItemWidth(-1);
        ImGui::Combo("##lod", &lod, "Automatic LOD\0Full geometry\0Reduced geometry\0");
        ImGui::Checkbox("Show bindings", &guides);
        ImGui::TextColored(dim, "Seed %u", draft.species.seed);
        if (device) {
            ImGui::Checkbox("3D surfaces", &surfaces);
            if (surfaces) {
                ImGui::TextColored(dim, "%zu shared shapes", models.size());
                ImGui::TextColored(dim, "%zu map sets   %.2f / 32 MiB", library.mapCount(),
                                   library.mapBytes() / 1048576.);
            }
        } else {
            ImGui::TextColored(dim, "2D software preview");
        }
    } else {
        changed |= modifiers(n, next, e);
    }
    if (changed) {
        if (e == veg::Adjustment{}) {
            next.edits.erase(selection);
        } else {
            next.edits[selection] = e;
        }
        try {
            replace(std::move(next));
            message.clear();
        } catch (const std::exception& ex) {
            message = ex.what();
        }
    }
    ImGui::EndChild();
}
void AssemblyEditor::canvas(float w, float h, veg::Frame frame) {
    library.beginMaps();
    const auto a = ImGui::GetCursorScreenPos();
    ImVec2 z{a.x + w, a.y + h}, mid{a.x + w / 2, a.y + h / 2};
    ImGui::InvisibleButton("Plant view", {w, h});
    const auto& io = ImGui::GetIO();
    const float fit = float(std::min(w * .76, h * .80) / (plant.form.arc.back() + plant.form.flowerRadius));
    if (!camera.placed) {
        camera.centre = {0, -(plant.form.arc.back() + plant.form.flowerRadius) * .5};
        camera.placed = true;
    }
    auto pose = veg::animate(plant.form, frame);
    if (bloom) {
        const auto tip = veg::deform(plant.find("head")->anchor, pose);
        camera.centre = {tip.x, -tip.y};
        camera.zoom = float(std::min(w, h) * .42 / (fit * plant.form.flowerRadius));
        bloom = false;
    }
    float scale = fit * camera.zoom;
    // Switch before the stem of the poppy becomes subpixel. Reuse the
    // existing hysteresis so wheel motion cannot flip between projections.
    bool wanted = lod == 2 || (lod == 0 && scale * plant.form.arc.back() < (low ? 128 : 112));
    if (low != wanted) {
        low = wanted;
        uploaded = false;
    }
    auto& model = low ? small : plant;
    auto at = [&](veg::Vec2 p) {
        return ImVec2{mid.x + float((p.x - camera.centre.x) * scale),
                      mid.y - float((p.y + camera.centre.y) * scale)};
    };
    auto world = [&](ImVec2 p) {
        return veg::Vec2{camera.centre.x + (p.x - mid.x) / scale, -camera.centre.y - (p.y - mid.y) / scale};
    };
    auto screen = [&](const veg::Vertex& v) { return at(veg::deform(v, pose)); };
    auto* list = ImGui::GetWindowDrawList();
    list->PushClipRect(a, z, true);
    list->AddRectFilledMultiColor(a, z, IM_COL32(23, 43, 44, 255), IM_COL32(23, 43, 44, 255),
                                  IM_COL32(37, 61, 53, 255), IM_COL32(37, 61, 53, 255));
    auto root = at({});
    selectedTip.reset();
    bool three = device && surfaces && !(lod == 0 && low);
    picking = ImGui::IsItemHovered() && ImGui::IsMouseReleased(0);
    const veg::Organ* hit = nullptr;
    if (three) {
        if (lod != 2) {
            motion.advance(plant, frame, scale);
        }
        hit = render3D(int(w), int(h), scale, pose, world(io.MousePos));
        list->AddImage(ImTextureID(target.get()), a, z);
    } else if (device) {
        if (!preview) {
            preview = std::make_unique<prkos::paint::PlantPreview>(device, renderer, assets);
        }
        if (!uploaded) {
            preview->upload(model.mesh);
            uploaded = true;
        }
        auto* img =
            preview->draw(pose, int(w * 2), int(h * 2), (root.x - a.x) * 2, (root.y - a.y) * 2, scale * 2);
        list->AddImage(ImTextureID(img), a, z);
    } else {
        for (auto& v : model.mesh) {
            auto c = v.colour;
            list->PrimReserve(1, 1);
            list->PrimVtx(screen(v), ImGui::GetFontTexUvWhitePixel(), ImColor(c[0], c[1], c[2]));
        }
    }
    const auto& n = *model.find(selection);
    auto p = screen(n.anchor), q = selectedTip ? at(*selectedTip) : screen(n.tip);
    bool hover = ImGui::IsItemHovered();
    bool down = ImGui::IsItemActive();
    bool handle = guides && n.visible && blade(n) && std::hypot(q.x - p.x, q.y - p.y) > 8;
    if (guides) {
        if (n.kind == Kind::Head || n.kind == Kind::Stem) {
            for (const auto& part : model.organs) {
                if (part.parent == n.id && part.visible) {
                    auto u = screen(part.anchor), v = screen(part.tip);
                    list->AddLine(u, v, line, 1.5f);
                    list->AddCircleFilled(u, 4, ImColor(mint));
                }
            }
        }
        list->AddLine(p, q, ImColor(gold), 1.6f);
        list->AddCircleFilled(p, 5, ImColor(mint));
        if (handle) {
            list->AddCircleFilled(q, 9, IM_COL32(16, 25, 24, 255));
            list->AddCircleFilled(q, 6, ImColor(gold));
            if (hover && std::hypot(q.x - io.MousePos.x, q.y - io.MousePos.y) < 14) {
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            }
        }
    }
    std::string info = std::string(three ? "3D surfaces"
                                   : low ? "Reduced 2D"
                                         : "Full 2D") +
                       "   /   " + std::to_string(three ? triangles : model.mesh.size() / 3) + " triangles";
    list->AddText({a.x + 18, a.y + 16}, text, info.c_str());
    list->AddText({a.x + 18, z.y - 32}, ImColor(mint),
                  guides ? "Green  /  joint      Gold  /  selected part" : "Bindings hidden");
    list->PopClipRect();
    if (!down) {
        dragging = false;
    }
    if (hover && ImGui::IsMouseClicked(0)) {
        dragging = handle && std::hypot(q.x - io.MousePos.x, q.y - io.MousePos.y) < 14;
    }
    if (hover && ImGui::IsMouseReleased(0) &&
        io.MouseDragMaxDistanceSqr[0] < io.MouseDragThreshold * io.MouseDragThreshold) {
        if (auto* part = hit ? hit : model.pick(world(io.MousePos), pose)) {
            selection = part->id;
            scroll = true;
        }
    }
    if (dragging && handle && down && ImGui::IsMouseDragging(0)) {
        auto next = draft;
        auto& e = next.edits[selection];
        double dx = io.MousePos.x - p.x, dy = io.MousePos.y - p.y;
        e.length = std::clamp(e.length * std::hypot(dx, dy) / std::hypot(q.x - p.x, q.y - p.y), .35, 1.65);
        e.angle = std::remainder(
            e.angle + (std::atan2(dy, dx) - std::atan2(double(q.y - p.y), double(q.x - p.x))) / veg::degree,
            360.);
        replace(std::move(next));
    } else if (!dragging) {
        auto delta = down && ImGui::IsMouseDragging(0) ? io.MouseDelta : ImVec2{};
        camera.move(int(w), int(h), fit, {io.MousePos.x - a.x, io.MousePos.y - a.y},
                    hover ? io.MouseWheel : 0, {delta.x, delta.y}, .1, 128);
    }
}
void AssemblyEditor::draw(float w, float h, veg::Frame frame) {
    if (!plant.find(selection)) {
        selection = "head";
    }
    float left = std::clamp(w * .19f, 188.f, 252.f), right = std::clamp(w * .22f, 235.f, 300.f);
    float middle = w - left - right - 2 * ImGui::GetStyle().ItemSpacing.x;
    hierarchy(left, h);
    ImGui::SameLine();
    ImGui::BeginGroup();
    canvas(middle, h - (graph ? 92.f : 0.f), frame);
    if (graph) {
        ImGui::BeginChild("Connection path", {middle, 84}, ImGuiChildFlags_AlwaysUseWindowPadding);
        auto* node = plant.find(selection);
        std::vector<const veg::Organ*> chain;
        while (node) {
            chain.push_back(node);
            node = plant.find(node->parent);
        }
        ImGui::TextColored(dim, "Attachment path   /   select a parent");
        for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
            if (it != chain.rbegin()) {
                ImGui::SameLine();
                ImGui::TextColored(mint, "--");
                ImGui::SameLine();
            }
            if (ImGui::Button(label(**it).c_str(), {(middle - 110) / 3, 30})) {
                selection = (*it)->id;
                scroll = true;
            }
        }
        ImGui::EndChild();
    }
    ImGui::EndGroup();
    ImGui::SameLine();
    inspector(right, h);
}
} // namespace nursery
