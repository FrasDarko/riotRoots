/// @file
/// @brief Internal: the models PainterlyRenderer draws (prkos/render/models.hpp) on the GPU. What is uploaded
/// for each model, and the pipelines that draw its instances into the sun's shadow lattice (modelDepth.frag)
/// and into the picture (model.frag), both placed by model.vert.
#pragma once
#include "gpuResources.hpp"
#include "prkos/render/models.hpp"

#include <array>
#include <map>
#include <optional>

namespace prkos::paint {
/// @brief How one pass places models: its target's view and the depths of the level.
struct ModelFrame {
    WorldPoint centre{}; ///< Level metres at the centre of the target.
    std::array<double, 2>
        scale{};              ///< 2 x pixels per metre over the target's width, minus that over its height.
    double rise{};            ///< Perspective::rise.
    double planeZ{};          ///< The depth of the gameplay plane, the terrain's units.
    double unitsPerMetre{24}; ///< The terrain's units per metre.
    double zLo{}, zSpan{1};   ///< The depth drawn at 0, and how many depths lie between 0 and 1.
};
/// @brief The shadow lattice and the daylight a colour pass lights models with (model.frag, bindings 5 to 8):
/// the softened sun's shadow, the lattice's depth, the lamps' shadows, the daylight.
using ModelLightMaps = std::array<SDL_GPUTextureSamplerBinding, 4>;

/// @brief The uploaded models of one device and the pipelines that draw them. Belongs to the graphics thread.
class ModelPass {
public:
    /// @param shaders The folder with model.vert.spv, model.frag.spv and modelDepth.frag.spv.
    /// @param depthStencil The format of the depth and stencil targets it draws with.
    /// @throws std::runtime_error when the shaders cannot be read or the pipelines not created.
    ModelPass(SDL_GPUDevice* device, const std::filesystem::path& shaders, SDL_GPUTextureFormat depthStencil);
    /// @brief Upload a model (PainterlyRenderer::uploadModel). @throws std::runtime_error naming the model.
    ModelHandle upload(const model::Model& model);
    void release(ModelHandle handle);

    /// @brief What an instance covers: a box around everything drawn of it (level metres, in the view's
    /// oblique projection), and the depths of its nearest and farthest points (metres behind the gameplay
    /// plane, at most and at least).
    struct Reach {
        Bounds drawn;
        double nearestM, farthestM;
    };
    /// @return Where an instance can reach, or nothing when it cannot be drawn: its handle is not live, or
    /// its palette has fewer matrices than the model has joints.
    std::optional<Reach> reach(const ModelInstance& instance, double rise) const;

    /// @brief Record the depth of `instances` into the active pass of the shadow lattice. The nearest faces
    /// into its depth (whose test keeps the nearest of rock, rooms and models), marking stencil bit 2 where a
    /// model is nearest; or with `backFaces` the farthest back faces where it is marked, into the lattice's
    /// `back` (R16 float). Blended surfaces cast no shadow; masked ones as if opaque.
    /// @pre The pass's stencil reference is 2.
    void drawDepth(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass,
                   std::span<const ModelInstance* const> instances, const ModelFrame& frame, bool backFaces,
                   RenderStats& stats) const;
    /// @brief Record the colour of `instances` into the active pass (its depth target cleared), opaque and
    /// masked surfaces first, blended ones after them without writing depth.
    /// @param sun The level's light in the frame centred on `frame.centre` (casting.frag's Sun block).
    /// @param lightMode Towards the sun (x right, y down, z towards the viewer) and the view.
    void drawColour(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass,
                    std::span<const ModelInstance* const> instances, const ModelFrame& frame,
                    const std::array<float, 56>& sun, const std::array<float, 4>& lightMode,
                    const ModelLightMaps& light, RenderStats& stats) const;
    /// @return The bytes of the uploaded textures, and of the vertex and index buffers.
    size_t textureBytes() const;
    size_t meshBytes() const;

private:
    /// A material as model.frag takes it: its five maps (borrowed from the model's textures or the defaults)
    /// and its constants (the Material block, without the light).
    struct Surface {
        std::array<SDL_GPUTexture*, 5> maps{};
        std::array<float, 20> constants{};
        bool blended{}, twoSided{};
    };
    struct Part {
        std::uint32_t firstIndex{}, indexCount{};
        std::uint32_t surface{}; ///< Index into GpuModel::surfaces.
    };
    struct GpuModel {
        Buffer vertices, indices;
        std::vector<Texture> textures;
        std::vector<Surface> surfaces;
        std::vector<Part> parts;
        std::size_t joints{};
        /// Around the vertices each joint moves, as modelled: their centre, and how far the farthest lies
        /// from it (negative for a joint that moves none).
        struct Sphere {
            std::array<double, 3> centre{};
            double radius{-1};
        };
        std::vector<Sphere> spheres;
        size_t textureBytes{}, meshBytes{};
    };
    const GpuModel* find(const ModelInstance& instance) const;
    /// Push an instance's placement and palette (model.vert) and bind its buffers.
    void place(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const ModelInstance& instance,
               const GpuModel& model, const ModelFrame& frame) const;

    SDL_GPUDevice* device;
    Pipeline depth, back; ///< Into the shadow lattice: the nearest faces, and the back faces behind them.
    /// Colour: one-sided and two-sided, opaque (writing depth) and blended (not writing it).
    std::array<Pipeline, 4> colour;
    Sampler sampler;
    Texture white, whiteLinear, flatNormal; ///< The maps of a material without its own.
    std::map<std::uint32_t, GpuModel> models;
    std::uint32_t nextId = 1;
};
} // namespace prkos::paint
