/// @file
/// @brief Files of the documents: normal paths, paths relative to the content root, whole-file reads and the
/// safe replacement of a file (a temporary beside it, then a rename).
/// @details Documents keep absolute paths only in memory; whatever is written into a document, a report or
/// diagnostics is relative to the content root (`assets/`), written with forward slashes. A path outside
/// the content root is shown as `<outside content>/<file name>` so that no private folder leaks out.
///
/// The safe replacement never leaves a half-written target: the bytes go to a temporary file in the same
/// folder (same file system, so the rename is atomic), the target's revision is checked once more right
/// before the rename, and on any failure the temporary file is removed and the target is untouched.
/// All functions are safe to call from any thread (they share no state); they are called from the job
/// thread by the document store.
///
/// @code
///   using namespace michelsonMorley;
///   std::filesystem::path file = normalPath("assets/effects/../effects/explosion.json");
///   std::string shown = contentRelative(file, contentRoot);             // "effects/explosion.json"
///   ReadResult disk = readWholeFile(file);                              // bytes + hash, or why not
///   WriteResult w = replaceFile(file, text, disk.hash);                 // refuses when the disk moved on
///   if (w.status == WriteStatus::Conflict) { ... show the conflict ... }
/// @endcode
#pragma once
#include "studio/hashing.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace michelsonMorley {
/// @brief The three kinds of text document the workbench edits.
enum class DocumentKind {
    Effect,  ///< An Aether effect (`prkos.aether.effect/1`), `assets/effects/*.json`.
    Scene,   ///< A preview scene (`michelson-morley.scene/1`), `*.scene.json`.
    Profile, ///< A quality preset (`michelson-morley.profile/1`), `*.profile.json`.
};
/// @return "effect", "scene" or "profile".
std::string_view kindName(DocumentKind kind);
/// @return The kind a file name says: `*.scene.json` a scene, `*.profile.json` a profile, else an effect.
DocumentKind kindOfFile(const std::filesystem::path& file);
/// @return The schema string this build reads for a kind ("prkos.aether.effect/1", ...).
std::string_view schemaOf(DocumentKind kind);

/// @return The path made absolute and lexically normal (no `.`, `..` or doubled separators). Symbolic links
/// are not resolved, so the same spelling always gives the same key.
std::filesystem::path normalPath(const std::filesystem::path& path);
/// @return `file` relative to `contentRoot` with forward slashes ("effects/explosion.json"), or
/// "<outside content>/<file name>" when it is not below the root. Never an absolute path.
std::string contentRelative(const std::filesystem::path& file, const std::filesystem::path& contentRoot);
/// @return Whether `file` lies below `contentRoot` (both normalised first).
bool insideContent(const std::filesystem::path& file, const std::filesystem::path& contentRoot);

/// @brief A whole file read at once.
struct ReadResult {
    bool exists = false;  ///< The file was there (false also when it could not be opened).
    bool ok = false;      ///< All bytes were read.
    std::string bytes;    ///< The content (UTF-8 for documents; any bytes for pictures).
    ContentHash hash = 0; ///< contentHash(bytes) when ok.
    std::string error;    ///< Why not, for people; empty when ok.
};
/// @return The file's bytes and revision. A missing file is `exists == false`, not an error.
ReadResult readWholeFile(const std::filesystem::path& file);

/// @brief What became of a safe replacement.
enum class WriteStatus {
    Written,  ///< The target now holds the bytes.
    Conflict, ///< The target's revision was not the expected one: nothing was written.
    Failed,   ///< Writing or renaming failed: the target is as it was, the temporary file is gone.
};
struct WriteResult {
    WriteStatus status = WriteStatus::Failed;
    ContentHash diskHash = 0; ///< Conflict: the revision found on disk (0 with diskExists false).
    bool diskExists = false;  ///< Conflict: whether the target existed.
    std::string error;        ///< Failed or Conflict: what happened, for people.
};
/// @brief Write `bytes` to `target` through a temporary file beside it and a rename over it.
/// @param expected The revision the target must still have (checked before writing and again right before
/// the rename); `std::nullopt` means the target must not exist (a new document).
/// @note Creates missing parent folders. Never leaves the temporary file behind.
WriteResult replaceFile(const std::filesystem::path& target, std::string_view bytes,
                        std::optional<ContentHash> expected);
/// @brief Write a file of our own (drafts, the session) without a revision check: temporary + rename.
/// @return Empty on success, else what went wrong.
std::string writeOwnFile(const std::filesystem::path& target, std::string_view bytes);

/// @return The hash as 16 lower-case hex digits: how revisions appear in file names and reports.
std::string hashText(ContentHash hash);
} // namespace michelsonMorley
