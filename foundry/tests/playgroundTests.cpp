// foundry.editing.playground: the Generate Playground dialog's choice (editing/playgroundDraft.hpp), with the
// file Puppetworks exports of the real batter: what it refuses and why, the level that comes of it put in
// place of a document or not at all, and that level without the profile.
//
//   playground_draft_tests <exported profile.json> <scratch folder>
#include "editing/editSession.hpp"
#include "editing/gridSettings.hpp"
#include "editing/loadedProfile.hpp"
#include "editing/playgroundDraft.hpp"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>

using namespace foundry;
namespace pg = prkos::playground;

namespace {
void require(bool ok, const std::string& what) {
    if (!ok) {
        throw std::runtime_error(what);
    }
}
std::string contents(const std::filesystem::path& file) {
    std::ifstream in(file);
    return {std::istreambuf_iterator<char>(in), {}};
}

void run(const std::filesystem::path& exported, const std::filesystem::path& scratch) {
    LoadedProfile profile;
    PlaygroundDraft draft;
    require(!draft.preview(profile.get()).problem.empty(), "nothing without a profile");
    require(profile.load(exported), "Puppetworks' file is read: " + profile.problem());
    const auto& her = *profile.get();

    // Every zone to begin with, and all of them fit into one level for her.
    require(draft.preview(&her).problem.empty() && draft.options.zones.size() == pg::zones().size() &&
                draft.preview(&her).tests > 30 && draft.options.seed == 12345 && draft.options.visuals,
            "every zone: " + draft.preview(&her).problem);
    const auto refused = [&](auto&& change) {
        PlaygroundDraft other = draft;
        change(other.options);
        return !other.preview(&her).problem.empty();
    };
    require(refused([](auto& o) { o.zones.clear(); }), "no zone");
    require(refused([](auto& o) { o.ratios.step = 0; }), "no step");
    require(refused([](auto& o) { o.ratios.from = 1.2; }), "a range the wrong way round");
    require(refused([](auto& o) { o.ratios.step = .001; }), "too many samples");
    require(refused([](auto& o) { o.ratios = {.1, 1.6, .1}; }), "a level wider than the rock can be");

    // A document with unsaved work stays as it is when nothing comes of the choice.
    EditSession session;
    session.replace({});
    const auto room = session.addBuildingRoom({0, 6, 0, 4});
    const auto revision = session.currentRevision();
    const auto kept = [&] {
        return session.currentRevision() == revision && session.dirty() &&
               session.document().buildingRooms.size() == 1 &&
               session.document().buildingRooms[0].id == room && session.canUndo();
    };
    PlaygroundDraft wide = draft;
    wide.options.ratios = {.1, 1.6, .1};
    bool failed = false;
    try {
        session.replace(wide.level(her), false);
    } catch (const std::exception&) {
        failed = true;
    }
    require(failed && kept(), "a failure leaves the document and its history");

    // One zone alone. It counts as unsaved until it is saved.
    draft.options.zones = {pg::Zone::TwoBuildings};
    require(draft.preview(&her).problem.empty() && draft.preview(&her).tests == 5, "two buildings alone");
    session.replace(draft.level(her), false);
    require(session.dirty() && !session.canUndo() && session.document().buildingRooms.size() > 2 &&
                session.terrain() && !session.builtGround().walks.empty(),
            "a new level of buildings on rock, not saved yet");
    const auto file = scratch / "playground.json", without = scratch / "plain.json";
    session.document().save(file);
    session.markSaved();
    require(!session.dirty(), "saved");

    // The grid has no say in it, and the same choice gives the same file.
    GridSettings grid;
    applyPreset(grid, GridPreset::Platforming);
    grid.origin = {.37, .11};
    const auto again = scratch / "again.json";
    draft.level(her).save(again);
    require(contents(file) == contents(again), "the same level, byte for byte, whatever the grid is set to");

    // Opened where there is no profile, it is a level like any other.
    const auto walks = session.builtGround().walks;
    EditSession opened;
    opened.replace(prkos::LevelDocument::load(file));
    require(!opened.dirty() && opened.document().retainedFields().empty() &&
                opened.builtGround().walks == walks,
            "opened without a profile, with the same ground");
    opened.setBuildingRoom(opened.document().buildingRooms[0].id, {-3, 5, -6, 0});
    require(opened.dirty() && opened.canUndo(), "and edited");
    require(contents(file).find("jumpDistance") == std::string::npos, "the file holds no measure of hers");

    // Another jump: the level made before does not move, the next one does.
    const std::string before = contents(file);
    auto farther = her;
    farther.set(prkos::profile::Measure::JD, her.at(prkos::profile::Measure::JD) * 1.1);
    for (auto& sample : farther.jumpReachByHeight) {
        sample.dx *= 1.1;
    }
    draft.level(farther).save(without);
    require(contents(file) == before && contents(without) != before, "only a new level follows the profile");
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 3) {
        std::fprintf(stderr, "usage: playground_draft_tests <exported profile.json> <scratch folder>\n");
        return 2;
    }
    std::filesystem::create_directories(argv[2]);
    run(argv[1], argv[2]);
    std::puts("playground draft: pass");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "FAILED: %s\n", error.what());
    return 1;
}
