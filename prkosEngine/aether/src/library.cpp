#include "prkos/aether/library.hpp"

#include <algorithm>
#include <fstream>
#include <functional>
#include <iterator>
#include <set>
#include <sstream>
#include <system_error>
#include <utility>

namespace prkos::aether {
EffectLibrary::EffectLibrary(std::filesystem::path assetRoot, ImageProbe images)
    : root(std::move(assetRoot)), probe(std::move(images)) {}

std::shared_ptr<const EffectDefinition> EffectLibrary::upcoming(std::string_view id) const {
    if (const auto s = staged.find(id); s != staged.end()) {
        return s->second;
    }
    const auto a = active.find(id);
    return a == active.end() ? nullptr : a->second;
}

std::vector<std::string> EffectLibrary::cycleFrom(const EffectDefinition& start) const {
    // Depth-first over effect references as the next commit will see them, with `start` in its new version.
    std::vector<std::string> path{start.id};
    std::set<std::string, std::less<>> done;
    const std::function<bool(const EffectDefinition&)> visit = [&](const EffectDefinition& effect) -> bool {
        for (const std::string& next : effect.references) {
            if (next == start.id) {
                path.push_back(next);
                return true;
            }
            if (done.count(next) != 0 || std::find(path.begin(), path.end(), next) != path.end()) {
                continue;
            }
            const auto definition = upcoming(next);
            if (!definition) {
                continue; // reported as a missing reference
            }
            path.push_back(next);
            if (visit(*definition)) {
                return true;
            }
            path.pop_back();
            done.insert(next);
        }
        return false;
    };
    return visit(start) ? path : std::vector<std::string>{};
}

StageReport EffectLibrary::stage(std::string_view json, std::string_view sourceName) {
    StageReport report;
    report.source = std::string(sourceName);
    ParseResult parsed = parseEffect(json, sourceName, probe);
    report.unchecked = std::move(parsed.unchecked);
    report.problems = std::move(parsed.problems);
    if (parsed.ok()) {
        const EffectDefinition& effect = *parsed.definition;
        report.effect = effect.id;
        // References must resolve now, so that a commit never activates an effect that starts nothing.
        for (std::size_t e = 0; e < effect.emitters.size(); e++) {
            for (std::size_t k = 0; k < effect.emitters[e].events.size(); k++) {
                const std::string& target = effect.emitters[e].events[k].effect;
                if (!target.empty() && target != effect.id && !upcoming(target)) {
                    report.problems.push_back(
                        {effect.id,
                         "/emitters/" + std::to_string(e) + "/events/" + std::to_string(k) + "/effect",
                         "\"" + target + "\"", "the id of a loaded effect"});
                }
            }
        }
        std::vector<std::string> cycle = cycleFrom(effect);
        if (cycle.empty() && std::find(effect.references.begin(), effect.references.end(), effect.id) !=
                                 effect.references.end()) {
            cycle = {effect.id, effect.id};
        }
        if (!cycle.empty()) {
            std::string chain;
            for (const std::string& id : cycle) {
                chain += chain.empty() ? id : " -> " + id;
            }
            report.problems.push_back(
                {effect.id, "/emitters", chain, "effects that do not start themselves again"});
        }
    } else if (!report.problems.empty()) {
        report.effect = report.problems.front().effect;
    }
    report.accepted = parsed.ok() && report.problems.empty();
    if (report.accepted) {
        refused.erase(report.effect);
        staged[report.effect] = std::move(parsed.definition);
    } else {
        refused[report.effect.empty() ? report.source : report.effect] = report.problems;
    }
    return report;
}

StageReport EffectLibrary::stageFile(const std::filesystem::path& file) {
    const std::filesystem::path full = file.is_absolute() || root.empty() ? file : root / file;
    std::ifstream in(full, std::ios::binary);
    if (!in) {
        StageReport report;
        report.source = full.string();
        report.problems.push_back({full.string(), "", "no readable file", "a UTF-8 JSON effect definition"});
        refused[report.source] = report.problems;
        return report;
    }
    std::ostringstream text;
    text << in.rdbuf();
    return stage(text.str(), full.string());
}

std::vector<StageReport> EffectLibrary::stageFolder(const std::filesystem::path& folder) {
    std::vector<std::filesystem::path> files;
    // Every step takes the error code: a folder that cannot be read is a problem of the report, not an
    // exception out of the game's loading.
    std::error_code error;
    std::filesystem::recursive_directory_iterator it(
        folder, std::filesystem::directory_options::skip_permission_denied, error);
    for (const std::filesystem::recursive_directory_iterator end; !error && it != end; it.increment(error)) {
        std::error_code kind;
        if (it->is_regular_file(kind) && it->path().extension() == ".json") {
            files.push_back(it->path());
        }
    }
    // Name order, so that effects referring to each other stage the same way on every machine. A reference
    // to an effect later in the order fails once; staging the folder a second time resolves it.
    std::sort(files.begin(), files.end());
    std::vector<StageReport> reports;
    for (const auto& file : files) {
        reports.push_back(stageFile(file));
    }
    // Retry the refused ones once: their references may have been staged after them.
    for (std::size_t i = 0; i < reports.size(); i++) {
        if (!reports[i].accepted && !reports[i].effect.empty()) {
            StageReport again = stageFile(files[i]);
            if (again.accepted) {
                reports[i] = std::move(again);
            }
        }
    }
    if (error) {
        StageReport report;
        report.source = folder.string();
        report.problems.push_back({folder.string(), "", error.message(), "a readable folder"});
        reports.push_back(std::move(report));
    }
    return reports;
}

std::vector<Replacement> EffectLibrary::commit() {
    std::vector<Replacement> changes;
    for (auto& [id, next] : staged) {
        Replacement change;
        change.effect = id;
        if (const auto a = active.find(id); a != active.end()) {
            change.previous = a->second;
            change.sameLayout = sameLayout(*a->second, *next);
            revisions[id]++;
        }
        change.next = next;
        active[id] = next;
        changes.push_back(std::move(change));
    }
    staged.clear();
    return changes;
}

std::shared_ptr<const EffectDefinition> EffectLibrary::find(std::string_view id) const {
    const auto a = active.find(id);
    return a == active.end() ? nullptr : a->second;
}

std::span<const Problem> EffectLibrary::rejection(std::string_view id) const {
    const auto r = refused.find(id);
    return r == refused.end() ? std::span<const Problem>{} : std::span<const Problem>(r->second);
}

std::vector<std::string> EffectLibrary::ids() const {
    std::vector<std::string> all;
    for (const auto& entry : active) {
        all.push_back(entry.first);
    }
    return all;
}

std::uint64_t EffectLibrary::revision(std::string_view id) const {
    const auto r = revisions.find(id);
    return r == revisions.end() ? 0 : r->second;
}
} // namespace prkos::aether
