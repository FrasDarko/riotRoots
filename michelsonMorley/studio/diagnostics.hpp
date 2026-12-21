/// @file
/// @brief Copy Diagnostics and Export Diagnostics (04.3): what an AI tool in VS Code needs to fix an effect,
/// as readable text and as JSON, without private paths, the whole project or binaries.
/// @details A report names the schema this build reads and the document's own, the runtime and app
/// versions (strings the app passes), the document's id and relative path, its revisions (base, working,
/// active and refused, as content hashes), its flags, every problem by field (JSON pointer, stable path,
/// line and column, what was received and expected), the latest refused revision's problems when they
/// differ, the checks Aether could not run, the capabilities the app has and lacks (a list the app
/// passes, with reasons), the seed and the step of the preview, and the steps to reproduce.
///
/// Absolute paths never appear: the document is named by its content-relative path, and every string
/// is scrubbed of the content root, the folders the app lists as private and the home folder.
///
/// @code
///   using namespace michelsonMorley;
///   DiagnosticInputs in{.appVersion = "michelson-morley 0.18.0", .runtimeVersion = "prkos 0.18.0",
///                       .capabilities = {"CPU reference preview"},
///                       .unavailable = {"GPU timings: SDL GPU has no timer queries"},
///                       .seed = 4821, .step = 25, .stepSeconds = 1.0 / 60,
///                       .contentRoot = store.contentRoot(), .privateFolders = {localFolder}};
///   DiagnosticReport report = diagnose(*store.find(id), in);
///   clipboard(report.text);                    // Copy Diagnostics
///   write(file, report.json.dump(2));          // Export Diagnostics
/// @endcode
#pragma once
#include "studio/document.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace michelsonMorley {
struct DiagnosticInputs {
    std::string appVersion;                            ///< "michelson-morley 0.18.0".
    std::string runtimeVersion;                        ///< The engine and Aether the app was built with.
    std::vector<std::string> capabilities;             ///< What works ("CPU reference preview", ...).
    std::vector<std::string> unavailable;              ///< What does not, each with its reason.
    std::optional<std::uint32_t> seed;                 ///< The preview's scenario seed.
    std::optional<std::int64_t> step;                  ///< The preview's step index.
    double stepSeconds = 0;                            ///< The fixed step (time = step * stepSeconds).
    std::vector<std::string> reproduce;                ///< Steps to reproduce, in order (without paths).
    std::filesystem::path contentRoot;                 ///< Scrubbed from every string.
    std::vector<std::filesystem::path> privateFolders; ///< Also scrubbed (the local folder, ...).
};

struct DiagnosticReport {
    Json json;        ///< `michelson-morley.diagnostics/1`.
    std::string text; ///< The same for people.
};

/// @brief Make the report of one document.
DiagnosticReport diagnose(const Document& document, const DiagnosticInputs& inputs);
/// @return `text` with each folder (and the home folder) replaced by "<content>", "<private>" or "~".
std::string scrubPaths(std::string text, const std::filesystem::path& contentRoot,
                       const std::vector<std::filesystem::path>& privateFolders);
} // namespace michelsonMorley
