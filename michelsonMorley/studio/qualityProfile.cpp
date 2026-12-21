#include "studio/qualityProfile.hpp"

#include <algorithm>
#include <cmath>

namespace michelsonMorley {
namespace aether = prkos::aether;
using Json = nlohmann::ordered_json;

namespace {
std::string sizeText(aether::GridSize s) {
    return std::to_string(s.width) + " x " + std::to_string(s.height);
}

std::vector<const aether::Target*> targetsOf(const aether::TargetPlan& p) {
    return {&p.sharp, &p.soft, &p.composite, &p.density, &p.velocity, &p.emission, &p.occlusion, &p.light};
}

bool sameGrid(const aether::GridMap& a, const aether::GridMap& b) {
    return a.valid() && b.valid() && a.size == b.size && std::abs(a.area.left - b.area.left) < 1e-9 &&
           std::abs(a.area.top - b.area.top) < 1e-9 && std::abs(a.area.right - b.area.right) < 1e-9 &&
           std::abs(a.area.bottom - b.area.bottom) < 1e-9;
}
} // namespace

ProfileReadResult readProfile(std::string_view text) {
    ProfileReadResult result;
    Json json;
    try {
        json = Json::parse(text.begin(), text.end());
    } catch (const nlohmann::json::exception& error) {
        result.problems.push_back({"", "text that is not JSON (" + std::string(error.what()) + ")",
                                   "a michelson-morley.profile/1 JSON document"});
        return result;
    }
    QualityProfileDocument& p = result.profile;
    fields::Reader r(json, "", result.problems);
    p.schema = r.text("schema", "", true);
    if (r.has("schema") && p.schema != profileSchema) {
        r.problem("schema", "\"" + p.schema + "\"", "\"" + std::string(profileSchema) + "\"");
    }
    p.id = r.text("id", "", true);
    p.name = r.text("name", "");
    p.base = r.choice<aether::Profile>("base",
                                       {{"low", aether::Profile::Low},
                                        {"medium", aether::Profile::Medium},
                                        {"high", aether::Profile::High},
                                        {"ultra", aether::Profile::Ultra}},
                                       aether::Profile::Medium);
    p.step = r.integer("step", 0, 0, aether::qualitySteps - 1);
    p.transfer = r.boolean("transfer", true);
    if (const Json* m = r.member("memoryBytes"); m && !m->is_null()) {
        if (m->is_number_unsigned() || (m->is_number_integer() && m->get<std::int64_t>() > 0)) {
            p.memoryBytes = m->get<std::uint64_t>();
        } else {
            r.problem("memoryBytes", fields::shortText(*m), "bytes as a whole number, or null for no limit");
        }
    }
    if (const Json* o = r.member("output")) {
        if (o->is_array() && o->size() == 2 && (*o)[0].is_number_integer() && (*o)[1].is_number_integer() &&
            (*o)[0].get<int>() > 0 && (*o)[1].get<int>() > 0 && (*o)[0].get<int>() <= 8192 &&
            (*o)[1].get<int>() <= 8192) {
            p.output = {(*o)[0].get<int>(), (*o)[1].get<int>()};
        } else {
            r.problem("output", fields::shortText(*o), "[width, height] in pixels, 1 to 8192");
        }
    }
    p.marginM = r.number("marginM", 2, 0, 50);
    p.budgetOrigin = r.text("budgetOrigin", "local");
    result.unknownFields = r.unknownPaths();
    p.extras = r.unknown();
    if (p.id.empty() && r.has("id")) {
        result.problems.push_back({"/id", "\"\"", "a stable id"});
    }
    return result;
}

std::string writeProfile(const QualityProfileDocument& p) {
    Json j = Json::object();
    j["schema"] = p.schema;
    j["id"] = p.id;
    j["name"] = p.name;
    j["base"] = aether::profileName(p.base);
    j["step"] = p.step;
    j["transfer"] = p.transfer;
    j["memoryBytes"] = p.memoryBytes ? Json(*p.memoryBytes) : Json(nullptr);
    j["output"] = Json::array({p.output.width, p.output.height});
    j["marginM"] = p.marginM;
    j["budgetOrigin"] = p.budgetOrigin;
    fields::appendExtras(j, p.extras);
    return j.dump(2) + "\n";
}

std::vector<ProfileRow> profileTable() {
    std::vector<ProfileRow> rows;
    for (const aether::Profile p :
         {aether::Profile::Low, aether::Profile::Medium, aether::Profile::High, aether::Profile::Ultra}) {
        rows.push_back({p, aether::profileName(p), aether::profileSpec(p)});
    }
    return rows;
}

PlanComparison comparePlan(const QualityChoice& choice, aether::GridSize output,
                           const aether::PlaneRect& visible, double marginM) {
    PlanComparison c;
    const aether::Budget wanted{.profile = choice.profile, .transfer = choice.transfer};
    const aether::Budget budget = choice.budget();
    c.requested = aether::planTargets(wanted, output, visible, marginM, 0);
    c.accepted = aether::planTargets(budget, output, visible, marginM, choice.step);
    // The plans of each step in turn, without and with the memory limit: where a target first changes is
    // the planner's reason for it (no second table of what each step does).
    std::vector<aether::TargetPlan> byStep, byStepWithMemory;
    for (int s = 0; s <= choice.step; ++s) {
        byStep.push_back(aether::planTargets(wanted, output, visible, marginM, s));
        byStepWithMemory.push_back(aether::planTargets(budget, output, visible, marginM, s));
    }
    const std::vector<const aether::Target*> requested = targetsOf(c.requested);
    const std::vector<const aether::Target*> accepted = targetsOf(c.accepted);

    // Groups: targets on one grid.
    std::vector<int> groupOf(accepted.size(), -1);
    for (std::size_t i = 0; i < accepted.size(); ++i) {
        if (groupOf[i] >= 0 || !accepted[i]->used()) {
            continue;
        }
        TargetGroup g;
        for (std::size_t j = i; j < accepted.size(); ++j) {
            if (groupOf[j] < 0 && accepted[j]->used() && sameGrid(accepted[i]->map, accepted[j]->map)) {
                groupOf[j] = int(c.groups.size());
                g.targets.push_back(accepted[j]->name);
            }
        }
        for (const std::string& t : g.targets) {
            g.name += g.name.empty() ? t : " + " + t;
        }
        c.groups.push_back(std::move(g));
    }

    for (std::size_t i = 0; i < accepted.size(); ++i) {
        TargetRow row;
        row.name = accepted[i]->name[0] != '\0' ? accepted[i]->name : requested[i]->name;
        row.group = groupOf[i] >= 0 && c.groups[std::size_t(groupOf[i])].targets.size() > 1
                        ? c.groups[std::size_t(groupOf[i])].name
                        : "";
        row.requestedUsed = requested[i]->used();
        row.acceptedUsed = accepted[i]->used();
        row.requested = requested[i]->map.size;
        row.accepted = accepted[i]->map.size;
        row.area = accepted[i]->map.area;
        row.cellM = accepted[i]->used() ? accepted[i]->map.cellWidth() : 0;
        row.bytesPerCell = accepted[i]->bytesPerCell;
        row.copies = accepted[i]->copies;
        row.bytes = accepted[i]->bytes();
        if (row.requested != row.accepted || row.requestedUsed != row.acceptedUsed) {
            // The first step whose plan changed it (without memory), the memory limit if it made a
            // difference on top of that, and why the transfer is off.
            std::vector<std::string> why;
            for (int s = 1; s <= choice.step; ++s) {
                const aether::Target* t = targetsOf(byStep[std::size_t(s)])[i];
                if (t->map.size != row.requested || t->used() != row.requestedUsed) {
                    why.push_back("quality step " + std::to_string(s) + " of the profile");
                    break;
                }
            }
            const aether::Target* free = targetsOf(byStep.back())[i];
            const aether::Target* limited = targetsOf(byStepWithMemory.back())[i];
            if ((free->map.size != limited->map.size || free->used() != limited->used()) &&
                !c.accepted.limitedBy.empty()) {
                why.push_back(c.accepted.limitedBy);
            }
            if (!row.acceptedUsed && !c.accepted.transferOff.empty() &&
                (why.empty() || why.back().find(c.accepted.transferOff) == std::string::npos)) {
                why.push_back(c.accepted.transferOff);
            }
            for (const std::string& w : why) {
                row.reason += row.reason.empty() ? w : "; " + w;
            }
            if (row.reason.empty()) {
                row.reason = "planned differently by Aether";
            }
        }
        c.rows.push_back(std::move(row));
    }
    if (!c.accepted.transferOn) {
        c.notes.push_back("light transfer off: " + c.accepted.transferOff +
                          " (ambient fog and direct effects)");
    }
    if (!c.accepted.limitedBy.empty()) {
        c.notes.push_back("limited by " + c.accepted.limitedBy);
    }
    c.notes.push_back(
        "sizes and bytes are Aether's plan for the GPU; the preview draws them with the CPU reference");
    c.notes.push_back("3D shadow resolution: unavailable (no renderer link)");
    return c;
}

PlanComparison comparePlan(const QualityProfileDocument& profile, const aether::PlaneRect& visible) {
    return comparePlan(profile.choice(), profile.output, visible, profile.marginM);
}

std::vector<std::string> ProfileEdit::changes() const {
    std::vector<std::string> out;
    const QualityProfileDocument& a = applied;
    const QualityProfileDocument& p = proposed;
    if (a.base != p.base) {
        out.push_back(std::string("base: ") + aether::profileName(a.base) + " -> " +
                      aether::profileName(p.base));
    }
    if (a.step != p.step) {
        out.push_back("step: " + std::to_string(a.step) + " -> " + std::to_string(p.step));
    }
    if (a.transfer != p.transfer) {
        out.push_back(std::string("transfer: ") + (a.transfer ? "allowed" : "off") + " -> " +
                      (p.transfer ? "allowed" : "off"));
    }
    if (a.memoryBytes != p.memoryBytes) {
        auto text = [](const std::optional<std::uint64_t>& m) {
            return m ? std::to_string(*m >> 20) + " MiB" : std::string("no limit");
        };
        out.push_back("memory: " + text(a.memoryBytes) + " -> " + text(p.memoryBytes));
    }
    if (a.output != p.output) {
        out.push_back("output: " + sizeText(a.output) + " -> " + sizeText(p.output));
    }
    if (a.marginM != p.marginM) {
        out.push_back("margin: " + std::to_string(a.marginM) + " m -> " + std::to_string(p.marginM) + " m");
    }
    return out;
}
} // namespace michelsonMorley
