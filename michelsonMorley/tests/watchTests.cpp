// Tests of the polling file watcher with short times: saves by rename, deletes, new files in a folder, a
// file briefly gone during an editor's save, and the store recognising its own save among the events.
#include "studio/documentStore.hpp"
#include "studio/fileWatch.hpp"
#include "tests/studioFixtures.hpp"

using namespace michelsonMorley;
using namespace michelsonMorley::testing;

namespace {
WatchSettings fast(int quietMs = 20) {
    return {std::chrono::milliseconds(10), std::chrono::milliseconds(quietMs)};
}

/// Collect every event reported within `span`.
std::vector<FileEvent> collect(FileWatcher& watcher, std::chrono::milliseconds span) {
    std::vector<FileEvent> all;
    const auto end = std::chrono::steady_clock::now() + span;
    while (std::chrono::steady_clock::now() < end) {
        for (FileEvent& e : watcher.drain()) {
            all.push_back(std::move(e));
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return all;
}

/// Write as editors do: a temporary file beside the target, renamed over it.
void saveByRename(const std::filesystem::path& file, std::string_view text) {
    const std::filesystem::path temporary = file.parent_path() / ("." + file.filename().string() + ".tmp");
    writeText(temporary, text);
    std::filesystem::rename(temporary, file);
}
} // namespace

MM_TEST(watchSeesRenameDeleteAndReturn) {
    const std::filesystem::path file = scratchFolder() / "watched" / "a.json";
    writeText(file, "one");
    FileWatcher watcher(fast());
    watcher.watchFile(file, contentHash("one"));
    require(collect(watcher, std::chrono::milliseconds(60)).empty(), "the revision we hold is not reported");

    saveByRename(file, "two");
    std::vector<FileEvent> events = waitForEvents(watcher);
    require(events.size() == 1 && events[0].change == FileEvent::Change::Changed &&
                events[0].content == "two" && events[0].hash == contentHash("two") &&
                events[0].path == normalPath(file),
            "a save by rename is one change with the whole new content");

    std::filesystem::remove(file);
    events = waitForEvents(watcher);
    require(events.size() == 1 && events[0].change == FileEvent::Change::Removed && !events[0].exists,
            "a delete is reported");

    writeText(file, "three");
    events = waitForEvents(watcher);
    require(events.size() == 1 && events[0].change == FileEvent::Change::Added &&
                events[0].content == "three",
            "and its return");
}

MM_TEST(watchKnownRevisionAndBursts) {
    const std::filesystem::path file = scratchFolder() / "watched" / "b.json";
    writeText(file, "changed before the watch began");
    FileWatcher watcher(fast());
    watcher.watchFile(file, contentHash("what we read"));
    std::vector<FileEvent> events = waitForEvents(watcher);
    require(events.size() == 1 && events[0].content == "changed before the watch began",
            "a change between our read and the watch is still reported");

    // A burst of writes, closer together than the quiet time: reported once it settles, with the last bytes.
    for (int k = 0; k < 10; ++k) {
        writeText(file, "burst " + std::to_string(k));
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    events = collect(watcher, std::chrono::milliseconds(200));
    require(!events.empty() && events.size() < 10 && events.back().content == "burst 9",
            "a burst is not reported write by write, and the last report is the final content");

    // Our own save, acknowledged: no event for it.
    writeText(file, "ours");
    watcher.acknowledge(file, true, contentHash("ours"));
    require(collect(watcher, std::chrono::milliseconds(100)).empty(),
            "an acknowledged revision is not reported");
}

MM_TEST(watchBrieflyMissingSameContentIsQuiet) {
    const std::filesystem::path file = scratchFolder() / "watched" / "c.json";
    writeText(file, "same");
    FileWatcher watcher(fast(80));
    watcher.watchFile(file, contentHash("same"));
    // An editor's save that writes the same bytes: the file is gone for a moment, then a new file appears.
    std::filesystem::rename(file, scratchFolder() / "watched" / "c.json.backup");
    saveByRename(file, "same");
    require(collect(watcher, std::chrono::milliseconds(250)).empty(),
            "the same content after a moment away: quiet");
}

MM_TEST(watchFolderReportsNewAndRemovedFiles) {
    const std::filesystem::path folder = scratchFolder() / "watched" / "effects";
    writeText(folder / "old.json", "{}");
    writeText(folder / "picture.png", "not json");
    FileWatcher watcher(fast());
    watcher.watchFolder(folder, ".json");
    require(collect(watcher, std::chrono::milliseconds(60)).empty(),
            "the files already there are the baseline");
    writeText(folder / "new.json", "{\"id\": \"new\"}");
    writeText(folder / ".new.json.mm-1234.tmp", "a temporary file");
    writeText(folder / "other.png", "another extension");
    std::vector<FileEvent> events = waitForEvents(watcher);
    require(events.size() == 1 && events[0].change == FileEvent::Change::Added &&
                events[0].path == normalPath(folder / "new.json") && events[0].content == "{\"id\": \"new\"}",
            "a new file of the extension is added; temporaries and other extensions are not");
    std::filesystem::remove(folder / "old.json");
    events = waitForEvents(watcher);
    require(events.size() == 1 && events[0].change == FileEvent::Change::Removed &&
                events[0].path == normalPath(folder / "old.json"),
            "a vanished file is removed");
}

MM_TEST(watchStoreRecognisesItsOwnSave) {
    // The store with a real watcher: its own save comes back as an event and is not a conflict; an
    // external save afterwards is adopted.
    const std::filesystem::path root = contentWithFixtures();
    JobQueue jobs{JobQueue::Mode::Manual};
    FileWatcher watcher(fast());
    DocumentStore store{StoreSetup{root, &jobs, &watcher, nullptr, nullptr, {}, std::chrono::seconds(30)}};
    const DocumentId id = store.open(root / "effects/sparks.json");
    store.settle();
    Document& doc = *store.find(id);
    doc.setValue("/emitters/0/rate", 60);
    store.save(id);
    store.settle();
    require(doc.lastSave()->status == SaveReport::Status::Saved, "saved");
    const std::vector<FileEvent> own = collect(watcher, std::chrono::milliseconds(120));
    store.fileEvents(own);
    store.settle();
    require(!doc.flags().conflict && !doc.flags().modified, "our own save is no conflict");

    const std::string theirs = replaced(doc.text(), "\"rate\": 60", "\"rate\": 45");
    saveByRename(root / "effects/sparks.json", theirs);
    const std::vector<FileEvent> external = waitForEvents(watcher);
    store.fileEvents(external);
    store.settle();
    require(doc.text() == theirs && !doc.flags().conflict && !doc.flags().modified,
            "an external save of a clean document is adopted");
}
