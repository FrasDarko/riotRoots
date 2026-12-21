#include "studio/fileWatch.hpp"

#include "studio/files.hpp"

#include <system_error>
#include <utility>

namespace michelsonMorley {
const char* changeName(FileEvent::Change change) {
    switch (change) {
    case FileEvent::Change::Changed:
        return "changed";
    case FileEvent::Change::Added:
        return "added";
    case FileEvent::Change::Removed:
        return "removed";
    }
    return "changed";
}

FileWatcher::FileWatcher(WatchSettings watchSettings) : settings(watchSettings) {
    thread = std::thread([this] { run(); });
}

FileWatcher::~FileWatcher() {
    stop();
}

void FileWatcher::stop() {
    {
        std::lock_guard<std::mutex> guard(lock);
        stopping = true;
    }
    wake.notify_all();
    if (thread.joinable()) {
        thread.join();
    }
}

void FileWatcher::run() {
    std::unique_lock<std::mutex> guard(lock);
    while (!stopping) {
        wake.wait_for(guard, settings.poll, [this] { return stopping; });
        if (stopping) {
            break;
        }
        guard.unlock();
        pollNow();
        guard.lock();
    }
}

void FileWatcher::watchFile(const std::filesystem::path& file, std::optional<ContentHash> known,
                            bool keepContent) {
    std::lock_guard<std::mutex> guard(lock);
    Entry& entry = entries[normalPath(file)];
    if (entry.fileRefs++ == 0 && entry.folder.empty()) {
        entry.keepContent = keepContent;
    }
    entry.keepContent = entry.keepContent || keepContent;
    if (known) {
        entry.baseline = false;
        entry.reportedExists = true;
        entry.reportedHash = *known;
        entry.hashKnown = true;
        entry.pending = true; // compare with the disk at the next poll
        entry.changedAt = {};
    }
}

void FileWatcher::unwatchFile(const std::filesystem::path& file) {
    std::lock_guard<std::mutex> guard(lock);
    const auto found = entries.find(normalPath(file));
    if (found == entries.end() || found->second.fileRefs == 0) {
        return;
    }
    if (--found->second.fileRefs == 0 && found->second.folder.empty()) {
        entries.erase(found);
    }
}

void FileWatcher::acknowledge(const std::filesystem::path& file, bool exists, ContentHash hash) {
    std::lock_guard<std::mutex> guard(lock);
    const auto found = entries.find(normalPath(file));
    if (found == entries.end()) {
        return;
    }
    found->second.baseline = false;
    found->second.reportedExists = exists;
    found->second.reportedHash = hash;
    found->second.hashKnown = exists;
}

void FileWatcher::watchFolder(const std::filesystem::path& folder, std::string extension, bool keepContent) {
    std::lock_guard<std::mutex> guard(lock);
    Folder& watch = folders[normalPath(folder)];
    if (watch.refs++ == 0) {
        watch.extension = std::move(extension);
        watch.keepContent = keepContent;
    }
}

void FileWatcher::unwatchFolder(const std::filesystem::path& folder) {
    std::lock_guard<std::mutex> guard(lock);
    const std::filesystem::path key = normalPath(folder);
    const auto found = folders.find(key);
    if (found == folders.end() || --found->second.refs > 0) {
        return;
    }
    folders.erase(found);
    for (auto it = entries.begin(); it != entries.end();) {
        if (it->second.folder == key) {
            it->second.folder.clear();
            if (it->second.fileRefs == 0) {
                it = entries.erase(it);
                continue;
            }
        }
        ++it;
    }
}

std::vector<FileEvent> FileWatcher::drain() {
    std::lock_guard<std::mutex> guard(lock);
    std::vector<FileEvent> out;
    out.swap(events);
    return out;
}

FileWatcher::Stat FileWatcher::statOf(const std::filesystem::path& file) {
    Stat stat;
    std::error_code error;
    const std::filesystem::file_status status = std::filesystem::status(file, error);
    if (error || !std::filesystem::is_regular_file(status)) {
        return stat;
    }
    stat.exists = true;
    stat.size = std::filesystem::file_size(file, error);
    stat.time = std::filesystem::last_write_time(file, error);
    return stat;
}

void FileWatcher::pollNow() {
    // File system work happens without the lock (a slow disk never blocks drain() on the UI thread);
    // the lock is taken only to read and merge the watch state. Polls run one at a time.
    std::lock_guard<std::mutex> serial(pollSerial);
    const Clock::time_point now = Clock::now();

    // 1. Folder listings.
    std::vector<std::pair<std::filesystem::path, std::string>> folderList;
    {
        std::lock_guard<std::mutex> guard(lock);
        for (const auto& [folder, watch] : folders) {
            folderList.emplace_back(folder, watch.extension);
        }
    }
    std::map<std::filesystem::path, std::vector<std::filesystem::path>> listings;
    for (const auto& [folder, extension] : folderList) {
        std::vector<std::filesystem::path>& files = listings[folder];
        std::error_code error;
        for (const auto& item : std::filesystem::directory_iterator(folder, error)) {
            std::error_code itemError;
            if (item.is_regular_file(itemError) && item.path().extension() == extension &&
                item.path().filename().string().front() != '.') { // temporaries of safe saves start with '.'
                files.push_back(normalPath(item.path()));
            }
        }
    }
    std::vector<std::pair<std::filesystem::path, Stat>> stats;
    {
        std::lock_guard<std::mutex> guard(lock);
        for (auto& [folder, files] : listings) {
            const auto watch = folders.find(folder);
            if (watch == folders.end()) {
                continue;
            }
            for (const std::filesystem::path& file : files) {
                auto [it, added] = entries.try_emplace(file);
                if (!added) {
                    if (it->second.folder.empty()) {
                        it->second.folder = folder;
                    }
                    continue;
                }
                Entry& entry = it->second;
                entry.folder = folder;
                entry.keepContent = watch->second.keepContent;
                entry.baseline = !watch->second.listed; // the first listing is the baseline
                entry.reportedExists = false;
            }
            watch->second.listed = true;
        }
        for (const auto& [file, entry] : entries) {
            stats.emplace_back(file, Stat{});
        }
    }

    // 2. Stats, then the files that have been quiet long enough are read.
    for (auto& [file, stat] : stats) {
        stat = statOf(file);
    }
    struct Due {
        std::filesystem::path file;
        Stat stat;
        bool keepContent;
        bool hashOnlyBaseline;
    };
    std::vector<Due> due;
    {
        std::lock_guard<std::mutex> guard(lock);
        for (const auto& [file, stat] : stats) {
            const auto found = entries.find(file);
            if (found == entries.end()) {
                continue;
            }
            Entry& entry = found->second;
            if (!(stat == entry.seen)) {
                entry.seen = stat;
                entry.changedAt = now;
                entry.pending = true;
            }
            if (entry.pending ? now - entry.changedAt >= settings.quiet : entry.recheck) {
                due.push_back({file, stat, entry.keepContent, entry.baseline && !entry.keepContent});
            }
        }
    }
    for (Due& item : due) {
        ReadResult read;
        const auto started = std::filesystem::file_time_type::clock::now();
        if (item.hashOnlyBaseline || !item.stat.exists) {
            read.exists =
                item.stat.exists; // pictures are not read for their baseline; missing files cannot be
        } else {
            read = readWholeFile(item.file);
            if (!(statOf(item.file) == item.stat)) {
                continue; // it changed while we read: try again after the next quiet time
            }
        }
        std::lock_guard<std::mutex> guard(lock);
        const auto found = entries.find(item.file);
        if (found == entries.end() || !(found->second.seen == item.stat)) {
            continue;
        }
        Entry& entry = found->second;
        if (read.exists && !read.ok && !item.hashOnlyBaseline) {
            continue; // unreadable for now (locked by a writer): stays pending
        }
        // Some filesystems and standard libraries expose only whole seconds. While this second
        // is still open, check the bytes again next poll, including the first poll past its end.
        using std::chrono::seconds;
        entry.recheck = read.ok && std::chrono::floor<seconds>(item.stat.time) == item.stat.time &&
                        started >= item.stat.time && started - item.stat.time < seconds(1);
        if (!entry.pending && entry.hashKnown && read.ok && entry.reportedHash != read.hash) {
            entry.changedAt = now;
            entry.pending = true;
            continue;
        }
        entry.pending = false;
        if (entry.baseline) {
            entry.baseline = false;
            entry.reportedExists = read.exists;
            entry.reportedHash = read.hash;
            entry.hashKnown = read.ok;
            continue;
        }
        FileEvent event;
        event.path = item.file;
        event.exists = read.exists;
        if (!read.exists && !entry.reportedExists) {
            continue;
        }
        if (!read.exists) {
            event.change = FileEvent::Change::Removed;
        } else if (!entry.reportedExists) {
            event.change = FileEvent::Change::Added;
        } else if (entry.hashKnown && read.hash == entry.reportedHash) {
            continue; // touched or briefly missing, same content: nothing to report
        }
        event.hash = read.hash;
        if (read.ok && entry.keepContent) {
            event.content = std::move(read.bytes);
            event.contentKept = true;
        }
        entry.reportedExists = read.exists;
        entry.reportedHash = read.hash;
        entry.hashKnown = read.ok;
        events.push_back(std::move(event));
        if (!read.exists && entry.fileRefs == 0) {
            entries.erase(found); // a file of a folder that is gone: the folder lists it again if it returns
        }
    }
}
} // namespace michelsonMorley
