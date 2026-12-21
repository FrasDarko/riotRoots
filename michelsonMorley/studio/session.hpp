/// @file
/// @brief The editor session: what the user had open and how they looked at it, kept between runs in the
/// user's local folder, never in the content (work order 2, `EditorSession`).
/// @details Plain data with a JSON form (`michelson-morley.session/1`). Documents and recent files are
/// relative to the content root; the content root itself may be absolute (the session is local to one
/// computer). Unknown members are ignored and missing ones keep their defaults, so an older or newer
/// session never stops the program from starting; problems are listed for the log.
///
/// @code
///   using namespace michelsonMorley;
///   std::vector<std::string> problems;
///   EditorSession session = loadSession(local / "session.json", &problems).value_or(EditorSession{});
///   session.workspace = "Lighting";
///   noteRecent(session, "effects/explosion.json");
///   std::string error = saveSession(session, local / "session.json");
/// @endcode
#pragma once
#include "studio/jsonText.hpp"

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace michelsonMorley {
/// @brief Size and state of one panel of the layout.
struct PanelState {
    std::string panel; ///< "library", "inspector", "timeline", ...
    float size = 0;    ///< Share of the window (0 to 1) along its split.
    bool collapsed = false;
    bool operator==(const PanelState&) const = default;
};

struct EditorSession {
    std::string contentRoot;                ///< As the user chose it (may be absolute: the session is local).
    std::vector<std::string> openDocuments; ///< Relative paths, in tab order.
    std::string activeDocument;             ///< Relative path of the front tab.
    std::vector<std::string> activeDocuments; ///< One relative path per open kind.
    std::string previewMode, soloEffect;
    std::string workspace = "Effect"; ///< "Effect", "Scene", "Lighting" or "Performance".
    std::vector<PanelState> panels;
    std::map<std::string, std::string> selection; ///< Tree name -> stable path of the selected item.
    std::int64_t timelineStep = 0;                ///< The step the time marker was on.
    double viewCentreX = 0, viewCentreY = 0;      ///< Metres.
    double viewZoom = 1;
    std::string debugChannel = "Final";   ///< Aether's View name.
    std::vector<std::string> recentFiles; ///< Relative paths, most recent first (at most `recentLimit`).
    int previewWidth = 640, previewHeight = 360;
    bool seedLocked = false;
    std::uint32_t seed = 4821;
    bool operator==(const EditorSession&) const = default;
};

/// The most recent files a session keeps.
inline constexpr std::size_t recentLimit = 20;
/// The session format.
inline constexpr const char* sessionFormat = "michelson-morley.session/1";

Json sessionToJson(const EditorSession& session);
/// @brief Read a session; members of the wrong type are skipped and listed in `problems`.
EditorSession sessionFromJson(const Json& json, std::vector<std::string>* problems = nullptr);
/// @return The session in the file, or nothing (missing or not JSON) with `problems` saying why.
std::optional<EditorSession> loadSession(const std::filesystem::path& file,
                                         std::vector<std::string>* problems = nullptr);
/// @brief Write the session (temporary file and rename). @return Empty on success, else what went wrong.
std::string saveSession(const EditorSession& session, const std::filesystem::path& file);
/// @brief Put a file first in the recent list (once), keeping at most `recentLimit`.
void noteRecent(EditorSession& session, const std::string& relativePath);
} // namespace michelsonMorley
