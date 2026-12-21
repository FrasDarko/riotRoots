/// @file
/// @brief A polling watcher of files and folders: notices external edits of documents and pictures (VS Code,
/// an AI tool, a paint program) and reports each settled change once, with the whole new content.
/// @details Neither the engine nor SDL watch files, so this polls on its own thread: every `poll` it looks
/// at the size, the modification time and the existence of each watched file; once a file has been quiet
/// for `quiet` it reads the whole file, hashes it (hashing.hpp) and reports it only when the content
/// revision or the existence differs from the last one reported. That covers editors that write a
/// temporary file and rename it over the original, a file missing for a moment during such a save (back
/// within the quiet time with the same content: nothing is reported), bursts of writes (one event after
/// the last) and deletes.
///
/// A folder watch covers the files of one extension directly in it: new files are reported as `Added`,
/// vanished ones as `Removed`, and their changes like those of watched files. The files present when a
/// folder is first listed are its baseline and are not reported.
///
/// Our own saves are recognised by the document store by content (the event's hash is what it wrote),
/// never by "ignore the next event", which could hide a change the user made at the same moment. Give
/// `watchFile` the hash you read, so that a change between your read and the start of the watch is still
/// reported.
///
/// Thread-safe: `watch*`, `unwatch*` and `drain` may be called from any thread (normally the UI thread);
/// the polling thread starts in the constructor and is stopped and joined by `stop()` or the destructor.
///
/// @code
///   using namespace michelsonMorley;
///   FileWatcher watcher;                                     // 200 ms polls, 150 ms quiet
///   watcher.watchFile(path, document.base().hash);           // reported when it differs from this
///   watcher.watchFolder(contentRoot / "effects", ".json");   // new and removed effect files
///   for (const FileEvent& e : watcher.drain()) {             // each frame
///       catalog.fileEvents({&e, 1});  store.fileEvents({&e, 1});
///   }
/// @endcode
#pragma once
#include "studio/hashing.hpp"

#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <map>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <vector>

namespace michelsonMorley {
struct WatchSettings {
    std::chrono::milliseconds poll{200};  ///< Time between two looks at every watched file.
    std::chrono::milliseconds quiet{150}; ///< A change is read once the file was unchanged this long.
};

/// @brief A settled change of one file.
struct FileEvent {
    enum class Change {
        Changed, ///< Its content differs from the last one reported (or from the hash given to the watch).
        Added,   ///< It exists now and did not before.
        Removed  ///< It existed and is gone.
    };
    std::filesystem::path path; ///< As normalPath() writes it (absolute, lexically normal).
    Change change = Change::Changed;
    bool exists = false;
    ContentHash hash = 0; ///< contentHash(content) when it exists.
    std::string content;  ///< The whole file when it exists and the watch keeps content (documents).
    bool contentKept = false;
};

/// @return "changed", "added" or "removed".
const char* changeName(FileEvent::Change change);

class FileWatcher {
public:
    explicit FileWatcher(WatchSettings settings = {});
    ~FileWatcher();
    FileWatcher(const FileWatcher&) = delete;
    FileWatcher& operator=(const FileWatcher&) = delete;

    /// @brief Watch one file (counted: as many unwatchFile calls as watchFile calls end the watch).
    /// @param known The revision the caller already has: a different content is reported even when it
    /// changed before the watch began. Without it the first content read is the silent baseline.
    /// @param keepContent Put the bytes into events (documents); false hashes only (pictures).
    void watchFile(const std::filesystem::path& file, std::optional<ContentHash> known = std::nullopt,
                   bool keepContent = true);
    void unwatchFile(const std::filesystem::path& file);
    /// @brief Tell the watcher which revision the caller now holds (after a save or a reload), so that a
    /// later event is relative to it.
    void acknowledge(const std::filesystem::path& file, bool exists, ContentHash hash);
    /// @brief Watch the files with `extension` (".json", ".png"; case-sensitive) directly in a folder.
    void watchFolder(const std::filesystem::path& folder, std::string extension, bool keepContent = true);
    void unwatchFolder(const std::filesystem::path& folder);

    /// @return The events since the last call, oldest first.
    std::vector<FileEvent> drain();
    /// @brief Poll once now on the calling thread (tests; the thread keeps polling too).
    void pollNow();
    /// @brief Stop polling and join the thread. Called by the destructor.
    void stop();

private:
    using Clock = std::chrono::steady_clock;
    struct Stat {
        bool exists = false;
        std::uintmax_t size = 0;
        std::filesystem::file_time_type time{};
        bool operator==(const Stat&) const = default;
    };
    struct Entry {
        int fileRefs = 0;             ///< watchFile calls not yet undone.
        std::filesystem::path folder; ///< The folder watch that found it, when any.
        bool keepContent = true;
        Stat seen; ///< Last stat observed.
        Clock::time_point changedAt{};
        bool pending = true;  ///< Read once it has been quiet.
        bool recheck = false; ///< A second write may still share this timestamp.
        bool baseline = true; ///< The next read sets the reported state without an event.
        bool reportedExists = false;
        ContentHash reportedHash = 0;
        bool hashKnown = false; ///< reportedHash is meaningful (pictures watched by folder are not hashed
                                ///< until they change).
    };
    struct Folder {
        int refs = 0;
        std::string extension;
        bool keepContent = true;
        bool listed = false;
    };

    void run();
    static Stat statOf(const std::filesystem::path& file);

    WatchSettings settings;
    std::mutex pollSerial; ///< Held for a whole poll: polls of the thread and of pollNow() never overlap.
    std::mutex lock;       ///< Guards the watch state and the events; never held during file system work.
    std::condition_variable wake;
    std::map<std::filesystem::path, Entry> entries;
    std::map<std::filesystem::path, Folder> folders;
    std::vector<FileEvent> events;
    bool stopping = false;
    std::thread thread;
};
} // namespace michelsonMorley
