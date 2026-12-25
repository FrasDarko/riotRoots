/// @file
/// @brief Internal: the models PainterlyRenderer draws (prkos/render/models.hpp) on the GPU. What is uploaded
/// for each model, the capsules its shadow is cast from (capsules.glsl), and the pipelines that draw its
/// instances into the picture (model.vert, model.frag).
#pragma once
#include "gpuResources.hpp"
#include "prkos/render/models.hpp"

#include <array>
#include <map>
#include <optional>
#include <vector>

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
/// @brief The floats of the level's light as the shaders that light a surface take it (surfaceLight.glsl's
/// Sun block): the shadow lattice, the level's light, the lamps, the daylight and the sky's light.
inline constexpr std::size_t sunFloats = 84;
/// @brief What the level casts on models, as a colour pass looks it up: the daylight (model.frag, binding
/// 5), the lattice's depth (binding 6: where the sky shows through the rear windows), and the shadows the
/// rock and the buildings cast at the ends of the models' capsules (model.vert).
struct ModelLightMaps {
    SDL_GPUTextureSamplerBinding daylight, capsuleEnds, latticeDepth;
    SDL_GPUBuffer* lampTiles;
};
/// @brief A part of a model's shadow (ModelPass::capsules): the points within `radius` of the segment from
/// `a` to `b`, in level metres as the model lies, not as it is drawn: x right, y down, z behind the gameplay
/// plane.
struct Capsule {
    std::array<double, 3> a{}, b{};
    double radius{};
};

/// @brief The uploaded models of one device and the pipelines that draw them. Belongs to the graphics thread.
class ModelPass {
public:
    /// @param shaders The folder with model.vert.spv and model.frag.spv.
    /// @param depth The format of the depth targets it draws with.
    /// @throws std::runtime_error when the shaders cannot be read or the pipelines not created.
    ModelPass(SDL_GPUDevice* device, const std::filesystem::path& shaders, SDL_GPUTextureFormat depth);
    /// @brief Upload a model (PainterlyRenderer::uploadModel). @throws std::runtime_error naming the model.
    ModelHandle upload(const model::Model& model, std::span<const int> shadowJoints);
    ModelHandle uploadMaps(const model::Model& material);
    void release(ModelHandle handle);

    /// @return A box around everything drawn of an instance (level metres, in the view's oblique projection),
    /// or nothing when it cannot be drawn: its handle is not live, or its palette has fewer matrices than the
    /// model has joints.
    std::optional<Bounds> reach(const ModelInstance& instance, double rise) const;
    /// @brief The most capsules a model's shadow is cast from.
    static constexpr std::size_t capsulesPerModel = 32;
    /// @brief Append the instance's shadow capsules, each moved by its owner's matrix. Upload keeps
    /// the largest capsulesPerModel, none thinner than a sixth of the thickest. Nothing for an
    /// instance reach() refuses.
    void capsules(const ModelInstance& instance, std::vector<Capsule>& out) const;
    /// @brief Record the colour of `instances` into the active pass (its depth target cleared), opaque and
    /// masked surfaces first, blended ones after them without writing depth.
    /// @param casters For each of `instances` its index among the models whose capsules `shadows` holds (it
    /// casts no shadow on itself), or -1.
    /// @param sun The level's light in the frame centred on `frame.centre` (surfaceLight.glsl's Sun block).
    /// @param shadows The shadows' block in the same frame (model.vert's Shadows).
    /// @param lightMode Towards the sun (x right, y down, z towards the viewer) and the view.
    void drawColour(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass,
                    std::span<const ModelInstance* const> instances, std::span<const int> casters,
                    const ModelFrame& frame, const std::array<float, sunFloats>& sun,
                    std::span<const float> shadows, const std::array<float, 4>& lightMode,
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
        bool blended{}, twoSided{}, opaque{};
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
        /// A shadow capsule in model space and the joint that moves it.
        struct Bone {
            std::uint32_t joint{};
            Capsule capsule;
        };
        std::vector<Bone> bones;
        size_t textureBytes{}, meshBytes{};
    };
    void surfaces(const model::Model& m, GpuModel& g);
    const GpuModel* find(const ModelInstance& instance) const;
    /// Push an instance's placement and palette (model.vert), with its index among the models casting
    /// shadows (or -1), and bind its buffers.
    void place(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const ModelInstance& instance,
               const GpuModel& model, const ModelFrame& frame, int caster) const;

    SDL_GPUDevice* device;
    /// Colour: one-sided and two-sided, opaque (writing depth) and blended (not writing it).
    std::array<Pipeline, 4> colour;
    std::array<Pipeline, 2> firstAtDepth;
    Sampler sampler;
    Texture white, whiteLinear, flatNormal; ///< The maps of a material without its own.
    std::map<std::uint32_t, GpuModel> models;
    std::uint32_t nextId = 1;
};
} // namespace prkos::paint
