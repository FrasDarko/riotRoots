#include "atlas/rhizome/plannedWay.hpp"
#include "atlas/rhizomeConsole.hpp"
#include "atlas/runtime.hpp"
#include <algorithm>
#include <cmath>
#include <imgui.h>
#include <utility>

namespace atlas {
namespace ui = ImGui;
namespace rz = prkos::rhizome;
namespace {
constexpr ImVec4 mint{.32f, .89f, .78f, 1}, ice{.50f, .76f, 1, 1}, amber{1, .72f, .33f, 1},
    coral{1, .45f, .4f, 1};
void section(const char* title) {
    ui::Spacing();
    ui::TextColored(ice, "%s", title);
    ui::Separator();
}
void line(const char* label, const char* format, auto... values) {
    ui::TextDisabled("%s", label);
    ui::SameLine(ui::GetContentRegionMax().x * .40f);
    ui::Text(format, values...);
}
ImVec4 colourOf(rz::GrowthState state) {
    switch (state) {
    case rz::GrowthState::Growing:
    case rz::GrowthState::Reached:
        return mint;
    case rz::GrowthState::Empty:
    case rz::GrowthState::Paused:
        return ice;
    case rz::GrowthState::InvalidSurface:
        return coral;
    default:
        return amber;
    }
}
std::string text(std::string_view s) {
    return std::string(s);
}
} // namespace

void RhizomeConsole::experimentTab() {
    if (!live_) {
        ui::TextWrapped("Grows one tip over the surfaces of this level's buildings. Nothing of the game "
                        "changes, and nothing is computed until it is enabled.");
        ui::BeginDisabled(loading_.valid());
        if (ui::Button("Enable")) {
            ask({.what = Order::Enable});
        }
        ui::SameLine();
        if (ui::Button("Greenhouse demonstration")) {
            ask({.what = Order::Enable});
            ask({.what = Order::Follow, .text = "rhizome/recipes/greenhouse-left-arm.json"});
        }
        ui::EndDisabled();
        return;
    }
    const auto& growth = live_->growth();
    const auto state = growth.state();
    ui::TextColored(colourOf(state), "%s", text(nameOf(state)).c_str());
    if (growth.cause() != rz::Cause::None) {
        ui::SameLine();
        ui::TextDisabled("%s, %s", text(nameOf(growth.cause())).c_str(),
                         text(nameOf(growth.closed())).c_str());
    }
    ui::SameLine(ui::GetContentRegionMax().x - 60);
    if (ui::SmallButton("Turn off")) {
        ask({.what = Order::Disable});
        return;
    }
    line("Grown", "%.2f m   %.2f H", growth.lengthM(), growth.lengthM() / growth.rules().heightM);
    if (growth.hasGoal()) {
        if (state == rz::GrowthState::NoRoute) {
            line("Still to go", "%s", "nothing leads there");
        } else {
            line("Still to go", "%.2f m", std::max(0., growth.decision().distanceM));
        }
        const double h = growth.rules().heightM, barren = growth.withoutHeadwayM();
        line("No headway for", "%.2f m   %.2f of %.2f H", barren, barren / h, growth.patienceM() / h);
        ui::SetItemTooltip("Grown since it was last nearer to its goal than ever before.\nAt the second "
                           "number it tries something else.");
        if (growth.attempts() == 0) {
            line("Recovery", "0 of %d", rz::mostAttempts);
        } else {
            line("Recovery", "%d of %d, %s", growth.attempts(), rz::mostAttempts,
                 text(nameOf(growth.recovery())).c_str());
        }
        ui::SetItemTooltip(
            "1  calmer: it wanders no more, and what else pulls it pulls less\n2  straight "
            "for the goal: nothing else pulls\n3  another way: one that does without the gate it "
            "did not get through\nThen it is dormant and grows no more.");
    }
    section("Place");
    const auto choose = [&](const char* label, Tool which) {
        const bool on = tool == which;
        if (on) {
            ui::PushStyleColor(ImGuiCol_Button, ImVec4{.15f, .45f, .4f, 1});
        }
        if (ui::Button(label)) {
            tool = on ? Tool::None : which;
        }
        if (on) {
            ui::PopStyleColor();
        }
    };
    choose("Plant", Tool::Plant);
    ui::SetItemTooltip("Press on a building and drag the way it should grow");
    ui::SameLine();
    choose("Set goal", Tool::Goal);
    ui::SameLine();
    ui::BeginDisabled(!growth.hasGoal());
    if (ui::Button("Clear goal")) {
        ask({.what = Order::ClearGoal});
    }
    ui::EndDisabled();
    ui::SameLine();
    ui::BeginDisabled(state == rz::GrowthState::Empty);
    choose("Turn", Tool::Turn);
    ui::SetItemTooltip("Drag from the tip the way it should go on");
    ui::EndDisabled();
    section("Run");
    if (state == rz::GrowthState::Growing) {
        if (ui::Button("Pause")) {
            ask({.what = Order::Pause});
        }
    } else if (ui::Button("Grow")) {
        ask({.what = state == rz::GrowthState::Paused ? Order::Run : Order::Reset});
    }
    ui::SameLine();
    if (ui::Button("Step")) {
        ask({.what = Order::Pause});
        ask({.what = Order::Step});
    }
    ui::SetItemTooltip("One tick of its clock");
    ui::SameLine();
    if (ui::Button("To next decision")) {
        ask({.what = Order::Pause});
        ask({.what = Order::Decision});
    }
    ui::SameLine();
    if (ui::Button("Reset")) {
        ask({.what = Order::Reset});
    }
    float speed = float(live_->speed);
    ui::SetNextItemWidth(-110);
    if (ui::SliderFloat("clock", &speed, .1f, 100, "%.1fx", ImGuiSliderFlags_Logarithmic)) {
        ask({.what = Order::Speed, .value = speed});
    }
    if (live_->lateS() > 0) {
        ui::TextColored(amber, "%.1f s behind its clock", live_->lateS());
    }
    section("Repeat and compare");
    int seed = int(rules_.seed);
    ui::SetNextItemWidth(120);
    if (ui::InputInt("seed", &seed)) {
        rules_.seed = std::uint64_t(std::max(seed, 0));
        ask({.what = Order::Rules, .rules = rules_});
    }
    ui::SameLine();
    if (ui::Button("New seed")) {
        rules_.seed = rules_.seed * 6364136223846793005ull % 9973 + 1;
        ask({.what = Order::Rules, .rules = rules_});
        ask({.what = Order::Reset});
    }
    if (ui::Button("Keep as A, grow B")) {
        ask({.what = Order::Keep, .text = "seed " + std::to_string(growth.rules().seed)});
        ask({.what = Order::Reset});
    }
    ui::SetItemTooltip("The line so far stays as an amber one; the next grows from the same place");
    if (live_->reference) {
        ui::SameLine();
        if (ui::Button("Forget A")) {
            ask({.what = Order::Forget});
        }
        const auto& a = live_->reference->points;
        line("A", "%s, %.2f m", live_->reference->label.c_str(), a.empty() ? 0. : double(a.back().alongM));
    }
    section("Show");
    ui::Checkbox("line and tip", &layers.trail);
    ui::SameLine();
    ui::Checkbox("goal", &layers.goal);
    ui::SameLine();
    ui::Checkbox("A", &layers.reference);
    ui::Checkbox("candidates", &layers.candidates);
    ui::SetItemTooltip("White: taken.  Green: tried, leads on.  Red: tried, does not.  Grey: not tried.");
    ui::SameLine();
    ui::Checkbox("planned way", &layers.plan);
    ui::SetItemTooltip(
        "Turquoise: the whole way, straight from gate to gate.\nYellow: what it heads for now.\n"
        "Pink: from one room into the next.");
    ui::SameLine();
    ui::Checkbox("normal", &layers.normals);
    ui::Checkbox("borders", &layers.portals);
    ui::SetItemTooltip("Turquoise: leads on.  Red: closed.  Pale: glass.");
    ui::SameLine();
    ui::Checkbox("joints", &layers.joints);
    ui::SameLine();
    ui::Checkbox("surfaces", &layers.surfaces);
    ui::SameLine();
    ui::Checkbox("platforms", &layers.platforms);
    ui::SetItemTooltip("Violet: their surfaces.  White: their joints to walls, floors and the front.  "
                       "Red: closed.");
    ui::Checkbox("through walls", &layers.through);
    if (layers.platforms) {
        const auto& all = lines_.platforms();
        line("Platforms", "%zu surfaces, %zu joints, %.2f m closed", all.surfaces, all.joints, all.closedM);
    }
}

void RhizomeConsole::rulesTab() {
    bool changed = false;
    if (!presets_.all.empty()) {
        ui::SetNextItemWidth(-1);
        const auto& shown = presets_.all[std::size_t(preset_)];
        if (ui::BeginCombo("##preset", (shown.id + "  " + shown.name).c_str())) {
            for (int k = 0; k < int(presets_.all.size()); ++k) {
                const auto& preset = presets_.all[std::size_t(k)];
                if (ui::Selectable((preset.id + "  " + preset.name).c_str(), k == preset_)) {
                    preset_ = k;
                    const auto seed = rules_.seed;
                    const auto before = rules_;
                    rules_ = preset.rules;
                    rules_.seed = seed;
                    if (locked_[0]) {
                        rules_.rateH = before.rateH;
                    }
                    if (locked_[1]) {
                        rules_.candidates = before.candidates;
                    }
                    changed = true;
                }
            }
            ui::EndCombo();
        }
        ui::BeginDisabled(!live_ || !live_->origin());
        if (ui::Button("Plant again")) {
            ask({.what = Order::Reset});
        }
        ui::SetItemTooltip(
            "From the same place with these rules. Without it they hold from where the tip is now.");
        ui::SameLine();
        if (ui::Button("Keep as A, plant again")) {
            ask({.what = Order::Keep, .text = shown.name});
            ask({.what = Order::Reset});
        }
        ui::EndDisabled();
    }
    const auto slider = [&](const char* label, double& value, float low, float high, const char* format,
                            ImGuiSliderFlags flags = 0) {
        float v = float(value);
        ui::SetNextItemWidth(-130);
        if (ui::SliderFloat(label, &v, low, high, format, flags | ImGuiSliderFlags_AlwaysClamp)) {
            value = v;
            changed = true;
        }
    };
    section("Speed");
    slider("rate, H/s", rules_.rateH, .02f, 5, "%.2f", ImGuiSliderFlags_Logarithmic);
    double hertz = 1 / rules_.tickS;
    slider("ticks, 1/s", hertz, 1, 60, "%.0f");
    rules_.tickS = 1 / hertz;
    ui::Checkbox("a preset leaves the rate", &locked_[0]);
    section("What pulls");
    slider("ahead", rules_.ahead, 0, 1, "%.2f");
    slider("structure", rules_.structure, 0, 1, "%.2f");
    slider("  its axis", rules_.axis, 0, 1, "%.2f");
    slider("  its edges", rules_.edge, 0, 1, "%.2f");
    slider("climb", rules_.climb, 0, 1, "%.2f");
    slider("goal", rules_.goal, 0, 1, "%.2f");
    slider("wander", rules_.organic, 0, 1, "%.2f");
    slider("fewer visits", rules_.fewerVisits, 0, .5f, "%.2f");
    changed |= ui::Checkbox("only corners it stands in", &rules_.innerOnly);
    section("Round ribs");
    slider("wrap", rules_.wrap, 0, 1, "%.2f");
    slider("one turn in, H", rules_.spiralH, .1f, 3, "%.2f");
    bool left = rules_.hand < 0;
    if (ui::Checkbox("left-handed", &left)) {
        rules_.hand = left ? -1 : 1;
        changed = true;
    }
    section("Direction");
    slider("turn, deg/H", rules_.turnDegPerH, 30, 1200, "%.0f");
    slider("decide every, H", rules_.decideH, .01f, .2f, "%.3f");
    ui::SetNextItemWidth(-130);
    if (ui::SliderInt("candidates", &rules_.candidates, 3, rz::mostCandidates)) {
        rules_.candidates |= 1;
        changed = true;
    }
    ui::Checkbox("a preset leaves the candidates", &locked_[1]);
    slider("wide turns, deg", rules_.wideTurnDeg, 0, 90, "%.0f");
    slider("  over, H", rules_.wideH, .2f, 5, "%.2f");
    slider("fine turns, deg", rules_.fineTurnDeg, 0, 45, "%.0f");
    slider("  over, H##fine", rules_.fineH, .05f, 2, "%.2f");
    if (changed) {
        ask({.what = Order::Rules, .rules = rules_});
    }
}

void RhizomeConsole::inspectorTab() {
    if (!live_ || live_->growth().state() == rz::GrowthState::Empty) {
        ui::TextDisabled("Nothing is planted.");
        return;
    }
    const auto& scene = live_->scene();
    const auto& growth = live_->growth();
    const auto& tip = growth.tip();
    if (!scene.surfaces.valid(tip.instance)) {
        ui::TextColored(amber, "What it stands on is gone.");
        return;
    }
    const auto& shape = scene.surfaces.shape(tip.instance);
    const auto& patch = shape.patches[tip.patch];
    const auto here = evaluate(scene.surfaces, tip);
    constexpr const char* kinds[] = {"plane", "sweep", "mesh"};
    line("On", "%s", scene.describe(tip.instance, tip.patch).c_str());
    line("Patch", "%u, %s  key %016llx", tip.patch, kinds[int(patch.kind)], (unsigned long long)patch.key);
    if (patch.kind == rz::PatchKind::Mesh) {
        line("Triangle", "%u   %.3f %.3f", tip.cursor, tip.uv.x, tip.uv.y);
    } else {
        line("uv", "%.4f  %.4f", tip.uv.x, tip.uv.y);
    }
    line("At", "%.3f  %.3f  %.3f m", here.at.x, here.at.y, here.at.z);
    line("Normal", "%.2f  %.2f  %.2f", here.normal.x, here.normal.y, here.normal.z);
    line("Tangent", "%.2f  %.2f  %.2f", growth.tangent().x, growth.tangent().y, growth.tangent().z);
    line("Instance", "%u of generation %u", tip.instance.index, tip.instance.generation);
    line("Topology", "%llu, revision %llu", (unsigned long long)scene.surfaces.topology(),
         (unsigned long long)scene.surfaces.revision());
    line("Line", "%zu points in %zu pages", growth.trail().points().size(), growth.trail().pages().size());
    const auto passages = growth.passages();
    if (!passages.empty()) {
        std::string way;
        for (const auto& passage : passages.last(std::min<std::size_t>(passages.size(), 5))) {
            way += way.empty() ? "" : " > ";
            way += nameOf(scene.surfaces.valid(passage.instance)
                              ? scene.surfaces.shape(passage.instance).patches[passage.to].role
                              : rz::Role::Panel);
        }
        line("Lately over", "%s", way.c_str());
    }
    if (growth.hasGoal()) {
        const auto way = rhizome::plannedWay(*live_);
        section("Way to the goal");
        line("Start room", "%s", way.startRoom.c_str());
        line("Goal room", "%s", way.goalRoom.c_str());
        line("Now in", "%s", way.room.c_str());
        if (way.stops.empty()) {
            line("Way", "%s", "none");
        } else {
            std::string through = way.room;
            for (const auto& crossing : way.crossings) {
                through += " > " + crossing.to;
            }
            line("Way", "%s", through.c_str());
            line("Length", "%.2f m over %zu gates", std::max(0., growth.decision().distanceM),
                 way.stops.size() - 2);
            const auto& next = way.next();
            const auto off = scene.roomAt(next.instance, next.at);
            if (next.gate == rz::none) {
                line("Heads for", "%s", way.stops.size() == 2 ? "the goal itself" : "where two things touch");
            } else {
                const auto& gate = scene.surfaces.shape(next.instance).gates[next.gate];
                const auto portal = gate.portal == rz::none ? std::string("round a corner")
                                                            : "portal " + std::to_string(gate.portal);
                line("Heads for", "gate %u, %s, in %s", next.gate, portal.c_str(),
                     off.empty() ? "no room" : off.c_str());
            }
        }
    }
    if (const auto reason = rhizome::whyNot(*live_); !reason.empty()) {
        ui::PushStyleColor(ImGuiCol_Text, amber);
        ui::TextWrapped("%s", reason.c_str());
        ui::PopStyleColor();
    }
    const auto& d = growth.decision();
    section("Last decision");
    line("Number", "%llu at %.2f m", (unsigned long long)d.number, d.alongM);
    line("Taken", "%s, %.1f deg", text(nameOf(d.choice)).c_str(), d.turnRad * 57.2958);
    if (d.gate != rz::none) {
        const auto portal = shape.gates.size() > d.gate ? shape.gates[d.gate].portal : rz::none;
        if (portal == rz::none) {
            line("Aims at", "gate %u, round a corner", d.gate);
        } else {
            line("Aims at", "gate %u of portal %u", d.gate, portal);
        }
    }
    if (ui::BeginTable("candidates", 12,
                       ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_ScrollX |
                           ImGuiTableFlags_BordersInnerV,
                       {0, ui::GetTextLineHeightWithSpacing() * float(d.count + 3)})) {
        for (const char* title : {"deg", "score", "ahead", "axis", "edge", "climb", "wrap", "goal", "wander",
                                  "again", "trial", "length"}) {
            ui::TableSetupColumn(title);
        }
        ui::TableHeadersRow();
        const auto cell = [](const char* format, auto v) {
            ui::TableNextColumn();
            ui::Text(format, v);
        };
        ui::TableNextRow();
        cell("%s", "weight");
        cell("%s", "");
        for (const float w : d.weight) {
            cell("%.2f", double(w));
        }
        for (int k = 0; k < d.count; ++k) {
            const auto& c = d.candidates[std::size_t(k)];
            ui::TableNextRow();
            if (k == d.chosen) {
                ui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, IM_COL32(30, 110, 90, 160));
            }
            cell("%.1f", c.turnRad * 57.2958);
            cell("%.3f", c.score);
            for (const float f : c.factor) {
                cell("%.2f", double(f));
            }
            cell("%.2f", double(-c.again));
            // Told apart: turned down by a trial, and never tried.
            cell("%s", !c.tried                         ? "not tried"
                       : c.end == rz::TraceEnd::Success ? "leads on"
                                                        : text(nameOf(c.closed)).c_str());
            cell("%.3f", double(c.lengthM));
        }
        ui::EndTable();
    }
}

void RhizomeConsole::costTab() {
    if (!live_) {
        ui::TextDisabled("Off: it costs nothing.");
        return;
    }
    const auto& cost = live_->growth().cost();
    const auto t = live_->times.summary();
    section("A tick, of the last few hundred");
    line("Median", "%.1f us", t.median);
    line("95 of 100", "%.1f us", t.p95);
    line("99 of 100", "%.1f us", t.p99);
    line("Most", "%.1f us", t.most);
    section("So far");
    line("Ticks", "%llu", (unsigned long long)cost.ticks);
    line("Moves", "%llu", (unsigned long long)cost.moves);
    line("Decisions", "%llu", (unsigned long long)cost.decisions);
    line("Candidates", "%llu ranked, %llu tried", (unsigned long long)cost.ranked,
         (unsigned long long)cost.tried);
    line("Borders", "%llu", (unsigned long long)cost.passages);
    line("Searches", "%llu", (unsigned long long)cost.searches);
    line("Late ticks", "%llu, %.3f m owed", (unsigned long long)cost.unpaid, live_->growth().owedM());
    section("Memory");
    line("Surfaces", "%.0f KB of %zu buildings", double(live_->scene().bytes()) / 1024,
         live_->scene().things.size());
    line("Line", "%.0f KB", double(live_->growth().trail().capacity() * sizeof(rz::TrailPoint)) / 1024);
    section("Picture");
    line("Spans", "%zu", lines_.spans().size());
    line("Gathering", "%.3f ms", gatherMs);
}

void RhizomeConsole::panel() {
    if (!message_.empty()) {
        ui::TextWrapped("%s", message_.c_str());
    }
    if (ui::BeginTabBar("rhizome")) {
        struct Tab {
            const char* title;
            void (RhizomeConsole::*show)();
        };
        constexpr std::array tabs{
            Tab{"Experiment", &RhizomeConsole::experimentTab}, Tab{"Behaviour", &RhizomeConsole::rulesTab},
            Tab{"Inspector", &RhizomeConsole::inspectorTab}, Tab{"Cost", &RhizomeConsole::costTab},
            Tab{"Tests", &RhizomeConsole::testsTab}};
        const int asked = std::exchange(tab_, -1);
        for (int k = 0; k < int(tabs.size()); ++k) {
            const auto& tab = tabs[std::size_t(k)];
            if (ui::BeginTabItem(tab.title, nullptr, k == asked ? ImGuiTabItemFlags_SetSelected : 0)) {
                (this->*tab.show)();
                ui::EndTabItem();
            }
        }
        ui::EndTabBar();
    }
}

void RhizomeConsole::overlay(const Scene& scene) {
    if (!live_ || (tool == Tool::None && !dragged_)) {
        return;
    }
    auto* list = ui::GetBackgroundDrawList();
    const auto& view = scene.viewport;
    const auto project = [&](rz::Instance instance, rz::Vec3 at) {
        const auto drawn = live_->scene().drawn(live_->scene().surfaces.placement(instance).toLevel(at));
        const auto p = scene.camera.project({drawn.x, drawn.y}, view);
        return ImVec2{float(p.x * view.windowWidth / view.pixelWidth),
                      float(p.y * view.windowHeight / view.pixelHeight)};
    };
    const auto colour = IM_COL32(110, 255, 130, 255);
    if (dragged_) {
        const auto a = project(dragged_->at.instance, dragged_->from),
                   b = project(dragged_->at.instance, dragged_->to);
        list->AddLine(a, b, colour, 2.5f);
        const float dx = b.x - a.x, dy = b.y - a.y, l = std::hypot(dx, dy);
        if (l > 12) {
            const ImVec2 d{dx / l, dy / l};
            list->AddTriangleFilled(b, {b.x - 11 * d.x + 5 * d.y, b.y - 11 * d.y - 5 * d.x},
                                    {b.x - 11 * d.x - 5 * d.y, b.y - 11 * d.y + 5 * d.x}, colour);
        }
        list->AddCircleFilled(a, 4, IM_COL32_WHITE);
        return;
    }
    const auto mouse = ui::GetMousePos();
    const char* what = tool == Tool::Goal   ? "Set the goal"
                       : tool == Tool::Turn ? "Drag from the tip"
                                            : "Plant: press and drag";
    std::string label = what;
    if (hovered_.hit) {
        const auto& surfaces = live_->scene().surfaces;
        const auto here = evaluate(surfaces, hovered_.ref);
        const auto a = project(hovered_.ref.instance, here.at),
                   b = project(hovered_.ref.instance, here.at + here.normal * .25);
        list->AddCircle(a, 6, colour, 20, 2);
        list->AddLine(a, b, IM_COL32(120, 170, 255, 255), 2);
        label += "\n" + live_->scene().describe(hovered_.ref.instance, hovered_.ref.patch);
    } else {
        label += hovered_.glass ? "\nglass" : "\nno surface";
    }
    list->AddText({mouse.x + 18, mouse.y}, IM_COL32_WHITE, label.c_str());
}
} // namespace atlas
