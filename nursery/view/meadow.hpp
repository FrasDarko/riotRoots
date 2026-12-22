/// @file
/// @brief Field controls and cached preview. Call meadow.draw(studio,w,h) inside the workbench.
#pragma once
#include "prkos/render/field.hpp"
#include "studio/navigation.hpp"
#include "studio/studio.hpp"
#include <future>

namespace nursery {
struct Meadow {
    std::unique_ptr<prkos::paint::FieldRenderer> renderer;
    veg::View view;
    veg::Library library;
    veg::Field field;
    std::filesystem::path examples;
    bool longField = false, enabled = false, flat = false, grid = false, imported = false;
    Navigation camera;
    double room = 4, moisture = .75;
    void invalidate() {
        revision = 0;
    }
    std::size_t visited{}, sources{}, draws{}, triangles{}, bytes{};
    void draw(Studio& studio, float width, float height);
    /// @brief Wait for a fixed capture or export. Interactive frames poll the worker.
    bool prepare(const Studio& studio, bool wait = true);
    void open(const std::filesystem::path& path);

private:
    struct Prepared {
        veg::Library models;
        veg::Field field;
    };
    std::future<Prepared> building;
    bool wasLong = false, wasFlat = false;
    std::uint64_t revision = 0;
};
} // namespace nursery
