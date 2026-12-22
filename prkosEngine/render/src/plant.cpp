#include "prkos/render/plant.hpp"
#include "gpuResources.hpp"

namespace prkos::paint {
struct PlantPreview::Impl {
    SDL_GPUDevice* device;
    SDL_Renderer* renderer;
    Pipeline pipeline;
    Buffer buffer;
    Uint32 count{};
    std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> texture{nullptr, SDL_DestroyTexture};
    SDL_GPUTexture* target{};
    Impl(SDL_GPUDevice* gpu, SDL_Renderer* compositor, const std::filesystem::path& assets)
        : device(gpu), renderer(compositor) {
        using vegetation::Vertex;
        auto vertex = loadShader(device, assets / "shaders/plant.vert.spv", SDL_GPU_SHADERSTAGE_VERTEX, 0, 1);
        auto fragment =
            loadShader(device, assets / "shaders/plant.frag.spv", SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 0);
        const SDL_GPUVertexBufferDescription layout{0, sizeof(Vertex), SDL_GPU_VERTEXINPUTRATE_VERTEX, 0};
        const SDL_GPUVertexAttribute fields[] = {
            {0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, offsetof(Vertex, arc)},
            {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, offsetof(Vertex, start)},
            {2, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, offsetof(Vertex, colour)},
            {3, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, offsetof(Vertex, normal)},
            {4, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, offsetof(Vertex, uv)}};
        auto canvas = paintTarget(false);
        SDL_GPUGraphicsPipelineCreateInfo info{};
        info.vertex_shader = vertex.get();
        info.fragment_shader = fragment.get();
        info.vertex_input_state = {&layout, 1, fields, 5};
        info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
        info.target_info.color_target_descriptions = &canvas;
        info.target_info.num_color_targets = 1;
        pipeline = {SDL_CreateGPUGraphicsPipeline(device, &info), {device}};
        requireGpu(bool(pipeline), "Create plant pipeline");
    }
};
PlantPreview::PlantPreview(SDL_GPUDevice* device, SDL_Renderer* renderer, const std::filesystem::path& assets)
    : impl(std::make_unique<Impl>(device, renderer, assets)) {}
PlantPreview::~PlantPreview() = default;
void PlantPreview::upload(const vegetation::Mesh& mesh) {
    impl->buffer = uploadBuffer(impl->device, std::as_bytes(std::span(mesh)), SDL_GPU_BUFFERUSAGE_VERTEX);
    impl->count = Uint32(mesh.size());
}
SDL_Texture* PlantPreview::draw(const vegetation::Pose& pose, int width, int height, float x, float y,
                                float pixelsPerMetre) {
    auto& p = *impl;
    if (!p.texture || p.texture->w != width || p.texture->h != height) {
        p.texture.reset(
            SDL_CreateTexture(p.renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, width, height));
        requireGpu(bool(p.texture), "Create plant preview");
        p.target = static_cast<SDL_GPUTexture*>(SDL_GetPointerProperty(
            SDL_GetTextureProperties(p.texture.get()), SDL_PROP_TEXTURE_GPU_TEXTURE_POINTER, nullptr));
        requireGpu(p.target != nullptr, "Borrow plant target");
        requireGpu(SDL_SetTextureBlendMode(p.texture.get(), SDL_BLENDMODE_BLEND_PREMULTIPLIED),
                   "Set plant blend");
    }
    struct Uniforms {
        vegetation::Pose pose;
        std::array<float, 4> view;
    };
    const Uniforms uniforms{
        pose,
        {2 * x / width - 1, 1 - 2 * y / height, 2 * pixelsPerMetre / width, 2 * pixelsPerMetre / height}};
    static_assert(sizeof(Uniforms) == 160);
    auto* cmd = SDL_AcquireGPUCommandBuffer(p.device);
    requireGpu(cmd != nullptr, "Record plant preview");
    SDL_GPUColorTargetInfo target{};
    target.texture = p.target;
    target.load_op = SDL_GPU_LOADOP_CLEAR;
    target.store_op = SDL_GPU_STOREOP_STORE;
    auto* pass = SDL_BeginGPURenderPass(cmd, &target, 1, nullptr);
    SDL_BindGPUGraphicsPipeline(pass, p.pipeline.get());
    SDL_GPUBufferBinding binding{p.buffer.get(), 0};
    SDL_BindGPUVertexBuffers(pass, 0, &binding, 1);
    SDL_PushGPUVertexUniformData(cmd, 0, &uniforms, sizeof(uniforms));
    SDL_DrawGPUPrimitives(pass, p.count, 1, 0, 0);
    SDL_EndGPURenderPass(pass);
    requireGpu(SDL_SubmitGPUCommandBuffer(cmd), "Submit plant preview");
    return p.texture.get();
}
} // namespace prkos::paint
