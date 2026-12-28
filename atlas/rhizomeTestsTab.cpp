#include "atlas/rhizome/catalog.hpp"
#include "atlas/rhizomeConsole.hpp"
#include <algorithm>
#include <cmath>
#include <imgui.h>
#include <map>

namespace atlas {
namespace ui = ImGui;
namespace rz = prkos::rhizome;
using rhizome::CaseKey;
using rhizome::RunResult;
using rhizome::Status;
namespace {
struct Look {
    ImVec4 colour;
    const char* sign; ///< Told apart without colour too.
};
Look lookOf(Status status) {
    switch (status) {
    case Status::Passed:
        return {{.32f, .89f, .78f, 1}, "+"};
    case Status::Failed:
        return {{1, .45f, .4f, 1}, "x"};
    case Status::Running:
        return {{.50f, .76f, 1, 1}, ">"};
    case Status::Blocked:
    case Status::Aborted:
        return {{1, .72f, .33f, 1}, "!"};
    default:
        return {{.6f, .6f, .6f, 1}, "."};
    }
}
std::string text(std::string_view s) {
    return std::string(s);
}
void stamp(Status status) {
    const auto look = lookOf(status);
    ui::TextColored(look.colour, "%s %s", look.sign, text(nameOf(status)).c_str());
}
/// The lines of a case from the front, as the game sees them, and from the side.
void picture(const RunResult& result) {
    double left = 1e30, right = -1e30, top = 1e30, bottom = -1e30, front = 1e30, back = -1e30;
    for (const auto& line : result.lines) {
        for (const auto& point : line.points) {
            left = std::min<double>(left, point.at.x), right = std::max<double>(right, point.at.x);
            top = std::min<double>(top, point.at.y), bottom = std::max<double>(bottom, point.at.y);
            front = std::min<double>(front, point.at.z), back = std::max<double>(back, point.at.z);
        }
    }
    if (right < left) {
        return;
    }
    constexpr float tall = 200, gap = 14, head = 22;
    const float wide = ui::GetContentRegionAvail().x;
    const double across = right - left + back - front, high = bottom - top;
    const double scale =
        std::min((wide - 4 * gap) / std::max(across, .3), (tall - head - gap) / std::max(high, .3));
    const auto corner = ui::GetCursorScreenPos();
    ui::Dummy({wide, tall});
    auto* list = ui::GetWindowDrawList();
    list->AddRectFilled(corner, {corner.x + wide, corner.y + tall}, IM_COL32(14, 18, 24, 255), 4);
    const float side =
        std::min(corner.x + gap + float((right - left) * scale) + 2 * gap, corner.x + wide - 34);
    list->AddText({corner.x + 5, corner.y + 3}, IM_COL32(150, 160, 170, 255), "front");
    list->AddText({side, corner.y + 3}, IM_COL32(150, 160, 170, 255), "side");
    list->PushClipRect(corner, {corner.x + wide, corner.y + tall}, true);
    constexpr ImU32 colours[] = {IM_COL32(110, 255, 130, 255), IM_COL32(255, 185, 85, 255),
                                 IM_COL32(120, 180, 255, 255)};
    for (std::size_t k = 0; k < result.lines.size(); ++k) {
        const auto& points = result.lines[k].points;
        for (const bool fromSide : {false, true}) {
            const auto place = [&](const rhizome::LinePoint& p) {
                const double x = fromSide ? p.at.z - front : p.at.x - left;
                return ImVec2{(fromSide ? side : corner.x + gap) + float(x * scale),
                              corner.y + head + float((p.at.y - top) * scale)};
            };
            for (std::size_t i = 1; i < points.size(); ++i) {
                if (!points[i - 1].gap) {
                    list->AddLine(place(points[i - 1]), place(points[i]), colours[k % 3], 1.8f);
                }
            }
            if (!points.empty()) {
                list->AddCircleFilled(place(points.front()), 3, IM_COL32_WHITE);
            }
        }
    }
    list->PopClipRect();
}
} // namespace

void RhizomeConsole::testDetails(const RunResult& result) {
    stamp(result.status);
    ui::SameLine();
    ui::Text("%s   %.2f s", result.key.text().c_str(), result.seconds);
    if (!result.reason.empty()) {
        ui::TextWrapped("%s", result.reason.c_str());
    }
    if (const auto* test = rhizome::findTest(result.key.test)) {
        ui::TextWrapped("Expected: %s", text(test->expects).c_str());
    }
    if (!result.preset.empty()) {
        ui::TextDisabled("Preset %s, version %d%s", result.preset.c_str(), result.presetVersion,
                         result.key.rules ? ", with the rules of the Behaviour tab" : "");
    }
    if (result.first) {
        const auto& f = *result.first;
        ui::TextColored(lookOf(Status::Failed).colour, "First: %s", f.assertion.c_str());
        if (f.placed) {
            ui::Text("at %.2f  %.2f  %.2f m, %.2f m along the line, tick %lld", f.at.x, f.at.y, f.at.z,
                     f.alongM, (long long)f.tick);
        }
    }
    picture(result);
    for (const auto& warning : result.warnings) {
        ui::TextColored(lookOf(Status::Blocked).colour, "! %s", warning.c_str());
    }
    if (!result.metrics.empty() && ui::BeginTable("metrics", 2, ImGuiTableFlags_RowBg)) {
        for (const auto& metric : result.metrics) {
            ui::TableNextColumn();
            ui::TextDisabled("%s", metric.name.c_str());
            ui::TableNextColumn();
            ui::Text("%.4g %s", metric.value, metric.unit.c_str());
        }
        ui::EndTable();
    }
    if (ui::BeginTable("checks", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV)) {
        ui::TableSetupColumn("check", ImGuiTableColumnFlags_WidthStretch, 3);
        ui::TableSetupColumn("found", ImGuiTableColumnFlags_WidthStretch, 1);
        ui::TableSetupColumn("expected", ImGuiTableColumnFlags_WidthStretch, 1.4f);
        ui::TableSetupColumn("times", ImGuiTableColumnFlags_WidthStretch, .7f);
        ui::TableHeadersRow();
        for (const bool passed : {false, true}) { // what failed comes first
            for (const auto& a : result.assertions) {
                if (a.passed != passed) {
                    continue;
                }
                const auto look = lookOf(a.passed ? Status::Passed : Status::Failed);
                ui::TableNextColumn();
                ui::PushStyleColor(ImGuiCol_Text, look.colour);
                ui::TextWrapped("%s %s", look.sign, a.name.c_str());
                ui::PopStyleColor();
                const bool yes = a.unit.empty() && a.expected == 1 && a.tolerance == 0 && a.note.empty();
                ui::TableNextColumn();
                if (yes) {
                    ui::TextUnformatted(a.actual != 0 ? "yes" : "no");
                } else {
                    ui::Text("%.4g %s", a.actual, a.unit.c_str());
                }
                ui::TableNextColumn();
                if (yes) {
                    ui::TextUnformatted("yes");
                } else if (a.note == "at most" || a.note == "at least") {
                    ui::Text("%s %.4g", a.note.c_str(), a.expected);
                } else {
                    ui::Text("%.4g +- %.2g", a.expected, a.tolerance);
                }
                ui::TableNextColumn();
                ui::Text("%llu", (unsigned long long)a.made);
            }
        }
        ui::EndTable();
    }
    if (result.status == Status::Failed && !result.decisions.empty() && ui::TreeNode("Last decisions")) {
        const auto count = std::min<std::size_t>(result.decisions.size(), 12);
        for (auto k = result.decisions.size() - count; k < result.decisions.size(); ++k) {
            const auto& d = result.decisions[k];
            ui::Text("%4llu  %6.2f m  %-5s %6.1f deg", (unsigned long long)d.number, d.alongM,
                     text(nameOf(d.choice)).c_str(), d.turnRad * 57.2958);
        }
        ui::TreePop();
    }
    for (const auto& event : result.events) {
        ui::TextDisabled("%s", event.c_str());
    }
}

void RhizomeConsole::testsTab() {
    // What a button asks for is done after the results were let go of.
    std::vector<CaseKey> wanted;
    std::vector<CaseKey> failed;
    std::shared_ptr<const rhizome::Line> shown;
    std::map<std::string, const RunResult*> results;
    const auto draw = [&](const rhizome::Runner::View& view) {
        for (const auto& result : view.results) {
            results[result.key.text()] = &result;
            if (result.status == Status::Failed) {
                failed.push_back(result.key);
            }
        }
        const auto count = [&](Status s) { return view.count[std::size_t(s)]; };
        if (ui::Button("Run the ten")) {
            wanted = rhizome::mainCases();
        }
        ui::SetItemTooltip(
            "The ten tests that show that growth works, one case after the other.\nThe game goes on "
            "meanwhile: they have scenes of their own.");
        ui::SameLine();
        if (ui::Button("Run all")) {
            for (const auto& test : rhizome::catalog()) {
                std::ranges::move(casesOf(test), std::back_inserter(wanted));
            }
        }
        ui::SameLine();
        ui::BeginDisabled(failed.empty());
        if (ui::Button("Failed again")) {
            wanted = failed;
        }
        ui::EndDisabled();
        const bool busy = view.waiting > 0 || view.running < view.results.size();
        ui::BeginDisabled(!busy);
        ui::SameLine();
        if (ui::Button(runner_ && runner_->held() ? "Go on" : "Hold")) {
            runner_->hold(!runner_->held());
        }
        ui::EndDisabled();
        ui::Text("%zu passed, %zu failed, %zu to go", count(Status::Passed), count(Status::Failed),
                 view.waiting);
        if (count(Status::Blocked) + count(Status::Aborted) > 0) {
            ui::SameLine();
            ui::Text("- %zu could not run, %zu broken off", count(Status::Blocked), count(Status::Aborted));
        }
        if (view.running < view.results.size()) {
            ui::SameLine();
            ui::TextDisabled("%s, tick %llu", view.results[view.running].key.text().c_str(),
                             (unsigned long long)view.ticks);
        }
        const float half = std::max(160.f, ui::GetContentRegionAvail().y * .45f);
        if (ui::BeginTable("tests", 3,
                           ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersInnerV |
                               ImGuiTableFlags_Resizable,
                           {0, half})) {
            ui::TableSetupScrollFreeze(0, 1);
            ui::TableSetupColumn("test", ImGuiTableColumnFlags_WidthStretch, 3);
            ui::TableSetupColumn("result", ImGuiTableColumnFlags_WidthFixed, 84);
            ui::TableSetupColumn("##run", ImGuiTableColumnFlags_WidthFixed, 38);
            ui::TableHeadersRow();
            for (const auto& test : rhizome::catalog()) {
                const auto cases = casesOf(test);
                auto worst = Status::Waiting;
                std::size_t done = 0, good = 0;
                for (const auto& key : cases) {
                    const auto found = results.find(key.text());
                    const auto status = found == results.end() ? Status::Waiting : found->second->status;
                    good += status == Status::Passed;
                    done += status != Status::Waiting && status != Status::Running;
                    if (status == Status::Failed || (status != Status::Waiting && worst != Status::Failed)) {
                        worst = status;
                    }
                }
                ui::PushID(test.id.data());
                ui::TableNextColumn();
                const bool open = ui::TreeNodeEx(test.id.data(), ImGuiTreeNodeFlags_SpanAvailWidth, "%s  %s",
                                                 test.id.data(), test.title.data());
                ui::SetItemTooltip("%s\n%s", test.title.data(), test.expects.data());
                ui::TableNextColumn();
                if (done > 0) {
                    const auto look = lookOf(worst);
                    ui::TextColored(look.colour, "%s %zu of %zu", look.sign, good, cases.size());
                } else {
                    ui::TextDisabled("%zu cases", cases.size());
                }
                ui::TableNextColumn();
                if (ui::SmallButton("Run")) {
                    wanted = cases;
                    selected_ = cases.front();
                }
                if (open) {
                    for (const auto& key : cases) {
                        const auto name = key.text();
                        const auto found = results.find(name);
                        ui::PushID(name.c_str());
                        ui::TableNextColumn();
                        if (ui::Selectable(key.variant.empty() ? "the only case" : key.variant.c_str(),
                                           key == selected_, ImGuiSelectableFlags_AllowOverlap)) {
                            selected_ = key;
                        }
                        ui::TableNextColumn();
                        if (found != results.end()) {
                            stamp(found->second->status);
                            ui::SetItemTooltip("%s", found->second->brief().c_str());
                        }
                        ui::TableNextColumn();
                        if (ui::SmallButton("Run")) {
                            wanted = {key};
                            selected_ = key;
                        }
                        ui::PopID();
                    }
                    ui::TreePop();
                }
                ui::PopID();
            }
            ui::EndTable();
        }
        if (selected_.test.empty()) {
            ui::TextDisabled("Choose a case to see what it found.");
            return;
        }
        if (ui::Button("Run it")) {
            wanted = {selected_};
        }
        const auto* test = rhizome::findTest(selected_.test);
        ui::SameLine();
        if (ui::Button("Run with my rules")) {
            selected_.rules = rules_;
            selected_.seed = rules_.seed;
            wanted = {selected_};
        }
        ui::SetItemTooltip(
            "The same case with the rules and the seed of the Behaviour tab, as a result of its own.\nOnly "
            "tests that grow a preset take them: MOVE-10, STAB-01, PERF-03.");
        const auto found = results.find(selected_.text());
        ui::SameLine();
        const bool can = found != results.end() && comparable(*found->second);
        ui::BeginDisabled(!can);
        if (ui::Button("Show in the level")) {
            const auto& lines = found->second->lines;
            shown =
                std::make_shared<rhizome::Line>(lines[std::min(lines.size() - 1, std::size_t(shownTest_))]);
        }
        ui::EndDisabled();
        if (ui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            ui::SetTooltip(
                "Its line on the building, in amber. For tests in the greenhouse, while that level is "
                "open and RHIZOME is on.");
        }
        if (can && found->second->lines.size() > 1) {
            const auto& lines = found->second->lines;
            shownTest_ = std::min(shownTest_, int(lines.size()) - 1);
            ui::SameLine();
            ui::SetNextItemWidth(-1);
            if (ui::BeginCombo("##line", lines[std::size_t(shownTest_)].label.c_str())) {
                for (int k = 0; k < int(lines.size()); ++k) {
                    if (ui::Selectable((lines[std::size_t(k)].label + "##" + std::to_string(k)).c_str(),
                                       k == shownTest_)) {
                        shownTest_ = k;
                    }
                }
                ui::EndCombo();
            }
        }
        if (ui::BeginChild("details", {0, 0})) {
            if (found != results.end()) {
                testDetails(*found->second);
            } else if (test) {
                ui::TextWrapped("%s: %s", selected_.text().c_str(), test->expects.data());
                ui::TextDisabled("It was not run yet.");
            }
        }
        ui::EndChild();
    };
    if (runner_) {
        runner_->read(draw);
    } else {
        draw({});
    }
    if (shown) {
        ask({.what = Order::Compare, .line = std::move(shown)});
    }
    runTests(std::move(wanted));
}
} // namespace atlas
