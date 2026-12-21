/// @file
/// @brief The content's pictures decoded once and shared: their sizes for Aether's loader (`ImageProbe`),
/// their texels for the CPU reference (`TextureSampler`), and the stored pixels for the texture panel.
/// @details A picture is read whole (`readWholeFile`), identified by the hash of its bytes and decoded with
/// SDL's PNG loader into 8-bit RGBA as stored. Aether gets linear, premultiplied colour, converted once per
/// way of reading the file that a `TextureDef` names: its `colourSpace` (sRGB is decoded to linear light;
/// alpha is always linear) and its `alpha` (straight alpha is multiplied in; a premultiplied sRGB file is
/// divided by alpha, decoded and multiplied again, so the colour is converted where it is defined).
///
/// The sampler reads one atlas cell: `uv` (0..1 inside the cell, v down) maps into the cell's rectangle
/// inset by its padding (`prkos::aether::frameRect`), then bilinear filtering (nearest for `sharp`
/// textures) clamped to that rectangle, so a neighbour never bleeds in. A picture that cannot be read
/// samples as transparent (the effect's validation names the file).
///
/// Thread-safe: the probe and the sampler are called on the job thread (validation) and on the preview
/// worker. A lock guards the cache; the sampler keeps the image it used last per thread and only looks again
/// when the texture or the cache's stamp changes, so the lock is taken once per sprite, not per texel.
/// `changed` (watcher events, UI thread) drops a file's decodes: the next use reads it again and keeps the
/// old decode only if the bytes are the same.
///
/// Memory: 4 bytes per stored pixel, plus 16 per pixel and variant used by Aether (a 512 x 256 atlas: 0.5
/// and 2 MiB). Nothing is evicted while the file is unchanged.
///
/// @code
///   using namespace michelsonMorley::view;
///   PictureCache pictures(contentRoot);
///   prkos::aether::ImageProbe probe = pictures.probe();         // for the store, catalog and run
///   prkos::aether::TextureSampler sampler = pictures.sampler(); // for the run's renderReference
///   pictures.changed(event.path);                                // a picture changed on disk
///   if (auto stored = pictures.stored("effects/textures/smoke.png")) { show(*stored); }
///   else { pictures.prefetch("effects/textures/smoke.png", jobs); }
/// @endcode
#pragma once
#include "studio/hashing.hpp"
#include "studio/jobs.hpp"

#include "prkos/aether/definition.hpp"
#include "prkos/aether/library.hpp"
#include "prkos/aether/reference.hpp"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace michelsonMorley::view {
/// @brief A picture as stored: 8-bit RGBA, row 0 at the top, colour and alpha as the file has them.
struct StoredPicture {
    int width = 0, height = 0;
    std::vector<std::uint8_t> rgba{};
    ContentHash hash = 0;    ///< Of the file's bytes.
    std::string format{};    ///< What SDL decoded it from ("RGBA32", "RGB24", "INDEX8", ...).
    std::uint64_t stamp = 0; ///< The cache's stamp when it was decoded (grows when files change).
};

/// @brief A picture as Aether reads it: premultiplied linear colour per pixel, row 0 at the top.
struct LinearPicture {
    int width = 0, height = 0;
    std::vector<prkos::aether::Rgba> texels{};
};

class PictureCache {
public:
    /// @param contentRoot Asset paths of effects are relative to it.
    explicit PictureCache(std::filesystem::path contentRoot);

    /// @return The probe for Aether's loader (thread-safe; shares this cache, may outlive it).
    prkos::aether::ImageProbe probe() const;
    /// @return The sampler for the CPU reference (thread-safe; shares this cache, may outlive it).
    prkos::aether::TextureSampler sampler() const;

    /// @return The picture as stored, decoding it now when needed (blocks: not for the UI thread).
    std::shared_ptr<const StoredPicture> load(const std::string& relativePath) const;
    /// @return The picture as stored when it is already decoded, else null (never blocks).
    std::shared_ptr<const StoredPicture> stored(const std::string& relativePath) const;
    /// @return Why the picture could not be decoded ("missing", not a PNG, ...), or empty: decoded, or not
    /// tried yet.
    std::string error(const std::string& relativePath) const;
    /// @brief Decode a picture on the job queue (nothing when it is decoded or being decoded).
    void prefetch(const std::string& relativePath, JobQueue& jobs) const;
    /// @return The picture as Aether reads it with this colour space and alpha (blocks).
    std::shared_ptr<const LinearPicture> linear(const std::string& relativePath,
                                                prkos::aether::ColourSpace space,
                                                prkos::aether::AlphaMode alpha) const;

    /// @brief A file changed on disk (absolute or relative path): its decodes are read again on next use.
    void changed(const std::filesystem::path& file);
    /// @return Grows with every `changed` (the preview re-renders when it moves).
    std::uint64_t stamp() const;

private:
    struct Entry {
        std::shared_ptr<const StoredPicture> stored;
        std::string error;
        std::map<int, std::shared_ptr<const LinearPicture>> variants; ///< By colour space and alpha.
    };
    struct State {
        std::filesystem::path root;
        mutable std::mutex lock;
        std::map<std::string, Entry, std::less<>> entries; ///< By relative path.
        std::map<std::string, Entry, std::less<>>
            previous;                               ///< What `changed` dropped, kept if the bytes stay.
        std::set<std::string, std::less<>> loading; ///< Prefetches in flight.
        std::atomic<std::uint64_t> stamp{1};
    };
    static std::shared_ptr<const StoredPicture> loadIn(State& state, const std::string& relativePath);
    static std::shared_ptr<const LinearPicture> linearIn(State& state, const std::string& relativePath,
                                                         prkos::aether::ColourSpace space,
                                                         prkos::aether::AlphaMode alpha);

    std::shared_ptr<State> state;
};

/// @return A linear value 0..1 of an sRGB-encoded byte (the sRGB transfer function).
float srgbToLinear(std::uint8_t encoded);
} // namespace michelsonMorley::view
