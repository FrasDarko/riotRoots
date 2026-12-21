#include "studio/catalog.hpp"

#include <algorithm>
#include <cctype>
#include <system_error>

namespace michelsonMorley {
namespace {
std::string lowered(std::string_view text) {
    std::string out(text);
    for (char& c : out) {
        c = char(std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

bool present(const Json& object, const char* key) {
    return object.is_object() && object.contains(key) && !(object[key].is_string() && object[key] == "none");
}

std::vector<std::string> derivedTags(const Json& root) {
    bool light = false, medium = false, flipbook = false, events = false, trail = false, beam = false,
         loop = false;
    const auto list = [&](const char* key) -> const Json* {
        return root.contains(key) && root[key].is_array() ? &root[key] : nullptr;
    };
    light = list("lights") && !list("lights")->empty();
    medium = list("medium") && !list("medium")->empty();
    if (const Json* textures = list("textures")) {
        for (const Json& t : *textures) {
            if (t.is_object() && valueOr(t, "columns", 1) * valueOr(t, "rows", 1) > 1) {
                flipbook = true;
            }
        }
    }
    if (const Json* emitters = list("emitters")) {
        for (const Json& e : *emitters) {
            if (!e.is_object()) {
                continue;
            }
            loop = loop || valueOr(e, "loop", false);
            events = events || (e.contains("events") && e["events"].is_array() && !e["events"].empty());
            const Json particle = valueOr(e, "particle", Json::object());
            const Json render = valueOr(e, "render", Json::object());
            const std::string kind =
                render.is_object() ? valueOr(render, "kind", std::string("sprite")) : "sprite";
            trail = trail || kind == "trail";
            beam = beam || kind == "beam";
            light = light || present(particle, "emissionOverLife") || present(render, "emission");
            medium = medium || present(particle, "densityOverLife") || present(render, "density");
        }
    }
    std::vector<std::string> tags;
    const std::pair<bool, const char*> all[] = {
        {light, "light"}, {medium, "medium"}, {flipbook, "flipbook"}, {events, "events"},
        {trail, "trail"}, {beam, "beam"},     {loop, "loop"}};
    for (const auto& [on, name] : all) {
        if (on) {
            tags.emplace_back(name);
        }
    }
    return tags;
}

std::vector<std::filesystem::path> listJson(const std::filesystem::path& folder) {
    std::vector<std::filesystem::path> files;
    std::error_code error;
    for (const auto& item : std::filesystem::directory_iterator(folder, error)) {
        std::error_code itemError;
        if (item.is_regular_file(itemError) && item.path().extension() == ".json" &&
            item.path().filename().string().front() != '.') {
            files.push_back(normalPath(item.path()));
        }
    }
    std::sort(files.begin(), files.end());
    return files;
}
} // namespace

const char* statusName(EntryStatus status) {
    switch (status) {
    case EntryStatus::Valid:
        return "valid";
    case EntryStatus::Problems:
        return "problems";
    case EntryStatus::DuplicateId:
        return "duplicate id";
    case EntryStatus::MissingFile:
        return "missing file";
    case EntryStatus::MissingEffect:
        return "missing effect";
    case EntryStatus::ReadOnly:
        return "read only";
    case EntryStatus::Unreadable:
        return "unreadable";
    }
    return "valid";
}

std::vector<EntryStatus> CatalogEntry::statuses() const {
    std::vector<EntryStatus> out;
    if (!unreadable.empty()) {
        out.push_back(EntryStatus::Unreadable);
    }
    if (!readOnlyReason.empty()) {
        out.push_back(EntryStatus::ReadOnly);
    }
    if (problemCount > 0) {
        out.push_back(EntryStatus::Problems);
    }
    if (!duplicateOf.empty()) {
        out.push_back(EntryStatus::DuplicateId);
    }
    if (!missingFiles.empty()) {
        out.push_back(EntryStatus::MissingFile);
    }
    if (!missingEffects.empty()) {
        out.push_back(EntryStatus::MissingEffect);
    }
    if (out.empty()) {
        out.push_back(EntryStatus::Valid);
    }
    return out;
}

bool CatalogEntry::valid() const {
    return statuses().front() == EntryStatus::Valid;
}

bool CatalogEntry::brokenReferences() const {
    return !missingFiles.empty() || !missingEffects.empty() || !duplicateOf.empty();
}

Catalog::Catalog(CatalogRoots catalogRoots, JobQueue& queue, prkos::aether::ImageProbe probe,
                 std::filesystem::path thumbnailFolder)
    : roots(std::move(catalogRoots)), jobs(queue), images(std::move(probe)),
      thumbnails(std::move(thumbnailFolder)) {
    roots.contentRoot = normalPath(roots.contentRoot);
}

Catalog::~Catalog() {
    *alive = false;
    if (watcher) {
        for (const auto* folders : {&roots.effectFolders, &roots.sceneFolders, &roots.profileFolders}) {
            for (const std::string& folder : *folders) {
                watcher->unwatchFolder(roots.contentRoot / folder);
            }
        }
        watcher->unwatchFolder(roots.contentRoot / roots.templateFolder);
        for (const std::string& folder : roots.pictureFolders) {
            watcher->unwatchFolder(roots.contentRoot / folder);
        }
    }
}

void Catalog::watchWith(FileWatcher& fileWatcher) {
    watcher = &fileWatcher;
    for (const auto* folders : {&roots.effectFolders, &roots.sceneFolders, &roots.profileFolders}) {
        for (const std::string& folder : *folders) {
            watcher->watchFolder(roots.contentRoot / folder, ".json");
        }
    }
    watcher->watchFolder(roots.contentRoot / roots.templateFolder, ".json");
    for (const std::string& folder : roots.pictureFolders) {
        watcher->watchFolder(roots.contentRoot / folder, ".png", false);
    }
}

std::optional<Catalog::Location> Catalog::locate(const std::filesystem::path& file) const {
    if (file.extension() != ".json" || !insideContent(file, roots.contentRoot)) {
        return std::nullopt;
    }
    const std::string folder = contentRelative(normalPath(file).parent_path(), roots.contentRoot);
    const DocumentKind kind = kindOfFile(file);
    if (folder == roots.templateFolder) {
        return Location{kind, true};
    }
    const auto in = [&](const std::vector<std::string>& folders) {
        return std::find(folders.begin(), folders.end(), folder) != folders.end();
    };
    if ((kind == DocumentKind::Effect && in(roots.effectFolders)) ||
        (kind == DocumentKind::Scene && in(roots.sceneFolders)) ||
        (kind == DocumentKind::Profile && in(roots.profileFolders))) {
        return Location{kind, false};
    }
    return std::nullopt;
}

CatalogEntry Catalog::indexFile(const std::filesystem::path& file, const std::string& relativePath,
                                DocumentKind kind, bool isTemplate, const ReadResult& read,
                                const std::filesystem::path& contentRoot,
                                const prkos::aether::ImageProbe& probe,
                                const std::filesystem::path& thumbnailFolder) {
    CatalogEntry e;
    e.kind = kind;
    e.isTemplate = isTemplate;
    e.relativePath = relativePath;
    e.path = file;
    if (!read.ok) {
        e.unreadable = read.exists ? read.error : "the file is gone";
        return e;
    }
    e.revision = read.hash;
    JsonError error;
    const std::optional<JsonText> doc = JsonText::parse(read.bytes, &error);
    if (!doc || !doc->value().is_object()) {
        e.unreadable = doc ? "not a JSON object" : "not JSON: " + error.text();
        e.problemCount = 1;
        return e;
    }
    const Json& root = doc->value();
    e.id = valueOr(root, "id", std::string());
    e.name = valueOr(root, "name", e.id);
    e.readOnlyReason = schemaRefusal(kind, root);
    if (!e.readOnlyReason.empty()) {
        return e;
    }
    const Validation v = validateText(kind, read.bytes, {relativePath, probe, nullptr, {}});
    e.problemCount = v.errors();
    for (const Problem& p : v.problems) {
        if (p.blocking && e.problems.size() < 5) {
            e.problems.push_back(p.message);
        }
    }
    e.files = kind == DocumentKind::Effect ? effectFiles(root) : std::vector<std::string>{};
    e.effects = referencedEffects(kind, root);
    Hasher key;
    key.add(e.revision);
    for (const std::string& picture : e.files) {
        const ReadResult bytes = readWholeFile(contentRoot / picture);
        if (!bytes.exists) {
            e.missingFiles.push_back(picture);
        }
        key.add(picture).add(std::uint64_t(bytes.ok ? bytes.hash : 0));
    }
    if (kind == DocumentKind::Effect) {
        e.tags = derivedTags(root);
    }
    e.thumbnailKey = key.value();
    if (!thumbnailFolder.empty()) {
        std::error_code exists;
        const std::string stem = e.id.empty() ? std::filesystem::path(relativePath).stem().string() : e.id;
        e.thumbnail = std::filesystem::exists(
            thumbnailFolder / (stem + "-" + hashText(e.thumbnailKey) + ".png"), exists);
    }
    return e;
}

void Catalog::rescan() {
    submitIndex({}, true);
}

void Catalog::submitIndex(std::vector<std::filesystem::path> files, bool fullScan) {
    const std::uint64_t sequence = ++sequences;
    ++outstanding;
    std::weak_ptr<bool> token = alive;
    jobs.submit(
        fullScan ? "scan the library" : "index changed documents",
        [this, token, sequence, fullScan, files = std::move(files), scanRoots = roots, probe = images,
         thumbs = thumbnails]() mutable -> JobQueue::Completion {
            std::vector<std::pair<std::filesystem::path, Location>> targets;
            if (fullScan) {
                const auto add = [&](const std::vector<std::string>& folders, DocumentKind kind,
                                     bool isTemplate) {
                    for (const std::string& folder : folders) {
                        for (const std::filesystem::path& file : listJson(scanRoots.contentRoot / folder)) {
                            if (isTemplate || kindOfFile(file) == kind) {
                                targets.push_back({file, {kindOfFile(file), isTemplate}});
                            }
                        }
                    }
                };
                add(scanRoots.effectFolders, DocumentKind::Effect, false);
                add(scanRoots.sceneFolders, DocumentKind::Scene, false);
                add(scanRoots.profileFolders, DocumentKind::Profile, false);
                add({scanRoots.templateFolder}, DocumentKind::Effect, true);
            } else {
                for (const std::filesystem::path& file : files) {
                    targets.push_back({file, {kindOfFile(file), false}});
                }
            }
            std::vector<CatalogEntry> indexed;
            std::vector<std::string> gone;
            for (const auto& [file, where] : targets) {
                const std::string relative = contentRelative(file, scanRoots.contentRoot);
                const ReadResult read = readWholeFile(file);
                if (!read.exists) {
                    gone.push_back(relative);
                    continue;
                }
                const bool isTemplate =
                    where.isTemplate ||
                    contentRelative(file.parent_path(), scanRoots.contentRoot) == scanRoots.templateFolder;
                indexed.push_back(indexFile(file, relative, where.kind, isTemplate, read,
                                            scanRoots.contentRoot, probe, thumbs));
            }
            auto results = std::make_shared<std::pair<std::vector<CatalogEntry>, std::vector<std::string>>>(
                std::move(indexed), std::move(gone));
            return [this, token, results, sequence, fullScan] {
                if (token.expired() || !*token.lock()) {
                    return;
                }
                merge(std::move(results->first), std::move(results->second), sequence, fullScan);
            };
        });
}

void Catalog::fileEvents(std::span<const FileEvent> events) {
    std::vector<std::filesystem::path> files;
    const auto add = [&](const std::filesystem::path& file) {
        if (std::find(files.begin(), files.end(), file) == files.end()) {
            files.push_back(file);
        }
    };
    for (const FileEvent& event : events) {
        if (locate(event.path)) {
            add(event.path);
            continue;
        }
        if (!insideContent(event.path, roots.contentRoot)) {
            continue;
        }
        // A picture or map: the documents that use it are indexed again (missing file, thumbnail key).
        const std::string relative = contentRelative(event.path, roots.contentRoot);
        for (const std::string& user : dependents(fileResource(relative))) {
            if (const CatalogEntry* entry = find(user)) {
                add(entry->path);
            }
        }
    }
    if (!files.empty()) {
        submitIndex(std::move(files), false);
    }
}

void Catalog::merge(std::vector<CatalogEntry> indexed, std::vector<std::string> gone, std::uint64_t sequence,
                    bool fullScan) {
    --outstanding;
    std::set<std::string> seen;
    for (CatalogEntry& entry : indexed) {
        seen.insert(entry.relativePath);
        std::uint64_t& last = applied[entry.relativePath];
        if (last > sequence) {
            continue; // a newer index of this file is already in
        }
        last = sequence;
        const auto found = std::find_if(list.begin(), list.end(), [&](const CatalogEntry& e) {
            return e.relativePath == entry.relativePath;
        });
        if (found != list.end()) {
            *found = std::move(entry);
        } else {
            list.push_back(std::move(entry));
        }
    }
    const auto drop = [&](const CatalogEntry& e) {
        const auto last = applied.find(e.relativePath);
        const bool older = last == applied.end() || last->second <= sequence;
        const bool vanished = std::find(gone.begin(), gone.end(), e.relativePath) != gone.end();
        return older && (vanished || (fullScan && !seen.contains(e.relativePath)));
    };
    list.erase(std::remove_if(list.begin(), list.end(), drop), list.end());
    for (const std::string& path : gone) {
        applied[path] = std::max(applied[path], sequence);
    }
    std::sort(list.begin(), list.end(),
              [](const CatalogEntry& a, const CatalogEntry& b) { return a.relativePath < b.relativePath; });
    relink();
    ++changes;
}

void Catalog::relink() {
    std::map<std::pair<DocumentKind, std::string>, std::vector<std::string>> byId;
    std::set<std::string> effects;
    for (const CatalogEntry& e : list) {
        if (!e.isTemplate && !e.id.empty()) {
            byId[{e.kind, e.id}].push_back(e.relativePath);
            if (e.kind == DocumentKind::Effect) {
                effects.insert(e.id);
            }
        }
    }
    users.clear();
    for (CatalogEntry& e : list) {
        e.duplicateOf.clear();
        e.missingEffects.clear();
        if (e.isTemplate) {
            continue;
        }
        if (!e.id.empty()) {
            for (const std::string& other : byId[{e.kind, e.id}]) {
                if (other != e.relativePath) {
                    e.duplicateOf.push_back(other);
                }
            }
        }
        for (const std::string& id : e.effects) {
            if (!effects.contains(id)) {
                e.missingEffects.push_back(id);
            }
            users[effectResource(id)].push_back(e.relativePath);
        }
        for (const std::string& file : e.files) {
            users[fileResource(file)].push_back(e.relativePath);
        }
    }
}

const CatalogEntry* Catalog::find(std::string_view relativePath) const {
    for (const CatalogEntry& e : list) {
        if (e.relativePath == relativePath) {
            return &e;
        }
    }
    return nullptr;
}

const CatalogEntry* Catalog::findEffect(std::string_view id) const {
    for (const CatalogEntry& e : list) {
        if (e.kind == DocumentKind::Effect && !e.isTemplate && e.id == id) {
            return &e;
        }
    }
    return nullptr;
}

std::vector<const CatalogEntry*> Catalog::search(const CatalogQuery& query) const {
    const std::string text = lowered(query.text);
    const auto matches = [&](const CatalogEntry& e) {
        if ((e.isTemplate && !query.includeTemplates) || (query.kind && e.kind != *query.kind) ||
            (query.brokenReferencesOnly && !e.brokenReferences())) {
            return false;
        }
        if (text.empty()) {
            return true;
        }
        if (lowered(e.name).find(text) != std::string::npos ||
            lowered(e.id).find(text) != std::string::npos) {
            return true;
        }
        return std::any_of(e.tags.begin(), e.tags.end(), [&](const std::string& tag) {
            return lowered(tag).find(text) != std::string::npos;
        });
    };
    std::vector<const CatalogEntry*> found;
    if (query.recent) {
        for (const std::string& path : *query.recent) {
            if (const CatalogEntry* e = find(path); e && matches(*e)) {
                found.push_back(e);
            }
        }
        return found;
    }
    for (const CatalogEntry& e : list) {
        if (matches(e)) {
            found.push_back(&e);
        }
    }
    return found;
}

std::set<std::string> Catalog::effectIds() const {
    std::set<std::string> ids;
    for (const CatalogEntry& e : list) {
        if (e.kind == DocumentKind::Effect && !e.isTemplate && !e.id.empty()) {
            ids.insert(e.id);
        }
    }
    return ids;
}

std::string Catalog::fileResource(std::string_view relativePath) {
    return "file:" + std::string(relativePath);
}

std::string Catalog::effectResource(std::string_view id) {
    return "effect:" + std::string(id);
}

std::vector<std::string> Catalog::dependents(std::string_view resource) const {
    const auto found = users.find(resource);
    if (found == users.end()) {
        return {};
    }
    std::vector<std::string> paths = found->second;
    std::sort(paths.begin(), paths.end());
    paths.erase(std::unique(paths.begin(), paths.end()), paths.end());
    return paths;
}

std::filesystem::path Catalog::thumbnailPath(const CatalogEntry& entry) const {
    if (thumbnails.empty()) {
        return {};
    }
    const std::string stem =
        entry.id.empty() ? std::filesystem::path(entry.relativePath).stem().string() : entry.id;
    return thumbnails / (stem + "-" + hashText(entry.thumbnailKey) + ".png");
}

void Catalog::thumbnailWritten(std::string_view relativePath) {
    for (CatalogEntry& e : list) {
        if (e.relativePath == relativePath) {
            e.thumbnail = true;
            ++changes;
        }
    }
}
} // namespace michelsonMorley
