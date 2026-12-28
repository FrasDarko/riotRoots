/// @file
/// @brief Internal: the lamps of a frame (prkos::paint::Lamp) on the GPU. Which of them light the view, which
/// get a shadow channel, what the shaders that light a surface take of them (lamp.glsl), and the lights
/// themselves as they are seen (lampBody.frag).
///
/// @code
///   lamps.choose(look.lamps, rise, view);                     // once a frame, first
///   lamps.upload(cmd, camera, viewport, {planeZ, units, rise}); // once the level's depths are known
///   std::ranges::copy(lamps.block({}), light.begin() + 8);    // in every pass that lights a surface
///   lamps.drawBodies(cmd, pass, LampSet::Bodies::Behind, camera, viewport, lattice, halos);
/// @endcode
#pragma once
#include "gpuResources.hpp"
#include "modelPass.hpp"
#include "prkos/render/painterlyRenderer.hpp"

#include <array>
#include <span>
#include <vector>

namespace prkos::paint {
/// @brief How the depths of a frame's level are counted, in the terrain's units.
struct LevelDepths {
    double planeZ{};          ///< The plane characters move in.
    double unitsPerMetre{24}; ///< The terrain's units per metre.
    double rise{};            ///< Perspective::rise.
};
/// @brief The shadow lattice as lampBody.frag looks it up: which lights something nearer covers.
struct LatticeView {
    SDL_GPUTextureSamplerBinding depth;
    std::array<float, 8> frame{}; ///< latticeBlock() in level metres.
};

/// @brief The lamps of a frame. Belongs to the graphics thread.
class LampSet {
public:
    using Row = std::array<float, 4>;
    /// @param shaders The folder with the compiled shaders. @param depth The canvas's depth format.
    /// @throws std::runtime_error when a shader cannot be read or the pipeline not created.
    LampSet(SDL_GPUDevice* gpu, const std::filesystem::path& shaders, SDL_GPUTextureFormat depth);

    /// @brief Take the frame's lamps: those of `candidates` whose light reaches `view`, which must outlive
    /// the frame. Only the channels of the shadow lattice are scarce: the most important lamps get them, and
    /// a shadow fades to nothing as its lamp's importance nears that of the first without one, so that the
    /// two ways to light a surface agree when they change places.
    void choose(std::span<const Lamp> candidates, double rise, const Bounds& view);
    /// @brief Count depths as `level` does and upload the lamps without a channel, in lists by tile of 128 x
    /// 128 pixels: a header each, then three rows for every lamp that can reach the tile.
    void upload(SDL_GPUCommandBuffer* cmd, const Camera& camera, const Viewport& viewport,
                const LevelDepths& level);

    /// @return The lamps with a shadow channel, in the order of the channels.
    std::span<const Lamp> shadowed() const {
        return channels;
    }
    /// @return The depth a lamp hangs at, in the terrain's units.
    float depth(const Lamp& lamp) const {
        return float(depths.planeZ + lamp.depthM * depths.unitsPerMetre);
    }
    /// @return Where a lamp hangs as the level lies, not as it is drawn: x right, y down, z behind the plane
    /// characters move in, metres.
    std::array<double, 3> laid(const Lamp& lamp) const {
        return {lamp.position.x, lamp.position.y + depths.rise * lamp.depthM, lamp.depthM};
    }
    /// @return The uniforms `lampFrame` and `lamps` of lamp.glsl, in a frame whose metres are level metres
    /// less `offset`: the view's rise, one over the terrain's units per metre, the number of lamps, the tile
    /// columns; then for each lamp where it is drawn, its depth, its reach, its colour times its strength
    /// and its shadow's weight.
    std::array<float, 36> block(WorldPoint offset) const;
    /// @return `lampCones`: for each where it shines and the cosine of half its opening, -1 all round.
    std::array<float, 16> cones() const;
    /// @return `lampHalves`: half the length of each that is a strip, metres; of a large round body how near
    /// to it its light stops growing, below 0.
    Row halves() const;
    /// @return The storage buffer with the lists by tile.
    SDL_GPUBuffer* tiles() const {
        return tileRows.get();
    }
    size_t tileBytes() const {
        return capacity;
    }

    /// The lights that are seen (Lamp::seen): those behind the plane characters move in, drawn before the
    /// models and covered by what stands nearer, and the others, drawn over everything.
    enum class Bodies { Behind, InFront };
    bool any(Bodies which) const;
    /// @brief Draw them into the active pass on the canvas. @param halos A soft halo round each point lamp.
    void drawBodies(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, Bodies which, const Camera& camera,
                    const Viewport& viewport, const LatticeView& lattice, bool halos) const;

private:
    struct Ranked {
        const Lamp* lamp;
        double weight;
    };
    static float extent(const Lamp& lamp);
    static Row cone(const Lamp& lamp);
    static bool belongs(const Lamp& lamp, Bodies which);

    SDL_GPUDevice* device;
    Pipeline body;
    LevelDepths depths;
    std::vector<Ranked> ranked; ///< Those that reach the view, those with a channel first.
    std::vector<Lamp> channels;
    std::array<float, maxLamps> shadowWeights{};
    std::vector<std::vector<Row>> bins;
    int columns{};
    Uint32 capacity{};
    Buffer tileRows;
    GpuOwner<SDL_GPUTransferBuffer, SDL_ReleaseGPUTransferBuffer> staging;
};
} // namespace prkos::paint
