/// @file
/// @brief The library: every effect, preview scene and quality profile below the content root, with derived
/// tags, statuses, search, the reverse index of dependencies and the keys of thumbnails (02.1).
/// @details Scanning reads and validates files on the job thread (`rescan`, and per file after watcher
/// events); `drain` of the job queue merges the results, so the UI thread only reads entries. Each entry
/// has the document's kind, id, name and relative path, its revision, and:
///
/// - **derived tags**: the format has no tags field and unknown fields are errors, so tags are computed
///   from what the definition contains (`light`, `medium`, `flipbook`, `events`, `trail`, `beam`, `loop`)
///   and labelled as derived (`derivedTagsNote`);
/// - **statuses**: valid, problems (Aether's count), duplicate id (with the other paths), missing picture or
///   map file, missing referenced effect, read only (another schema), unreadable;
/// - the pictures and effects it uses: the reverse index `dependents("file:effects/textures/fire.png")`
///   or `dependents("effect:explosion")` lists the documents a change would touch;
/// - a **thumbnail key**: the hash of the effect's revision and of its pictures' contents. The app writes
///   a picture from a preview it already ran to `thumbnailPath(entry)` and calls `thumbnailWritten`; the
///   catalog never runs a simulation per row.
///
/// Templates (`michelsonMorley/templates/*.json`) are listed with `isTemplate` and take no part in
/// duplicate ids or dependencies. UI thread for everything but the jobs it submits.
///
/// @code
///   using namespace michelsonMorley;
///   Catalog catalog({contentRoot}, jobs, images, localFolder / "thumbnails");
///   catalog.watchWith(watcher);                   // new and removed files, and pictures
///   catalog.rescan();                             // results arrive with jobs.drain()
///   for (const CatalogEntry* e : catalog.search({.text = "fire", .kind = DocumentKind::Effect})) {
///       row(e->name, e->id, e->relativePath, e->tags, statusName(e->statuses().front()));
///   }
///   std::vector<std::string> users = catalog.dependents(Catalog::fileResource("effects/textures/fire.png"));
/// @endcode
#pragma once
#include "studio/document.hpp"
#include "studio/fileWatch.hpp"
#include "studio/jobs.hpp"

#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace michelsonMorley {
/// @brief Where the content is, relative to the content root.
struct CatalogRoots {
    std::filesystem::path contentRoot;
    std::vector<std::string> effectFolders{"effects"};
    std::vector<std::string> sceneFolders{"michelsonMorley/scenes"};
    std::vector<std::string> profileFolders{"michelsonMorley/profiles"};
    std::string templateFolder = "michelsonMorley/templates";
    std::vector<std::string> pictureFolders{"effects/textures"}; ///< Watched for changed pictures.
};

enum class EntryStatus { Valid, Problems, DuplicateId, MissingFile, MissingEffect, ReadOnly, Unreadable };
/// @return "valid", "problems", "duplicate id", "missing file", "missing effect", "read only", "unreadable".
const char* statusName(EntryStatus status);
/// The label every derived tag carries in the UI.
inline constexpr const char* derivedTagsNote = "derived from the definition (the format has no tags field)";

struct CatalogEntry {
    DocumentKind kind = DocumentKind::Effect;
    bool isTemplate = false;
    std::string id;
    std::string name;
    std::string relativePath;
    std::filesystem::path path; ///< Absolute, in memory only.
    ContentHash revision = 0;
    std::vector<std::string> tags;     ///< Derived (see derivedTagsNote).
    std::size_t problemCount = 0;      ///< Errors Aether (or the scene's own checks) found.
    std::vector<std::string> problems; ///< The first few, for a tooltip.
    std::string readOnlyReason;        ///< Another schema version.
    std::string unreadable;            ///< Why the file could not be read or is not JSON.
    std::vector<std::string> files;    ///< Pictures and maps it uses (relative).
    std::vector<std::string> missingFiles;
    std::vector<std::string> effects; ///< Effects it starts (effects) or plays (scenes), by id.
    std::vector<std::string> missingEffects;
    std::vector<std::string> duplicateOf; ///< Other documents of the same kind with the same id.
    std::uint64_t thumbnailKey = 0;       ///< Revision of the effect and of its pictures.
    bool thumbnail = false;               ///< A thumbnail for this key exists.

    /// @return Every status that applies (Valid alone when nothing is wrong).
    std::vector<EntryStatus> statuses() const;
    bool valid() const;
    /// @return Missing pictures, missing effects or duplicate ids.
    bool brokenReferences() const;
};

struct CatalogQuery {
    std::string text{};                 ///< Matches name, id or a tag (case-insensitive part); empty: all.
    std::optional<DocumentKind> kind{}; ///< Only this kind.
    bool brokenReferencesOnly = false;  ///< Only entries with broken references.
    /// Only these relative paths, in this order (the session's recent files); null: no such filter.
    const std::vector<std::string>* recent = nullptr;
    bool includeTemplates = false;
};

class Catalog {
public:
    /// @param jobs Borrowed; must outlive the catalog.
    /// @param images The app's picture probe (thread-safe), or empty (sizes unchecked).
    /// @param thumbnailFolder The local folder of thumbnails (never the content); empty: none.
    Catalog(CatalogRoots roots, JobQueue& jobs, prkos::aether::ImageProbe images = {},
            std::filesystem::path thumbnailFolder = {});
    ~Catalog();
    Catalog(const Catalog&) = delete;
    Catalog& operator=(const Catalog&) = delete;

    /// @brief Watch the content folders (documents and pictures) with `watcher` (borrowed, must outlive
    /// the catalog; the app forwards its events to fileEvents()).
    void watchWith(FileWatcher& watcher);
    /// @brief Scan every content folder again (a job).
    void rescan();
    /// @return Whether a scan or a re-index is out.
    bool scanning() const {
        return outstanding > 0;
    }
    /// @brief Re-index documents that changed, appeared or vanished, and those whose pictures changed.
    void fileEvents(std::span<const FileEvent> events);

    const std::vector<CatalogEntry>& entries() const {
        return list;
    }
    const CatalogEntry* find(std::string_view relativePath) const;
    /// @return The effect (not a template) with this id; the first by path when the id is duplicated.
    const CatalogEntry* findEffect(std::string_view id) const;
    std::vector<const CatalogEntry*> search(const CatalogQuery& query) const;
    /// @return Ids of all effects (templates excluded).
    std::set<std::string> effectIds() const;

    /// @return The resource key of a picture or map: "file:<relative path>".
    static std::string fileResource(std::string_view relativePath);
    /// @return The resource key of an effect: "effect:<id>".
    static std::string effectResource(std::string_view id);
    /// @return Relative paths of the documents that use a resource, sorted.
    std::vector<std::string> dependents(std::string_view resource) const;

    /// @return Where the thumbnail of an entry's current key is (the app writes it), or empty without a
    /// thumbnail folder.
    std::filesystem::path thumbnailPath(const CatalogEntry& entry) const;
    /// @brief The app wrote the thumbnail of this entry's current key.
    void thumbnailWritten(std::string_view relativePath);

    /// @return Grows with every change of the entries (for panels that cache rows).
    std::uint64_t serial() const {
        return changes;
    }
    /// @brief Index one file as a scan would (exposed for tests and the store). Thread-safe.
    static CatalogEntry indexFile(const std::filesystem::path& file, const std::string& relativePath,
                                  DocumentKind kind, bool isTemplate, const ReadResult& read,
                                  const std::filesystem::path& contentRoot,
                                  const prkos::aether::ImageProbe& images,
                                  const std::filesystem::path& thumbnailFolder);

private:
    struct Location {
        DocumentKind kind;
        bool isTemplate;
    };
    /// @return Kind and template flag of a file below the content root, or nothing when it is not content.
    std::optional<Location> locate(const std::filesystem::path& file) const;
    void submitIndex(std::vector<std::filesystem::path> files, bool fullScan);
    void merge(std::vector<CatalogEntry> indexed, std::vector<std::string> gone, std::uint64_t sequence,
               bool fullScan);
    void relink();

    CatalogRoots roots;
    JobQueue& jobs;
    prkos::aether::ImageProbe images;
    std::filesystem::path thumbnails;
    FileWatcher* watcher = nullptr;
    std::vector<CatalogEntry> list;
    std::map<std::string, std::vector<std::string>, std::less<>> users; ///< resource -> relative paths
    std::map<std::string, std::uint64_t, std::less<>> applied;          ///< relative path -> sequence
    std::uint64_t sequences = 0;
    std::uint64_t changes = 0;
    int outstanding = 0;
    std::shared_ptr<bool> alive = std::make_shared<bool>(true); ///< Completions after destruction do nothing.
};
} // namespace michelsonMorley
