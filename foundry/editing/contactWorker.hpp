/// @file
/// @brief Works out what the buildings leave on the rock (prkos::terrainContact) on a background thread.
/// @details It takes a few tens of milliseconds after an edit and up to some hundred for a whole level, so
/// it never happens on the editor's thread. The worker makes one result at a time, always of the newest
/// level it was given, and keeps the last: the next one makes only the blocks whose surroundings changed.
/// The editor shows the last finished result until the next is ready.
///
/// @code
///   foundry::ContactWorker contacts;
///   contacts.request({session.terrain(), session.buildings(), session.builtGround().walks,   // after an
///   edit
///                     document.buildingStyle, document.perspective});
///   if (auto done = contacts.take()) {
///       terrainLayer->show(scene, placement, done->contact->layer);   // done->terrain is what it was made
///       for
///   }
/// @endcode
///
/// All member functions belong to one thread (the editor's). The destructor joins the worker, after the
/// result in progress.
#pragma once
#include "prkos/level/levelTerrain.hpp"
#include "prkos/procgen/terrainContact/shell.hpp"

#include <condition_variable>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace foundry {
class ContactWorker {
public:
    /// @brief A level as the traces need it.
    struct Level {
        std::shared_ptr<const prkos::LevelTerrain> terrain; ///< Not null.
        std::vector<prkos::buildings::Building> buildings;
        std::vector<prkos::Path> walks; ///< Every line characters walk on.
        prkos::buildings::Style style;
        prkos::Perspective view;
    };
    /// @brief A finished result and the terrain it belongs to: it fits no other.
    struct Done {
        std::shared_ptr<const prkos::LevelTerrain> terrain;
        std::shared_ptr<const prkos::terrainContact::TerrainContact> contact;
        /// The buildings in front of the rock (prkos::buildings::extrudeLayers()), and the same with what
        /// settled on them.
        prkos::buildings::Mesh mesh;
        std::vector<prkos::terrainContact::ShellVertex> shell;
        std::string error; ///< Why there are no traces, when the generator failed; `contact` is empty then.
    };
    ContactWorker() = default;
    ~ContactWorker();
    ContactWorker(const ContactWorker&) = delete;
    ContactWorker& operator=(const ContactWorker&) = delete;

    /// @brief Work this level out next, replacing one that is still waiting. Starts the worker on first use.
    void request(Level level);
    /// @return The result of the last request, once, when it is finished; nothing before. Results of
    /// requests that were replaced in the meantime are never returned.
    std::optional<Done> take();
    /// @return Whether a requested result has not been taken yet.
    bool busy() const;

private:
    struct Job {
        Level level;
        std::uint64_t number{};
    };
    void work();

    mutable std::mutex mutex;
    std::condition_variable wake;
    std::optional<Job> waiting;
    std::optional<Done> finished;
    std::uint64_t requested{}, taken{};
    bool stopping{};
    std::thread worker;
};
} // namespace foundry
