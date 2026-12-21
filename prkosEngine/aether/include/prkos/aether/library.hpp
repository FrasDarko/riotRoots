/// @file
/// @brief Loading, validating and replacing effect definitions while the game runs.
/// @details The one validator of the format: the runtime, the command-line `aether-validate` an AI tool
/// calls from the editor, and MichelsonMorley later, all use `parseEffect` and `EffectLibrary`. A
/// definition is data and runs no code.
///
/// Replacing works in two steps so that a frame never sees half a change. `stage` parses and validates a new
/// text at once and keeps it aside; the active version stays as it is. `commit`, called at a frame boundary
/// (`Aether::beginFrame` does it), makes the staged versions active. A text with problems is refused as a
/// whole: the last good version stays active, and `rejection` says why until a good version arrives. A
/// broken effect never stops the others.
///
/// @code
///   using namespace prkos::aether;
///   EffectLibrary library(assetRoot);
///   for (const StageReport& r : library.stageFolder(assetRoot / "effects")) {
///       for (const Problem& p : r.problems) { log(p.text()); }   // "spark /emitters/0/rate: got -3, ..."
///   }
///   library.commit();
///   // later, when a file changed (there is no file watcher: the tool or a key calls this):
///   library.stageFile(assetRoot / "effects/spark.json");   // takes effect at the next frame
/// @endcode
#pragma once
#include "prkos/aether/definition.hpp"
#include "prkos/aether/types.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace prkos::aether {
/// @brief One thing wrong with a definition, precise enough for a person or a tool to fix it.
struct Problem {
    std::string effect;   ///< The effect's id, or its source name when the id itself is missing.
    std::string path;     ///< JSON pointer of the field, for example "/emitters/0/particle/lifetime".
    std::string received; ///< What was there, shortened.
    std::string expected; ///< What would have been right.
    /// @return "<effect> <path>: got <received>, expected <expected>".
    std::string text() const;
};

/// @brief Pixel size of an image below the asset folder, or nothing when it is missing or unreadable.
/// The renderer side provides it (decoding images is not this layer's business); without it the loader
/// checks grids but not pixel sizes, and says so in `StageReport::unchecked`.
using ImageProbe = std::function<std::optional<GridSize>(const std::string& assetPath)>;

/// @brief Parse and validate one effect on its own: no other effect is looked at.
/// @return The definition, or null with at least one problem. Never throws for bad input.
struct ParseResult {
    std::shared_ptr<const EffectDefinition> definition;
    std::vector<Problem> problems;
    std::vector<std::string> unchecked; ///< Checks that could not run (no image probe), for the report.
    bool ok() const {
        return definition != nullptr;
    }
};
ParseResult parseEffect(std::string_view json, std::string_view sourceName, const ImageProbe& images = {});

/// @brief What became of one staged text.
struct StageReport {
    std::string effect;    ///< Id, when it could be read.
    std::string source;    ///< File or name it came from.
    bool accepted = false; ///< Valid: it becomes active at the next commit.
    std::vector<Problem> problems;
    std::vector<std::string> unchecked;
};

/// @brief An effect whose active version changed at a commit.
struct Replacement {
    std::string effect;
    std::shared_ptr<const EffectDefinition> previous; ///< Null for a new effect.
    std::shared_ptr<const EffectDefinition> next;
    bool sameLayout = false; ///< Playing instances switch to `next`; otherwise they finish with `previous`.
};

/// @brief All effects a program knows, by id, with their staged and refused versions.
/// @note Not thread-safe. Owned by the thread that runs Aether's frames; tools stage through that thread.
class EffectLibrary {
public:
    explicit EffectLibrary(std::filesystem::path assetRoot = {}, ImageProbe images = {});

    /// @brief Validate a text and keep it for the next commit. References to other effects must name an
    /// effect that is active or staged, and no chain of events may lead back to where it began.
    StageReport stage(std::string_view json, std::string_view sourceName);
    /// @brief Read a file (UTF-8) and stage it. A missing file is a problem of that file only.
    StageReport stageFile(const std::filesystem::path& file);
    /// @brief Stage every `*.json` file below a folder, in name order.
    std::vector<StageReport> stageFolder(const std::filesystem::path& folder);
    /// @brief Make staged versions active. @return What changed, for the instances that play them.
    std::vector<Replacement> commit();

    /// @return The active version, or null.
    std::shared_ptr<const EffectDefinition> find(std::string_view id) const;
    /// @return Why the last text for this id was refused; empty once a good version was staged after it.
    std::span<const Problem> rejection(std::string_view id) const;
    /// @return Ids of all active effects, sorted.
    std::vector<std::string> ids() const;
    /// @return How many times the id's active version was replaced (0 for the first).
    std::uint64_t revision(std::string_view id) const;
    /// @return Whether anything is staged and not yet committed.
    bool pending() const {
        return !staged.empty();
    }

private:
    /// @return The version of an id as the next commit will see it: staged, else active.
    std::shared_ptr<const EffectDefinition> upcoming(std::string_view id) const;
    /// @return A chain of effect ids that leads from `start` back to itself, or empty.
    std::vector<std::string> cycleFrom(const EffectDefinition& start) const;

    std::filesystem::path root;
    ImageProbe probe;
    std::map<std::string, std::shared_ptr<const EffectDefinition>, std::less<>> active;
    std::map<std::string, std::shared_ptr<const EffectDefinition>, std::less<>> staged;
    std::map<std::string, std::vector<Problem>, std::less<>> refused;
    std::map<std::string, std::uint64_t, std::less<>> revisions;
};
} // namespace prkos::aether
