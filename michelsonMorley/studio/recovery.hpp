/// @file
/// @brief Recovery drafts: copies of working texts kept in the user's local folder, so that a crash, a
/// conflict or a Load External never loses work (13.1).
/// @details A draft holds the working text and the base revision it was made from (text and hash), so it
/// can be opened later as its own working copy and compared with what is on disk now: the store opens
/// it with the draft's base as base revision, and if the disk moved on since, the usual conflict and its
/// three-way diff appear.
///
/// Kinds of draft by `reason`:
/// - `periodic`: written every ~30 s for each modified document; one per document (overwritten), and
///   removed after that document is saved successfully (`removeStale`) — the only draft removed by itself.
/// - `conflict`, `load-external`: written when an external change meets local edits, and before Load
///   External replaces the working text; one per distinct text, kept until the user discards it.
/// - `draft`: Save Draft of an effect whose errors forbid a real save.
///
/// Save Local Copy writes the plain working text below `folder()/copies/`, so it opens in any editor.
/// Drafts live in the app's local folder (`SDL_GetPrefPath` on the app side), never in the content. The
/// functions keep no state and are safe to call from the job thread.
///
/// @code
///   using namespace michelsonMorley;
///   Recovery recovery(localFolder / "drafts");
///   for (const Draft& d : recovery.list()) { offer(d.relativePath, d.reason, d.savedAtSeconds); }
///   DocumentId copy = store.openDraft(draft);      // a separate working copy, "(recovered)"
///   recovery.discard(draft);                       // when the user is done with it
/// @endcode
#pragma once
#include "studio/document.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace michelsonMorley {
struct Draft {
    std::filesystem::path file; ///< Where the draft is stored (set by write and list).
    DocumentKind kind = DocumentKind::Effect;
    std::string relativePath; ///< Of the document, relative to the content root.
    std::string reason = "periodic";
    Revision base;                   ///< The base revision the working text was made from.
    std::string text;                ///< The working text.
    std::int64_t savedAtSeconds = 0; ///< When it was written: seconds since 1970-01-01 UTC.
    /// A periodic draft of a recovered copy: kept apart from the periodic draft of its original, which has
    /// the same relative path (set by the store; not stored in the file, whose name says it).
    bool recoveredCopy = false;
};

class Recovery {
public:
    explicit Recovery(std::filesystem::path draftsFolder) : root(std::move(draftsFolder)) {}

    const std::filesystem::path& folder() const {
        return root;
    }
    /// @return Where `draft` is written: one file per document for periodic drafts, else one per text.
    std::filesystem::path draftPath(const Draft& draft) const;
    /// @brief Write a draft (temporary file and rename); stamps the time and sets `draft.file`.
    /// @return Empty on success, else what went wrong.
    std::string write(Draft& draft) const;
    /// @return Every draft in the folder, by relative path, newest first within one path. Unreadable files
    /// are skipped.
    std::vector<Draft> list() const;
    /// @brief After a successful save: remove that document's periodic draft (and nothing else); the
    /// recovered copy's own when `recoveredCopy`.
    void removeStale(std::string_view relativePath, bool recoveredCopy = false) const;
    /// @brief Remove one draft. @return Whether it was there.
    bool discard(const Draft& draft) const;
    /// @return Where Save Local Copy puts a text: below folder()/copies/, named after the document and the
    /// text's hash ("explosion-1a2b3c4d.json").
    std::filesystem::path copyPath(std::string_view relativePath, std::string_view text) const;
    /// @brief Save Local Copy: the plain text at copyPath(). @return Empty on success, else what went wrong;
    /// `written` gets the file.
    std::string writeCopy(std::string_view relativePath, std::string_view text,
                          std::filesystem::path* written = nullptr) const;

    /// @return The draft as JSON (`michelson-morley.draft/1`).
    static std::string encode(const Draft& draft);
    /// @return The draft, or nothing with `error` filled.
    static std::optional<Draft> decode(std::string_view text, std::string* error = nullptr);

private:
    std::filesystem::path root;
};
} // namespace michelsonMorley
