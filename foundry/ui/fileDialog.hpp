/// @file
/// @brief The system's dialog for choosing a file to read, through SDL. It stays open beside the editor; the
/// chosen path is taken in a later frame.
/// @code
///   PathPicker picker;                                    // a member
///   if (button("Browse...", "...")) { picker.open(window, "Movement profile", "json"); }
///   if (const auto path = picker.take()) { load(*path); } // each frame
/// @endcode
#pragma once
#include <SDL3/SDL.h>

#include <memory>
#include <optional>
#include <string>

namespace foundry {

class PathPicker {
public:
    /// @brief Show the dialog. Call on the thread of the window; the platform may answer on another.
    /// @param kind What the files are called; `pattern` their endings without the dot ("json").
    void open(SDL_Window* window, const std::string& kind, const std::string& pattern);
    /// @return The path chosen since the last call, once; nothing while the dialog is open or was cancelled.
    std::optional<std::string> take();
    /// @return Why the system shows no dialog, once; empty otherwise.
    std::string problem();

private:
    struct Answer;
    std::shared_ptr<Answer> answer_;
};

} // namespace foundry
