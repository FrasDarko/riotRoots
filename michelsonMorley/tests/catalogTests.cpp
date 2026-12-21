// Tests of the library: statuses (valid, problems, duplicate id, missing picture, missing effect, read only,
// unreadable), derived tags, search, the reverse index and the thumbnail key.
#include "studio/catalog.hpp"
#include "tests/studioFixtures.hpp"

#include <algorithm>

using namespace michelsonMorley;
using namespace michelsonMorley::testing;

namespace {
bool has(const CatalogEntry& e, EntryStatus status) {
    const std::vector<EntryStatus> all = e.statuses();
    return std::find(all.begin(), all.end(), status) != all.end();
}

bool hasTag(const CatalogEntry& e, const std::string& tag) {
    return std::find(e.tags.begin(), e.tags.end(), tag) != e.tags.end();
}

/// Content with every kind of trouble the library shows.
std::filesystem::path troubledContent() {
    const std::filesystem::path root =
        contentWithFixtures(); // sparks, explosion (no fireball.png), lamp-beam
    const std::string alpha = R"({"schema": "prkos.aether.effect/1", "id": "alpha", "name": "Alpha",
 "emitters": [{"id": "a", "duration": 1, "loop": true, "rate": 5}]}
)";
    writeText(root / "effects/alpha.json", alpha);
    writeText(root / "effects/alpha-again.json", replaced(alpha, "\"Alpha\"", "\"Alpha again\""));
    writeText(root / "effects/caller.json", R"({"schema": "prkos.aether.effect/1", "id": "caller",
 "emitters": [{"id": "a", "bursts": [{"at": 0, "count": 1}],
   "events": [{"on": "death", "effect": "nope"}, {"on": "death", "effect": "sparks"}]}]}
)");
    writeText(root / "effects/future.json", readText(aetherFixtures() / "invalid/schema.json"));
    writeText(root / "effects/broken.json", "{\"schema\": \"prkos.aether.effect/1\", \"id\": ");
    writeText(root / "effects/sparks-broken.json",
              replaced(readText(aetherFixtures() / "invalid/sparks-broken.json"), "\"id\": \"sparks\"",
                       "\"id\": \"sparks-broken\""));
    writeText(root / "michelsonMorley/scenes/room.scene.json",
              R"({"schema": "michelson-morley.scene/1", "id": "room", "name": "Room",
 "instances": [{"effect": "explosion"}, {"effect": "ghost"}]}
)");
    writeText(root / "michelsonMorley/templates/alpha.json", alpha);
    return root;
}

struct Library {
    std::filesystem::path root = troubledContent();
    JobQueue jobs{JobQueue::Mode::Manual};
    Catalog catalog{CatalogRoots{root}, jobs, {}, scratchFolder() / "local" / "thumbnails"};

    void settle() {
        jobs.waitIdle();
        jobs.drain();
    }
    const CatalogEntry& entry(const std::string& relative) const {
        const CatalogEntry* e = catalog.find(relative);
        require(e != nullptr, "the library lists " + relative);
        return *e;
    }
};
} // namespace

MM_TEST(catalogStatuses) {
    Library lib;
    lib.catalog.rescan();
    require(lib.catalog.scanning(), "the scan runs as a job");
    lib.settle();
    require(!lib.catalog.scanning(), "and its result is merged by drain");

    const CatalogEntry& sparks = lib.entry("effects/sparks.json");
    require(sparks.valid() && sparks.id == "sparks" && sparks.name == "Sparks from a grinding wheel" &&
                sparks.kind == DocumentKind::Effect &&
                sparks.revision == contentHash(readText(lib.root / "effects/sparks.json")),
            "a valid effect with its id, name and revision");
    require(has(lib.entry("effects/sparks-broken.json"), EntryStatus::Problems) &&
                lib.entry("effects/sparks-broken.json").problemCount > 0,
            "Aether's problems are counted");
    const CatalogEntry& alpha = lib.entry("effects/alpha.json");
    require(has(alpha, EntryStatus::DuplicateId) &&
                alpha.duplicateOf == std::vector<std::string>{"effects/alpha-again.json"} &&
                lib.entry("effects/alpha-again.json").duplicateOf ==
                    std::vector<std::string>{"effects/alpha.json"},
            "a duplicated id shows the other path on both, and the template takes no part");
    const CatalogEntry& explosion = lib.entry("effects/explosion.json");
    require(has(explosion, EntryStatus::MissingFile) &&
                explosion.missingFiles == std::vector<std::string>{"effects/textures/fireball.png"},
            "a missing picture");
    const CatalogEntry& caller = lib.entry("effects/caller.json");
    require(has(caller, EntryStatus::MissingEffect) &&
                caller.missingEffects == std::vector<std::string>{"nope"},
            "a missing referenced effect; the existing one is fine");
    require(has(lib.entry("effects/future.json"), EntryStatus::ReadOnly) &&
                lib.entry("effects/future.json").readOnlyReason.find("newer") != std::string::npos,
            "another schema version is read only");
    require(has(lib.entry("effects/broken.json"), EntryStatus::Unreadable) &&
                lib.entry("effects/broken.json").unreadable.find("not JSON") == 0,
            "a file that is not JSON is unreadable");
    const CatalogEntry& room = lib.entry("michelsonMorley/scenes/room.scene.json");
    require(room.kind == DocumentKind::Scene && room.missingEffects == std::vector<std::string>{"ghost"},
            "a scene playing an effect that does not exist");
    const CatalogEntry& templ = lib.entry("michelsonMorley/templates/alpha.json");
    require(templ.isTemplate && templ.duplicateOf.empty() && templ.valid(), "templates are listed apart");
    require(lib.catalog.findEffect("alpha")->relativePath == "effects/alpha-again.json" &&
                !lib.catalog.effectIds().contains("nope") && lib.catalog.effectIds().contains("lamp-beam"),
            "effects by id (the first by path when duplicated), templates excluded");
}

MM_TEST(catalogTagsSearchAndDependents) {
    Library lib;
    lib.catalog.rescan();
    lib.settle();
    const CatalogEntry& explosion = lib.entry("effects/explosion.json");
    for (const char* tag : {"light", "medium", "flipbook", "events"}) {
        require(hasTag(explosion, tag), std::string("the explosion is tagged ") + tag);
    }
    require(!hasTag(explosion, "loop") && hasTag(lib.entry("effects/alpha.json"), "loop") &&
                hasTag(lib.entry("effects/lamp.json"), "light") &&
                hasTag(lib.entry("effects/sparks.json"), "light"),
            "tags are derived from the definition (lights, emission, loops)");

    const auto paths = [](const std::vector<const CatalogEntry*>& found) {
        std::vector<std::string> out;
        for (const CatalogEntry* e : found) {
            out.push_back(e->relativePath);
        }
        return out;
    };
    require(paths(lib.catalog.search({.text = "GRINDING"})) ==
                std::vector<std::string>{"effects/sparks.json"},
            "search by name, case-insensitive");
    require(paths(lib.catalog.search({.text = "flipbook"})) ==
                std::vector<std::string>{"effects/explosion.json"},
            "and by tag");
    require(paths(lib.catalog.search({.kind = DocumentKind::Scene})) ==
                std::vector<std::string>{"michelsonMorley/scenes/room.scene.json"},
            "by kind");
    const std::vector<std::string> broken = paths(lib.catalog.search({.brokenReferencesOnly = true}));
    require(broken == std::vector<std::string>{"effects/alpha-again.json", "effects/alpha.json",
                                               "effects/caller.json", "effects/explosion.json",
                                               "michelsonMorley/scenes/room.scene.json"},
            "only broken references");
    const std::vector<std::string> recent{"effects/lamp.json", "effects/sparks.json"};
    require(paths(lib.catalog.search({.recent = &recent})) == recent, "the recent files, in their order");
    require(paths(lib.catalog.search({.text = "alpha", .includeTemplates = true})).size() == 3,
            "templates on request");

    require(lib.catalog.dependents(Catalog::fileResource("effects/textures/fireball.png")) ==
                std::vector<std::string>{"effects/explosion.json"},
            "who uses a picture");
    require(lib.catalog.dependents(Catalog::effectResource("explosion")) ==
                std::vector<std::string>{"michelsonMorley/scenes/room.scene.json"},
            "who plays an effect");
    require(lib.catalog.dependents(Catalog::effectResource("sparks")) ==
                std::vector<std::string>{"effects/caller.json"},
            "who starts an effect");
}

MM_TEST(catalogFollowsFilesAndPictures) {
    Library lib;
    lib.catalog.rescan();
    lib.settle();
    const std::uint64_t key = lib.entry("effects/explosion.json").thumbnailKey;
    const std::filesystem::path thumbnail = lib.catalog.thumbnailPath(lib.entry("effects/explosion.json"));
    require(!thumbnail.empty() && !lib.entry("effects/explosion.json").thumbnail, "no thumbnail yet");
    require(!insideContent(thumbnail, lib.root), "thumbnails are kept outside the content");

    // The picture appears: the effect that uses it is indexed again; its key follows the picture's bytes.
    const std::filesystem::path picture = lib.root / "effects/textures/fireball.png";
    writeText(picture, "first bytes");
    FileEvent added = changedTo(picture, "first bytes");
    added.change = FileEvent::Change::Added;
    lib.catalog.fileEvents({&added, 1});
    lib.settle();
    const std::uint64_t first = lib.entry("effects/explosion.json").thumbnailKey;
    require(lib.entry("effects/explosion.json").missingFiles.empty() && first != key,
            "the picture is found and the thumbnail key changes");
    writeText(lib.catalog.thumbnailPath(lib.entry("effects/explosion.json")), "png"); // the app's picture
    lib.catalog.thumbnailWritten("effects/explosion.json");
    require(lib.entry("effects/explosion.json").thumbnail, "the thumbnail of this key exists");
    writeText(picture, "other bytes");
    const FileEvent changed = changedTo(picture, "other bytes");
    lib.catalog.fileEvents({&changed, 1});
    lib.settle();
    require(lib.entry("effects/explosion.json").thumbnailKey != first &&
                !lib.entry("effects/explosion.json").thumbnail,
            "new picture bytes: a new key, the old thumbnail no longer applies");

    // A document is added, changed and removed.
    const std::uint64_t serial = lib.catalog.serial();
    writeText(lib.root / "effects/nope.json",
              R"({"schema": "prkos.aether.effect/1", "id": "nope", "emitters": [{"id": "a", "rate": 1}]})");
    FileEvent created = changedTo(lib.root / "effects/nope.json", "");
    created.change = FileEvent::Change::Added;
    lib.catalog.fileEvents({&created, 1});
    lib.settle();
    require(lib.catalog.serial() > serial && lib.entry("effects/nope.json").valid(),
            "a new effect is listed");
    require(lib.entry("effects/caller.json").missingEffects.empty(),
            "and the reference to it is no longer missing");
    std::filesystem::remove(lib.root / "effects/alpha-again.json");
    const FileEvent removed{
        normalPath(lib.root / "effects/alpha-again.json"), FileEvent::Change::Removed, false, 0, {}, false};
    lib.catalog.fileEvents({&removed, 1});
    lib.settle();
    require(!lib.catalog.find("effects/alpha-again.json") && lib.entry("effects/alpha.json").valid(),
            "a removed duplicate leaves the other valid");
}

MM_TEST(catalogReadsMembersOfAnyType) {
    Library lib;
    writeText(lib.root / "effects/odd.json", R"({"schema": "prkos.aether.effect/1", "id": 7, "name": ["x"],
 "textures": [{"columns": "4", "rows": 2.5}],
 "emitters": [{"id": "a", "loop": 1, "particle": 3, "render": {"kind": 2}}]}
)");
    lib.catalog.rescan();
    lib.settle();
    require(lib.catalog.find("effects/sparks.json") != nullptr, "one odd file does not drop the scan");
    require(!lib.entry("effects/odd.json").valid(), "the odd file is listed with its problems");
}
