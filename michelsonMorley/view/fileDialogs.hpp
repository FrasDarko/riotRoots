/// @file
/// @brief The system's Open and Save As dialogs (SDL's), whose answers come back on the UI thread.
/// @details SDL may call a dialog's callback on another thread, so answers are queued under a lock and the
/// UI takes them once per frame with `takeAnswers`. A cancelled dialog gives no answer. Each request
/// carries a tag the caller chooses (what to do with the file: open it, save document 7 as it).
///
/// @code
///   using namespace michelsonMorley::view;
///   askOpenFile(window, contentRoot / "effects", "open");
///   for (const FileAnswer& a : takeAnswers()) { if (a.tag == "open") { bench.open(a.file); } }
/// @endcode
#pragma once
#include <SDL3/SDL.h>

#include <filesystem>
#include <string>
#include <vector>

namespace michelsonMorley::view {
struct FileAnswer {
    std::string tag;
    std::filesystem::path file;
};

/// @brief Ask for a JSON document to open, starting in `folder`.
void askOpenFile(SDL_Window* window, const std::filesystem::path& folder, std::string tag);
/// @brief Ask where to save, proposing `proposed` (a full path).
void askSaveFile(SDL_Window* window, const std::filesystem::path& proposed, std::string tag);
/// @return The answers since the last call (UI thread).
std::vector<FileAnswer> takeAnswers();
} // namespace michelsonMorley::view
