#include "studio/previewInputs.hpp"

#include <algorithm>
#include <deque>

namespace michelsonMorley {
EffectSources::EffectSources(JobQueue& queue) : jobs(queue) {}

EffectSources::~EffectSources() {
    state->alive = false;
}

std::uint64_t EffectSources::serial() const {
    return state->serial;
}

const std::vector<std::string>& EffectSources::startsOf(ContentHash revision, const std::string& text) {
    auto found = parsedStarts.find(revision);
    if (found != parsedStarts.end()) {
        return found->second;
    }
    std::vector<std::string> starts;
    try {
        starts = referencedEffects(DocumentKind::Effect, Json::parse(text));
    } catch (const Json::exception&) {
        // Not JSON: Aether refuses it when it is staged, and it starts nothing.
    }
    return parsedStarts.emplace(revision, std::move(starts)).first->second;
}

CollectedEffects EffectSources::collect(std::span<const std::string> wanted, const DocumentStore& store,
                                        const Catalog& catalog, DocumentId preferred) {
    CollectedEffects out;
    std::set<std::string> seen;
    std::deque<std::string> queue(wanted.begin(), wanted.end());
    while (!queue.empty()) {
        const std::string id = std::move(queue.front());
        queue.pop_front();
        if (id.empty() || !seen.insert(id).second) {
            continue;
        }
        // An open document's active revision: what the user edits wins over the file.
        const Document* open = nullptr;
        for (const DocumentId d : store.documents()) {
            const Document* doc = store.find(d);
            if (doc && doc->kind() == DocumentKind::Effect && doc->active() && doc->active()->definition &&
                doc->active()->definition->id == id) {
                if (!open || d == preferred) {
                    open = doc;
                }
                if (!preferred || d == preferred) {
                    break;
                }
            }
        }
        if (open) {
            const ActiveRevision& a = *open->active();
            out.effects.push_back(
                {.id = id, .text = a.text, .revision = a.hash, .source = open->relativePath()});
            out.fromDocuments.push_back(id);
            for (const std::string& s : startsOf(a.hash, a.text)) {
                queue.push_back(s);
            }
            continue;
        }
        const CatalogEntry* entry = catalog.findEffect(id);
        if (!entry) {
            out.missing.push_back(id);
            continue;
        }
        const auto disk = state->texts.find(entry->relativePath);
        if (disk != state->texts.end() && disk->second.revision == entry->revision) {
            out.effects.push_back({.id = id,
                                   .text = disk->second.text,
                                   .revision = disk->second.revision,
                                   .source = entry->relativePath});
            for (const std::string& s : disk->second.starts) {
                queue.push_back(s);
            }
            continue;
        }
        out.reading.push_back(id);
        if (state->pending.insert(entry->relativePath).second) {
            const std::filesystem::path file = entry->path;
            const std::string relative = entry->relativePath;
            std::shared_ptr<State> shared = state;
            jobs.submit("read effect " + relative, [file, relative, shared]() -> JobQueue::Completion {
                auto read = std::make_shared<ReadResult>(readWholeFile(file));
                std::vector<std::string> starts;
                if (read->ok) {
                    try {
                        starts = referencedEffects(DocumentKind::Effect, Json::parse(read->bytes));
                    } catch (const Json::exception&) {
                    }
                }
                return [read, relative, shared, starts = std::move(starts)]() mutable {
                    if (!shared->alive) {
                        return;
                    }
                    shared->pending.erase(relative);
                    if (read->ok) {
                        shared->texts[relative] = {read->hash, std::move(read->bytes), std::move(starts)};
                    }
                    ++shared->serial;
                };
            });
        }
    }
    return out;
}

const EffectText* PreviewEffects::newest(std::string_view id) const {
    for (auto it = live.rbegin(); it != live.rend(); ++it) {
        if (it->effect.id == id) {
            return &it->effect;
        }
    }
    for (const EffectText& e : base) {
        if (e.id == id) {
            return &e;
        }
    }
    return nullptr;
}

bool foldLiveRevisions(PreviewEffects& effects) {
    if (effects.live.empty()) {
        return false;
    }
    for (EffectText& e : effects.base) {
        if (const EffectText* n = effects.newest(e.id); n && n != &e) {
            e = *n;
        }
    }
    effects.live.clear();
    return true;
}

bool updatePreviewEffects(PreviewEffects& effects, std::span<const EffectText> current, std::int64_t step,
                          bool playing) {
    const auto revisionOf = [](const EffectText& e) {
        return e.revision != 0 ? e.revision : contentHash(e.text);
    };
    // Which effects are new, gone or changed.
    bool membership = current.size() != effects.base.size();
    for (std::size_t i = 0; !membership && i < current.size(); ++i) {
        membership = current[i].id != effects.base[i].id;
    }
    std::vector<const EffectText*> changed;
    for (const EffectText& now : current) {
        const EffectText* had = effects.newest(now.id);
        if (had && revisionOf(*had) != revisionOf(now)) {
            changed.push_back(&now);
        }
    }
    if (!membership && changed.empty()) {
        return false;
    }
    if (playing && step > 0 && !membership) {
        // A hot reload at this step, as the game would do it.
        for (const EffectText* now : changed) {
            std::erase_if(effects.live,
                          [&](const LiveRevision& r) { return r.step == step && r.effect.id == now->id; });
            effects.live.push_back({.step = step, .effect = *now});
        }
        return true;
    }
    // Paused, at step 0, or the set of effects changed: the history starts with the newest texts.
    effects.base.assign(current.begin(), current.end());
    effects.live.clear();
    return true;
}

std::string mutedVariant(const std::string& text, const std::set<std::string>& mutedEmitters) {
    if (mutedEmitters.empty()) {
        return text;
    }
    const std::optional<JsonText> parsed = JsonText::parse(text);
    if (!parsed) {
        return text;
    }
    const Json* emitters = parsed->find("/emitters");
    if (!emitters || !emitters->is_array()) {
        return text;
    }
    JsonEditor edit(*parsed);
    for (std::size_t i = 0; i < emitters->size(); ++i) {
        const Json& e = (*emitters)[i];
        if (!e.is_object()) {
            continue;
        }
        const std::string base = pointerAppend("/emitters", i);
        if (mutedEmitters.count(valueOr(e, "id", std::string())) != 0) {
            edit.set(base + "/rate", 0);
            if (e.contains("bursts")) {
                edit.set(base + "/bursts", Json::array());
            }
        }
        // Events of any emitter that spawn into a muted one never fire.
        if (const auto events = e.find("events"); events != e.end() && events->is_array()) {
            for (std::size_t k = 0; k < events->size(); ++k) {
                const Json& ev = (*events)[k];
                if (ev.is_object() && mutedEmitters.count(valueOr(ev, "emitter", std::string())) != 0) {
                    edit.set(base + "/events/" + std::to_string(k) + "/probability", 0);
                }
            }
        }
    }
    return edit.ok() ? edit.text() : text;
}

std::set<std::string> soloMutes(const Json& effect, const std::set<std::string>& soloed) {
    std::set<std::string> keep = soloed;
    const Json* emitters = effect.contains("emitters") ? &effect["emitters"] : nullptr;
    if (!emitters || !emitters->is_array()) {
        return {};
    }
    // What the soloed emitters spawn into, transitively.
    for (bool grew = true; grew;) {
        grew = false;
        for (const Json& e : *emitters) {
            if (!e.is_object() || keep.count(valueOr(e, "id", std::string())) == 0 || !e.contains("events") ||
                !e["events"].is_array()) {
                continue;
            }
            for (const Json& ev : e["events"]) {
                if (ev.is_object() && ev.contains("emitter") && ev["emitter"].is_string()) {
                    grew = keep.insert(ev["emitter"].get<std::string>()).second || grew;
                }
            }
        }
    }
    std::set<std::string> muted;
    for (const Json& e : *emitters) {
        const std::string id = e.is_object() ? valueOr(e, "id", std::string()) : std::string();
        if (!id.empty() && keep.count(id) == 0) {
            muted.insert(id);
        }
    }
    return muted;
}
} // namespace michelsonMorley
