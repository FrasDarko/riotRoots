/// @file
/// @brief Shared surface maps. Start one frame for all visible recipes.
/// @code
///   cache.beginFrame();
///   auto binding = cache.request(prkos::construction::mapRecipe(recipe), pixels, false);
/// @endcode
#pragma once
#include "prkos/procgen/construction/library.hpp"
#include <functional>
#include <future>
namespace prkos::vegetation {
namespace build = prkos::construction;
/// The material library, tone and upload target must outlive the cache.
class MapCache {
public:
    using Upload = std::function<std::uint32_t(const prkos::model::Model&)>;
    using Release = std::function<void(std::uint32_t)>;
    MapCache(const std::vector<build::Material>& table, const build::Tone& source, Upload add, Release remove)
        : materials(table), tone(source), upload(std::move(add)), release(std::move(remove)) {}
    ~MapCache();
    struct Binding {
        std::uint32_t maps{};
        float mapDetail{}, transmission{};
        build::Colour tint{1, 1, 1};
    };
    void beginFrame();
    bool pendingBake() const {
        return baking.valid();
    }
    Binding request(const build::Recipe& key, double pixels, bool wait, double sharedPixels = 0);
    size_t bytes() const {
        return resident;
    }
    size_t count() const {
        return maps.size();
    }

private:
    const std::vector<build::Material>& materials;
    const build::Tone& tone;
    Upload upload;
    Release release;
    struct Maps {
        build::Recipe key;
        int size{};
        std::uint64_t used{};
        size_t bytes{};
        std::uint32_t handle{};
    };
    void finishMaps(bool wait);
    size_t resident = 0;
    std::uint64_t tick = 0;
    std::vector<Maps> maps;
    Maps pending;
    std::future<prkos::model::Model> baking;
};
} // namespace prkos::vegetation
