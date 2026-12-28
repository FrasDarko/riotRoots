#include "atlas/rhizome/plannedWay.hpp"
#include "atlas/rhizomeConsole.hpp"
#include "atlas/runtime.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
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
/// The colours of a layer from 0 to 1.
void ramp(const char* what, std::size_t steps, const std::array<float, 4>& (*colourOf)(double)) {
    ui::TextDisabled("%s  0", what);
    const float side = ui::GetTextLineHeight();
    for (std::size_t k = 0; k < steps; ++k) {
        ui::SameLine(0, k == 0 ? 6.f : 0.f);
        const auto at = ui::GetCursorScreenPos();
        const auto& c = colourOf((double(k) + .5) / double(steps));
        ui::GetWindowDrawList()->AddRectFilled(at, {at.x + 1.5f * side, at.y + side},
                                               ui::ColorConvertFloat4ToU32({c[0], c[1], c[2], 1}));
        ui::Dummy({1.5f * side, side});
    }
    ui::SameLine(0, 6);
    ui::TextDisabled("1");
}
} // namespace

void RhizomeConsole::experimentTab() {
    if (!live_) {
        ui::TextWrapped("Grows a plant over the surfaces of this level's buildings. Nothing of the game "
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
        if (ui::Button("Branching demonstration")) {
            ask({.what = Order::Enable});
            ask({.what = Order::Follow, .text = "rhizome/recipes/greenhouse-branching.json"});
        }
        ui::SameLine();
        if (ui::Button("The same with preferences")) {
            ask({.what = Order::Enable});
            ask({.what = Order::Follow, .text = "rhizome/recipes/greenhouse-visible-walls.json"});
        }
        ui::SetItemTooltip("Wall affinity 80 %%, saturation 60 %%");
        ui::EndDisabled();
        return;
    }
    const auto& growth = live_->growth();
    const auto& plant = live_->plant();
    const auto state = growth.state();
    const bool sides = plant.branching().on || plant.size() > 1;
    if (sides) {
        const auto whole = plant.size() == 0     ? rz::GrowthState::Empty
                           : plant.paused()      ? rz::GrowthState::Paused
                           : plant.growing() > 0 ? rz::GrowthState::Growing
                                                 : state;
        ui::TextColored(colourOf(whole), "Plant %s", text(nameOf(whole)).c_str());
        ui::SameLine();
        ui::Text("  main stem");
        ui::SameLine();
    }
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
    if (sides) {
        const auto& count = plant.count();
        line("Active tips", "%d of %d", plant.growing(), plant.branching().mostTips);
        line("Branches", "%zu, %zu points in all lines", plant.size() > 0 ? plant.size() - 1 : 0,
             plant.points());
        line("Skipped", "%llu too many tips, %llu no surface", (unsigned long long)count.tooMany,
             (unsigned long long)count.noWay);
        ui::SetItemTooltip("Chances to branch that came to nothing:\nfor want of a free tip, or because no "
                           "surface led on to either side.");
        if (count.noRoom > 0) {
            ui::TextColored(amber, "No room for more branches: %llu refused",
                            (unsigned long long)count.noRoom);
        }
        line("Tick", "%.0f us, 95 of 100 within %.0f us", live_->times.summary().median,
             live_->times.summary().p95);
    }
    line(sides ? "Main stem" : "Grown", "%.2f m   %.2f H", growth.lengthM(),
         growth.lengthM() / growth.rules().heightM);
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
    if (plant.growing() > 0 && !plant.paused()) {
        if (ui::Button("Pause")) {
            ask({.what = Order::Pause});
        }
    } else if (ui::Button("Grow")) {
        ask({.what = plant.paused() ? Order::Run : Order::Reset});
    }
    ui::SameLine();
    if (ui::Button("Step")) {
        ask({.what = Order::Pause});
        ask({.what = Order::Step});
    }
    ui::SetItemTooltip("One tick for the whole plant");
    ui::SameLine();
    if (ui::Button("To next decision")) {
        ask({.what = Order::Pause});
        ask({.what = Order::Decision});
    }
    ui::SetItemTooltip("Of the branch selected in the Inspector");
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
    ui::SetItemTooltip("The lines so far stay as amber ones; the next grow from the same place");
    if (live_->reference) {
        ui::SameLine();
        if (ui::Button("Forget A")) {
            ask({.what = Order::Forget});
        }
        const auto& a = *live_->reference;
        line("A", "%s, %.2f m", a.label.c_str(), a.lengthM);
        if (a.branches > 0) {
            const auto& b = a.branching;
            line("  branches", "%zu, to depth %d", a.branches, b.depth);
            ui::SetItemTooltip(
                "Spacing %.2f H, probability %.0f %%, angle %.0f deg\nlength %.2f H, speed %.0f %%, "
                "at most %d tips",
                b.spacingH, 100 * b.probability, b.angleDeg, b.lengthH, 100 * b.speed, b.mostTips);
        }
        comparison();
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
    ui::Checkbox("Wall affinity", &layers.affinity);
    ui::SetItemTooltip(
        "Every surface by how well it shows, as the plant counts it.\nGrey: out of its reach.  Red: "
        "a border that leads nowhere.");
    ui::SameLine();
    ui::Checkbox("Saturation", &layers.saturation);
    ui::SetItemTooltip("The lines by how full the cells are that they lie in; with Wall affinity as dots, "
                       "where they are\nmore than nearly empty. "
                       "0: once across at most.  1: four times or more.");
    if (layers.affinity) {
        ramp("affinity", RhizomeLines::worths, RhizomeLines::colourOfWorth);
    }
    if (layers.saturation) {
        ramp("saturation", RhizomeLines::fills, RhizomeLines::colourOfFullness);
    }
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
    preferencesGroup();
    branchingGroup();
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

void RhizomeConsole::preferencesGroup() {
    if (!ui::CollapsingHeader("Surface preferences", ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }
    const auto before = preferences_;
    const auto slider = [&](const char* label, double& value, const char* what) {
        float v = float(value * 100);
        ui::SetNextItemWidth(-170);
        if (ui::SliderFloat(label, &v, 0, 100, "%.0f %%", ImGuiSliderFlags_AlwaysClamp)) {
            value = v / 100;
        }
        ui::SetItemTooltip("%s", what);
    };
    slider(
        "Visible Wall Affinity", preferences_.wallAffinity,
        "How much it prefers what one sees: rear walls and parapets, then frames, ribs and the coves beside "
        "them.\nIt closes nothing: with a goal behind a roof it goes over the roof.");
    slider(
        "Surface Saturation", preferences_.saturation,
        "How much it avoids where the plant already lies, in cells of .2 H.\nOnce across a cell is no crowd; "
        "neither is winding round a rib.");
    if (!(preferences_ == before)) {
        ask({.what = Order::Preferences, .preferences = preferences_});
    }
    ui::TextDisabled("For all tips, from their next choices on. Presets leave them.");
    if (live_ && live_->plant().size() > 0 && live_->plant().growing() == 0) {
        const auto& stem = live_->growth();
        ui::PushStyleColor(ImGuiCol_Text, amber);
        ui::TextWrapped("Nothing grows any more: %s%s%s.%s", text(nameOf(stem.state())).c_str(),
                        stem.cause() != rz::Cause::None ? ", " : "",
                        stem.cause() != rz::Cause::None ? text(nameOf(stem.cause())).c_str() : "",
                        stem.state() == rz::GrowthState::CapacityReached
                            ? " All room for its lines is used up, so a change shows only in a new plant."
                            : " A change shows once it grows again.");
        ui::PopStyleColor();
        if (ui::Button("Reset to compare")) {
            ask({.what = Order::Keep, .text = "before"});
            ask({.what = Order::Reset});
        }
        ui::SetItemTooltip(
            "What has grown stays as A; the next grows from the same place with these settings and "
            "pauses at its length");
    }
}

void RhizomeConsole::comparison() {
    const auto& a = live_->reference->cover;
    if (a.lengthM <= 0) {
        return; // a line of a test
    }
    const auto& plant = live_->plant();
    const double nowM = rhizome::lengthOf(plant);
    // Reads every point: again only once it has grown by a twentieth, or stands.
    if (measured_.planting != plant.planting() || nowM > measured_.untilM * 1.05 + .5 ||
        (nowM != measured_.untilM && (plant.growing() == 0 || plant.paused()))) {
        measured_ = {rhizome::coverOf(plant, live_->scene().surfaces), plant.planting(), nowM};
    }
    const auto& b = measured_.cover;
    if (bool on = match_; ui::Checkbox("B pauses at the length of A", &on)) {
        ask({.what = Order::Match, .value = on ? 1. : 0.});
    }
    ui::SetItemTooltip("Plants are to be compared at one length: a longer one always covers itself more");
    if (plant.paused() && nowM >= a.lengthM) {
        ui::TextColored(mint, "B is as long as A. Grow lets it go on.");
    }
    if (!ui::BeginTable("compared", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV)) {
        return;
    }
    ui::TableSetupColumn("");
    ui::TableSetupColumn("A");
    ui::TableSetupColumn("B, now");
    ui::TableHeadersRow();
    const auto row = [](const char* what, const char* format, double x, double y) {
        ui::TableNextRow();
        ui::TableNextColumn();
        ui::TextDisabled("%s", what);
        for (const double v : {x, y}) {
            ui::TableNextColumn();
            ui::Text(format, v);
        }
    };
    const auto& was = live_->reference->preferences;
    const auto& is = plant.preferences();
    const double h = plant.rules().heightM;
    row("wall affinity", "%.0f %%", 100 * was.wallAffinity, 100 * is.wallAffinity);
    row("saturation", "%.0f %%", 100 * was.saturation, 100 * is.saturation);
    row("all branches", "%.1f H", a.lengthM / h, b.lengthM / h);
    row("on rear walls", "%.0f %%", 100 * a.share(rz::Exposure::RearWall),
        100 * b.share(rz::Exposure::RearWall));
    row("on frames", "%.0f %%", 100 * a.share(rz::Exposure::Frame), 100 * b.share(rz::Exposure::Frame));
    row("on ribs", "%.0f %%", 100 * a.share(rz::Exposure::Rib), 100 * b.share(rz::Exposure::Rib));
    row("in the coves beside", "%.0f %%", 100 * a.share(rz::Exposure::Cove),
        100 * b.share(rz::Exposure::Cove));
    const auto rest = [](const rhizome::Cover& of) {
        return 100 * (1 - of.share(rz::Exposure::RearWall) - of.share(rz::Exposure::Frame) -
                      of.share(rz::Exposure::Rib) - of.share(rz::Exposure::Cove));
    };
    row("elsewhere", "%.0f %%", rest(a), rest(b));
    row("over itself", "%.0f %%", 100 * a.again(), 100 * b.again());
    ui::EndTable();
}

void RhizomeConsole::branchingGroup() {
    if (!ui::CollapsingHeader("Branching", ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }
    auto& b = branching_;
    const auto before = b;
    ui::Checkbox("Enable Branching", &b.on);
    ui::SetItemTooltip("Off, side branches stop where they are and go on when it is on again.\n"
                       "Reset for a plant without any.");
    const auto slider = [&](const char* label, double& value, float low, float high, const char* format,
                            double unit, const char* what) {
        float v = float(value * unit);
        ui::SetNextItemWidth(-170);
        if (ui::SliderFloat(label, &v, low, high, format, ImGuiSliderFlags_AlwaysClamp)) {
            value = v / unit;
        }
        ui::SetItemTooltip("%s", what);
    };
    const auto whole = [&](const char* label, int& value, int low, int high, const char* what) {
        ui::SetNextItemWidth(-170);
        ui::SliderInt(label, &value, low, high, "%d", ImGuiSliderFlags_AlwaysClamp);
        ui::SetItemTooltip("%s", what);
    };
    const auto lengths = [&](double heights) { // both units, as elsewhere
        char both[48];
        std::snprintf(both, sizeof both, "%%.2f H  (%.2f m)", heights * rules_.heightM);
        return std::string(both);
    };
    slider(
        "Branch Spacing", b.spacingH, .1f, 3, lengths(b.spacingH).c_str(), 1,
        "From one chance to branch to the next, along each branch.\nA change counts from where every tip is "
        "now.");
    slider("Branch Probability", b.probability, 0, 100, "%.0f %%", 100, "That a chance is taken");
    slider("Branch Angle", b.angleDeg, 10, 85, "%.0f deg", 1,
           "Between a branch and its parent, along the surface");
    slider("Branch Length", b.lengthH, .25f, 8, lengths(b.lengthH).c_str(), 1,
           "The most every side branch grows.\nLonger ones end where they are.");
    slider("Branch Speed", b.speed, 10, 150, "%.0f %%", 100,
           "Of every side branch, whatever its order, by the speed of the main stem");
    whole("Branch Depth", b.depth, 0, rz::Branching::deepest,
          "The highest order. The main stem is of order 0.\nWhat is deeper ends where it is.");
    whole("Max Active Tips", b.mostTips, 1, rz::Branching::mostActiveTips,
          "So many grow at once, the main stem included.\nThe main stem goes first, then the older ones; the "
          "rest wait.");
    for (int depth = 0; depth <= rz::Branching::deepest; ++depth) {
        const auto& c = RhizomeLines::colourOf(depth);
        if (depth > 0) {
            ui::SameLine();
        }
        ui::TextColored({c[0], c[1], c[2], depth <= b.depth ? 1.f : .35f}, "order %d", depth);
    }
    if (!(b == before)) {
        ask({.what = Order::Branching, .branching = b});
    }
}

void RhizomeConsole::branchFacts() {
    const auto& plant = live_->plant();
    const auto id = live_->selected();
    const auto branch = plant.branch(id);
    const auto choose = [&](rz::BranchId other) { ask({.what = Order::Select, .branch = other}); };
    ui::BeginDisabled(id == 0);
    if (ui::ArrowButton("before", ImGuiDir_Left)) {
        choose(id - 1);
    }
    ui::EndDisabled();
    ui::SameLine();
    ui::BeginDisabled(id + 1 >= plant.size());
    if (ui::ArrowButton("after", ImGuiDir_Right)) {
        choose(id + 1);
    }
    ui::EndDisabled();
    ui::SameLine();
    const auto& c = RhizomeLines::colourOf(branch.depth);
    ui::TextColored({c[0], c[1], c[2], 1}, id == rz::mainStem ? "Main stem" : "Branch %u", id);
    ui::SameLine(ui::GetContentRegionMax().x - 190);
    if (ui::SmallButton("Main stem")) {
        choose(rz::mainStem);
    }
    ui::SameLine();
    if (ui::SmallButton(tool == Tool::Select ? "Press on one..." : "Pick a branch")) {
        tool = tool == Tool::Select ? Tool::None : Tool::Select;
    }
    line("ID", "%u of %zu", id, plant.size());
    if (branch.parent == rz::none) {
        line("Parent", "%s", "none");
    } else {
        line("Parent", "%u, at %.2f m of it", branch.parent, branch.onParentM);
    }
    const double h = plant.rules().heightM;
    line("Order", "%d", branch.depth);
    line("Length", "%.2f m   %.2f H", branch.lengthM, branch.lengthM / h);
    const double next = plant.untilChanceM(id);
    if (next >= 0) {
        line("Next chance", "in %.2f m   %.2f H", next, next / h);
    } else {
        line("Next chance", "%s", "none");
    }
    const bool stopped = branch.cause != rz::Cause::None;
    line("State", "%s%s%s",
         branch.done   ? "done"
         : branch.held ? "held"
                       : text(nameOf(branch.state)).c_str(),
         stopped ? ": " : "", stopped ? text(nameOf(branch.cause)).c_str() : "");
    if (branch.held) {
        ui::SetItemTooltip("%s", plant.branching().on ? "Too many tips grow; older ones go first"
                                                      : "Branching is off");
    }
    if (stopped && branch.closed != rz::Closed::Open) {
        line("Ran into", "%s", text(nameOf(branch.closed)).c_str());
    }
    if (id != rz::mainStem) {
        line("Goal", "%s", "none: free growth");
    }
    if (const auto& missed = plant.missed(); missed.why != rz::Refusal::None) {
        line("Last refused", "%s, on %u at %.2f m", text(nameOf(missed.why)).c_str(), missed.on,
             missed.alongM);
        if (missed.closed != rz::Closed::Open) {
            ui::SetItemTooltip("%s", text(nameOf(missed.closed)).c_str());
        }
    }
    ui::Separator();
}

void RhizomeConsole::inspectorTab() {
    if (!live_ || live_->plant().size() == 0) {
        ui::TextDisabled("Nothing is planted.");
        return;
    }
    const auto& scene = live_->scene();
    branchFacts();
    const auto* selected = live_->plant().tip(live_->selected());
    if (!selected) {
        return; // its tip went to another branch; nothing chooses here any more
    }
    const auto& growth = *selected;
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
    if (const auto reason = &growth == &live_->growth() ? rhizome::whyNot(*live_) : std::string();
        !reason.empty()) {
        ui::PushStyleColor(ImGuiCol_Text, amber);
        ui::TextWrapped("%s", reason.c_str());
        ui::PopStyleColor();
    }
    preferenceFacts(growth);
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
    const bool prefers = growth.preferences().any();
    if (ui::BeginTable("candidates", prefers ? 17 : 12,
                       ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_ScrollX |
                           ImGuiTableFlags_BordersInnerV,
                       {0, ui::GetTextLineHeightWithSpacing() * float(d.count + 3)})) {
        ui::TableSetupColumn("deg");
        ui::TableSetupColumn("score");
        if (prefers) { // what the score is made of: the rest, how well it shows there, how full it is there
            for (const char* title : {"base", "shows", "by wall", "full", "by room"}) {
                ui::TableSetupColumn(title);
            }
        }
        for (const char* title :
             {"ahead", "axis", "edge", "climb", "wrap", "goal", "wander", "again", "trial", "length"}) {
            ui::TableSetupColumn(title);
        }
        ui::TableHeadersRow();
        const auto cell = [](const char* format, auto v) {
            ui::TableNextColumn();
            ui::Text(format, v);
        };
        ui::TableNextRow();
        cell("%s", "weight");
        for (int k = 0; k < (prefers ? 6 : 1); ++k) {
            cell("%s", "");
        }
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
            if (prefers) {
                cell("%.3f", c.base());
                cell("%.2f", double(c.worth));
                cell("%+.3f", c.byWorth);
                cell("%.2f", double(c.full));
                cell("%+.3f", c.byRoom);
            }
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

void RhizomeConsole::preferenceFacts(const rz::Growth& tip) {
    const auto& surfaces = live_->scene().surfaces;
    const auto& plant = live_->plant();
    const auto& at = tip.tip();
    const auto here = evaluate(surfaces, at);
    const auto shows = plant.habitat().appeal.at(surfaces, at, here);
    const auto& d = tip.decision();
    const auto& set = tip.preferences();
    section("Preferences");
    line("Surface", "%s, shows %.2f", text(nameOf(shows.what)).c_str(), shows.worth);
    ui::SetItemTooltip("1: a rear wall behind the heroine.  At most .2: what can not be seen.");
    if (plant.counting()) {
        const auto region = surfaces.shape(at.instance).patches[at.patch].region;
        const auto& cells = plant.habitat().cells;
        const double lengthM = cells.lengthAt(at.instance, region, here.at, here.normal);
        line("Its cell", "%.2f full, %.2f m of line in it", cells.fullnessOf(lengthM), lengthM);
    } else {
        line("Its cell", "%s", "not counted: saturation is 0");
    }
    if (!set.any()) {
        line("They count", "%s", "both are 0");
        return;
    }
    line("They count", "wall %.0f %%, room %.0f %%", 100 * d.affinity, 100 * d.room);
    ui::SetItemTooltip("Of 100 %%. Less than was set close to a goal, and while it seeks a way out.");
    if (d.number == 0 || d.count == 0) {
        return;
    }
    if (d.exit != rz::none) {
        line("Drawn to", "gate %u: what shows better lies there", d.exit);
    }
    // How far apart its ways are, by either.
    double low = 1e30, high = -1e30, least = 1e30, most = -1e30;
    for (const auto& c : std::span(d.candidates).first(std::size_t(d.count))) {
        const double by = c.byWorth + c.byRoom;
        low = std::min(low, by), high = std::max(high, by);
        least = std::min(least, c.base()), most = std::max(most, c.base());
    }
    line("Ways differ by", "%.3f for them, %.3f for all else", high - low, most - least);
    if (high - low < .005) {
        ui::PushStyleColor(ImGuiCol_Text, amber);
        ui::TextWrapped(
            "All ways lead over what shows as well and is as full: the preferences changed nothing here.");
        ui::PopStyleColor();
    }
}

void RhizomeConsole::costTab() {
    if (!live_) {
        ui::TextDisabled("Off: it costs nothing.");
        return;
    }
    const auto cost = live_->plant().cost();
    const auto t = live_->times.summary();
    section("A tick of the whole plant, of the last few hundred");
    line("Median", "%.1f us", t.median);
    line("95 of 100", "%.1f us", t.p95);
    line("99 of 100", "%.1f us", t.p99);
    line("Most", "%.1f us", t.most);
    section("So far");
    line("Ticks", "%llu, %llu turns of its tips", (unsigned long long)live_->plant().count().ticks,
         (unsigned long long)cost.ticks);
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
    line("Lines", "%.0f KB", double(live_->plant().bytes()) / 1024);
    const auto& habitat = live_->plant().habitat();
    line("What shows", "%.1f KB beside the gates", double(habitat.appeal.bytes()) / 1024);
    if (const auto& cells = habitat.cells; live_->plant().counting()) {
        line("Cells", "%zu of %zu in use, %.0f KB in all", cells.used(), rz::Occupancy::most,
             double(cells.bytes()) / 1024);
        ui::SetItemTooltip("The table with its keys and its empty places. It never grows.");
        if (cells.overflowed()) {
            ui::TextColored(amber, "The table of cells is full: new places count as empty");
        } else {
            line("Overflow", "%s", "none");
        }
    } else {
        line("Cells", "not counted: saturation is 0%s", cells.reserved() ? ", the table is kept" : "");
    }
    section("Picture");
    line("Spans", "%zu, %zu in view", lines_.spans().size(), lineWork.shown);
    line("Draw calls", "%zu, and %zu for depth", lineWork.draws, lineWork.depthDraws);
    ui::SetItemTooltip("A span holds pieces of many branches of one order.\nThe depths of the buildings are "
                       "drawn once, however many lines there are.");
    line("Sent", "%.1f KB in the last frame, %.0f KB held", double(lineWork.sentBytes) / 1024,
         double(lineWork.heldBytes) / 1024);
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
    const char* what = tool == Tool::Goal     ? "Set the goal"
                       : tool == Tool::Select ? "Press on a branch"
                       : tool == Tool::Turn   ? "Drag from the tip"
                                              : "Plant: press and drag";
    std::string label = what;
    if (tool == Tool::Select) {
        list->AddText({mouse.x + 18, mouse.y}, IM_COL32_WHITE, label.c_str());
        return;
    }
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
