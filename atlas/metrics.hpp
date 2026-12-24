/// @file
/// @brief Read-only metric registry. Each adapter samples a completed scene at panel refresh rate.
/// @code
/// for (auto metric : atlas::metrics) { auto value=metric.read(snapshot); }
/// @endcode
#pragma once
#include "atlas/runtime.hpp"

namespace atlas {
struct Metric {
    unsigned id;
    const char* owner;
    const char* name;
    const char* unit;
    double (*read)(const Scene&);
    Validity validity = Validity::Measured;
};
inline constexpr Metric metrics[] = {
    {1, "Foundry level", "Building triangles", "tri",
     [](const Scene& s) { return double(s.draw.buildings.all); }},
    {2, "Foundry level", "Visible tiles incl. shadows", "tiles",
     [](const Scene& s) { return double(s.terrain.visible); }},
    {3, "Foundry level", "Tile upload", "tiles", [](const Scene& s) { return double(s.terrain.uploaded); }},
    {4, "Nursery", "Spatial cells", "cells", [](const Scene& s) { return double(s.cells); }},
    {5, "Nursery", "Flower sources", "plants", [](const Scene& s) { return double(s.flowers); }},
    {6, "Meadow", "Resident", "pages", [](const Scene& s) { return double(s.grass.resident); }},
    {7, "Meadow", "Visible", "pages", [](const Scene& s) { return double(s.grass.pages); }},
    {8, "Meadow", "Upload", "KiB", [](const Scene& s) { return double(s.grass.uploads) / 1024; }},
    {9, "Meadow", "Pending", "pages", [](const Scene& s) { return double(s.grass.queued); }},
    {10, "Meadow", "Player contacts", "contacts", [](const Scene& s) { return double(s.grass.contacts); }},
    {11, "Light", "Shadow lattice", "texels", [](const Scene& s) { return double(s.draw.shadows.lattice); }},
    {12, "Light", "Recast depth", "texels", [](const Scene& s) { return double(s.draw.shadows.depth); }},
    {13, "Light", "Rays", "texels", [](const Scene& s) { return double(s.draw.shadows.rays); }},
    {14, "Animation", "Actors", "actors", [](const Scene& s) { return double(s.actors); }},
    {15, "Renderer", "Model draws", "instances", [](const Scene& s) { return double(s.draw.models); }},
    {16, "Renderer", "Submission", "ms", [](const Scene& s) { return s.draw.frameMs; }},
    {17, "Renderer", "Targets", "MiB", [](const Scene& s) { return double(s.draw.targetBytes) / 1048576; },
     Validity::Estimated},
    {18, "Renderer", "Meshes", "MiB", [](const Scene& s) { return double(s.draw.meshBytes) / 1048576; },
     Validity::Estimated},
    {19, "Physics", "Per-body timing", "ms", nullptr, Validity::Unsupported},
    {20, "Audio", "Mixer", "ms", nullptr, Validity::Unsupported}};
static_assert([] {
    for (size_t i = 0; i < std::size(metrics); ++i) {
        for (size_t j = 0; j < i; ++j) {
            if (metrics[i].id == metrics[j].id) {
                return false;
            }
        }
    }
    return true;
}());
} // namespace atlas
