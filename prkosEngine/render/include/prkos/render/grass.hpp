/// @file
/// @brief Resident indexed grass and sampled bases on the two sides of the player.
/// @code
///   prkos::paint::GrassRenderer grass(device,renderer,assets);
///   grass.upload(patches);
///   auto* rear=grass.draw(patches,view,false);
/// @endcode
#pragma once
#include "prkos/procgen/vegetation/grass.hpp"
#include <SDL3/SDL.h>
#include <memory>
namespace prkos::paint {
/// Scene object. Translation moves roots without invalidating the local mesh.
struct GrassObject {
    grass::Patch patch;
    std::shared_ptr<const grass::Atlas> atlas;
    double x{}, y{};
    int lod = -1;
    /// Owned dynamic buffers in the patch. Shared texture storage is measured once by the uploader.
    size_t storage() const;
};
/// World-space foot position and radius in metres, lateral velocity in m/s.
struct GrassContact {
    float x{}, y{}, radius{}, velocity{};
};
/// Fixed-time samples beside the current foot position. Each actor keeps a
/// stable slot. An empty slot releases the blades without modifying the mesh.
struct GrassMotion {
    static constexpr int actors = 4, samples = 16;
    std::array<std::array<GrassContact, samples>, actors> trail{};
    double fraction{};
    std::array<size_t, actors> supports{};
    void advance(std::span<const GrassContact> feet, double elapsed,
                 std::span<const GrassObject> objects = {});
};
/// Projection and diagnostic switches. Screen coordinates use physical pixels.
struct GrassView {
    int width{}, height{};
    double x{}, y{}, scale{}, seconds{};
    int forced = -1;
    bool enabled = true, base = true, strips = true, wind = true, wire = false, seams = false, mask = false,
         distance = false, depth = false, mobile = false, overdraw = false;
    GrassMotion motion{};
    bool interaction = true, receive = true, vertexShadow = false;
    bool economical = false;
};
/// Borrowed shadow lattice of the current level pass. Editors may leave it empty.
struct GrassLight {
    SDL_GPUTexture* sun{};
    SDL_GPUTexture* depth{};
    SDL_GPUSampler* nearest{};
    std::array<float, 8> lattice{};
    float front{}, range{}, direct{};
};
/// Counts for the rear and front submissions of this frame.
struct GrassStats {
    size_t bytes{}, draws{}, triangles{}, baseTriangles{}, accents{}, spans{}, omitted{}, pages{}, uploads{},
        queued{};
    int lod = -1;
    size_t contacts{};
    std::array<size_t, 4> levels{};
    size_t coarse{};
    bool shadowFallback{};
    size_t cpuBytes{}, resident{}, refined{}, fallback{}, rebuilt{}, atlasChanges{}, pendingBytes{}, peak{},
        coldBytes{};
};
/// Device and renderer must outlive this object. Submitted resources are retired by SDL.
class GrassRenderer {
public:
    GrassRenderer(SDL_GPUDevice* gpu, SDL_Renderer* renderer, const std::filesystem::path& assets);
    ~GrassRenderer();
    void upload(std::span<const GrassObject> objects, bool stream = false);
    /// Retain the coarse silhouette and refine the view before opening the level pass.
    void prepare(std::span<const GrassObject> objects, const GrassView& view);
    void update(size_t index, const GrassObject& object, bool geometry, bool atlas);
    /// Poll with the same pending revision until true. Only then exchange the CPU scene.
    bool stage(size_t index, const GrassObject& object, size_t pages = 2, size_t bytes = 256u << 10);
    /// Discard an unfinished upload when a newer edit supersedes it.
    void cancelStage();
    /// Pass an existing field target to composite in place. Otherwise returns a borrowed texture.
    SDL_Texture* draw(std::span<GrassObject> objects, const GrassView& view, bool front,
                      SDL_Texture* layer = nullptr);
    /// Record one side of the character plane into the current level pass.
    void record(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, std::span<GrassObject> objects,
                const GrassView& view, bool front, float light, const GrassLight& sun = {});
    const GrassStats& stats() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
/// Borrowed for the duration of a PainterlyRenderer draw.
struct GrassPass {
    GrassRenderer* renderer{};
    std::span<GrassObject> objects;
    const GrassView* view{};
};
} // namespace prkos::paint
