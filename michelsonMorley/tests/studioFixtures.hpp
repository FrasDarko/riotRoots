/// @file
/// @brief Helpers shared by the documents' tests: writing scratch files and a content root made of Aether's
/// fixtures.
/// @details Everything lives below `testing::scratchFolder()`, emptied for each case; Aether's fixtures are
/// only read.
///
/// @code
///   std::filesystem::path root = contentWithFixtures();       // <scratch>/assets/effects/{sparks,...}.json
///   writeText(root / "effects/extra.json", "{...}");
/// @endcode
#pragma once
#include "studio/documentStore.hpp"
#include "tests/testing.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <thread>

namespace michelsonMorley::testing {
inline void writeText(const std::filesystem::path& file, std::string_view text) {
    std::filesystem::create_directories(file.parent_path());
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out.write(text.data(), std::streamsize(text.size()));
}

/// @return A content root (`<scratch>/assets`) whose effects folder holds Aether's three valid fixtures.
inline std::filesystem::path contentWithFixtures() {
    const std::filesystem::path root = scratchFolder() / "assets";
    for (const char* name : {"sparks.json", "explosion.json", "lamp.json"}) {
        writeText(root / "effects" / name, readText(aetherFixtures() / "valid" / name));
    }
    return root;
}

/// @return `text` with the first `from` replaced by `to`. @pre `from` occurs.
inline std::string replaced(std::string text, std::string_view from, std::string_view to) {
    const std::size_t at = text.find(from);
    require(at != std::string::npos, "the text to replace is in the fixture");
    return text.replace(at, from.size(), to);
}

/// @return A watcher-like event for a file that now holds `text`.
inline FileEvent changedTo(const std::filesystem::path& file, const std::string& text) {
    FileEvent e;
    e.path = normalPath(file);
    e.exists = true;
    e.hash = contentHash(text);
    e.content = text;
    e.contentKept = true;
    return e;
}

/// @brief Poll `watcher` until it reports something or `limit` passes. @return The events.
inline std::vector<FileEvent>
waitForEvents(FileWatcher& watcher, std::chrono::milliseconds limit = std::chrono::milliseconds(2000)) {
    const auto end = std::chrono::steady_clock::now() + limit;
    while (std::chrono::steady_clock::now() < end) {
        std::vector<FileEvent> events = watcher.drain();
        if (!events.empty()) {
            return events;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return {};
}
} // namespace michelsonMorley::testing
