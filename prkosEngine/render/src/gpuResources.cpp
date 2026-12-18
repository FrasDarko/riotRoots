#include "gpuResources.hpp"
#include <algorithm>
#include <bit>
#include <cstring>
#include <stdexcept>
namespace prkos::paint {
void requireGpu(bool ok, const char* operation) {
    if (!ok) {
        throw std::runtime_error(std::string(operation) + ": " + SDL_GetError());
    }
}
Shader loadShader(SDL_GPUDevice* device, const std::filesystem::path& path, SDL_GPUShaderStage stage,
                  unsigned samples, unsigned uniforms) {
    size_t size = 0;
    std::unique_ptr<void, decltype(&SDL_free)> bytes(SDL_LoadFile(path.string().c_str(), &size), SDL_free);
    requireGpu(bool(bytes), "Read casting shader");
    SDL_GPUShaderCreateInfo info{};
    info.code = static_cast<const Uint8*>(bytes.get());
    info.code_size = size;
    info.entrypoint = "main";
    info.format = SDL_GPU_SHADERFORMAT_SPIRV;
    info.stage = stage;
    info.num_samplers = samples;
    info.num_uniform_buffers = uniforms;
    Shader shader{SDL_CreateGPUShader(device, &info), {device}};
    requireGpu(bool(shader), "Create casting shader");
    return shader;
}
namespace {
using Transfer = GpuOwner<SDL_GPUTransferBuffer, SDL_ReleaseGPUTransferBuffer>;
Transfer stage(SDL_GPUDevice* device, const void* data, Uint32 size) {
    SDL_GPUTransferBufferCreateInfo info{};
    info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    info.size = size;
    Transfer transfer{SDL_CreateGPUTransferBuffer(device, &info), {device}};
    requireGpu(bool(transfer), "Allocate transfer buffer");
    auto* dst = SDL_MapGPUTransferBuffer(device, transfer.get(), false);
    requireGpu(dst != nullptr, "Map upload buffer");
    std::memcpy(dst, data, size);
    SDL_UnmapGPUTransferBuffer(device, transfer.get());
    return transfer;
}
using Image = std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)>;
// A PNG read from `source` (closed here) as RGBA8, or null when it cannot be decoded (SDL_GetError says why).
Image decodePng(SDL_IOStream* source) {
    Image raw{source ? SDL_LoadPNG_IO(source, true) : nullptr, SDL_DestroySurface};
    if (!raw) {
        return raw;
    }
    Image rgba{SDL_ConvertSurface(raw.get(), SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface};
    requireGpu(bool(rgba), "Convert PNG layout");
    return rgba;
}
Image decode(const std::filesystem::path& file, int w, int h) {
    Image rgba = decodePng(SDL_IOFromFile(file.string().c_str(), "rb"));
    if (!rgba) {
        throw std::invalid_argument("Cannot decode " + file.string() + ": " + SDL_GetError());
    }
    if (rgba->w != w || rgba->h != h) {
        throw std::invalid_argument("Map dimensions disagree with registration: " + file.string());
    }
    return rgba;
}
} // namespace
bool decodePng(std::span<const std::uint8_t> encoded, std::vector<Uint8>& rgba, Uint32& w, Uint32& h) {
    const Image image = decodePng(SDL_IOFromConstMem(encoded.data(), encoded.size()));
    if (!image) {
        return false;
    }
    w = Uint32(image->w);
    h = Uint32(image->h);
    rgba.resize(size_t(w) * h * 4);
    for (Uint32 y = 0; y < h; ++y) {
        std::memcpy(rgba.data() + size_t(y) * w * 4,
                    static_cast<const Uint8*>(image->pixels) + size_t(y) * image->pitch, size_t(w) * 4);
    }
    return true;
}
SDL_GPUColorTargetDescription paintTarget(bool mask) {
    SDL_GPUColorTargetDescription target{};
    target.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    auto& blend = target.blend_state;
    // The parity pass has no color writes.
    blend.enable_color_write_mask = mask;
    blend.color_write_mask = 0;
    blend.enable_blend = !mask;
    blend.src_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
    blend.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    blend.color_blend_op = SDL_GPU_BLENDOP_ADD;
    blend.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
    blend.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    blend.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
    return target;
}
Texture uploadTexture(SDL_GPUDevice* device, const std::vector<Uint8>& bytes, Uint32 w, Uint32 h, bool srgb,
                      size_t& allocated, Uint32 layers, bool mips) {
    SDL_GPUTextureCreateInfo info{};
    info.type = layers ? SDL_GPU_TEXTURETYPE_2D_ARRAY : SDL_GPU_TEXTURETYPE_2D;
    info.width = w;
    info.height = h;
    info.layer_count_or_depth = std::max(1u, layers);
    info.num_levels = mips ? std::bit_width(std::max(w, h)) : 1;
    info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
    info.format = srgb ? SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM_SRGB : SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    Texture texture{SDL_CreateGPUTexture(device, &info), {device}};
    requireGpu(bool(texture), "Create registered material texture");
    auto transfer = stage(device, bytes.data(), static_cast<Uint32>(bytes.size()));
    auto* cmd = SDL_AcquireGPUCommandBuffer(device);
    requireGpu(cmd != nullptr, "Acquire texture upload command");
    auto* copy = SDL_BeginGPUCopyPass(cmd);
    for (Uint32 layer = 0; layer < info.layer_count_or_depth; ++layer) {
        SDL_GPUTextureTransferInfo source{transfer.get(), layer * w * h * 4, w, h};
        SDL_GPUTextureRegion target{};
        target.texture = texture.get();
        target.layer = layer;
        target.w = w;
        target.h = h;
        target.d = 1;
        SDL_UploadToGPUTexture(copy, &source, &target, false);
    }
    SDL_EndGPUCopyPass(copy);
    if (info.num_levels > 1) {
        SDL_GenerateMipmapsForGPUTexture(cmd, texture.get());
    }
    requireGpu(SDL_SubmitGPUCommandBuffer(cmd), "Submit texture upload");
    for (unsigned level = 0; level < info.num_levels; ++level) {
        allocated +=
            size_t(std::max(1u, w >> level)) * std::max(1u, h >> level) * 4 * info.layer_count_or_depth;
    }
    return texture;
}
Texture uploadPixels(SDL_GPUDevice* device, const void* pixels, Uint32 w, Uint32 h,
                     SDL_GPUTextureFormat format, Uint32 pixelBytes, size_t& allocated) {
    TextureUploads uploads(device);
    auto texture = uploads.add(pixels, w, h, format, pixelBytes, allocated);
    uploads.submit();
    return texture;
}
TextureUploads::~TextureUploads() {
    try {
        submit();
    } catch (const std::exception& failure) {
        SDL_Log("Texture uploads: %s", failure.what());
    }
}
void TextureUploads::submit() {
    if (!cmd) {
        return;
    }
    SDL_EndGPUCopyPass(copy);
    const bool ok = SDL_SubmitGPUCommandBuffer(cmd);
    cmd = nullptr;
    copy = nullptr;
    for (auto* transfer : staged) {
        SDL_ReleaseGPUTransferBuffer(device, transfer);
    }
    staged.clear();
    requireGpu(ok, "Submit texture uploads");
}
Texture TextureUploads::add(const void* pixels, Uint32 w, Uint32 h, SDL_GPUTextureFormat format,
                            Uint32 pixelBytes, size_t& allocated) {
    SDL_GPUTextureCreateInfo info{};
    info.type = SDL_GPU_TEXTURETYPE_2D;
    info.width = w;
    info.height = h;
    info.layer_count_or_depth = 1;
    info.num_levels = 1;
    info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
    info.format = format;
    Texture texture{SDL_CreateGPUTexture(device, &info), {device}};
    requireGpu(bool(texture), "Create texture");
    const Uint32 size = w * h * pixelBytes;
    auto transfer = stage(device, pixels, size);
    if (!cmd) {
        cmd = SDL_AcquireGPUCommandBuffer(device);
        requireGpu(cmd != nullptr, "Acquire texture upload command");
        copy = SDL_BeginGPUCopyPass(cmd);
    }
    SDL_GPUTextureTransferInfo source{transfer.get(), 0, w, h};
    SDL_GPUTextureRegion target{};
    target.texture = texture.get();
    target.w = w;
    target.h = h;
    target.d = 1;
    SDL_UploadToGPUTexture(copy, &source, &target, false);
    staged.push_back(transfer.release());
    allocated += size;
    return texture;
}
Buffer uploadMesh(SDL_GPUDevice* device, std::span<const Vertex> vertices) {
    return uploadBuffer(device, std::as_bytes(vertices), SDL_GPU_BUFFERUSAGE_VERTEX);
}
Buffer uploadBuffer(SDL_GPUDevice* device, std::span<const std::byte> bytes, SDL_GPUBufferUsageFlags usage) {
    if (bytes.size() > UINT32_MAX) {
        throw std::length_error("Vertex or index buffer exceeds SDL limit");
    }
    const auto size = static_cast<Uint32>(bytes.size());
    auto transfer = stage(device, bytes.data(), size);
    SDL_GPUBufferCreateInfo info{};
    info.usage = usage;
    info.size = size;
    Buffer buffer{SDL_CreateGPUBuffer(device, &info), {device}};
    requireGpu(bool(buffer), "Create vertex or index buffer");
    auto* cmd = SDL_AcquireGPUCommandBuffer(device);
    requireGpu(cmd != nullptr, "Acquire mesh upload command");
    auto* copy = SDL_BeginGPUCopyPass(cmd);
    SDL_GPUTransferBufferLocation source{transfer.get(), 0};
    SDL_GPUBufferRegion dest{buffer.get(), 0, size};
    SDL_UploadToGPUBuffer(copy, &source, &dest, false);
    SDL_EndGPUCopyPass(copy);
    requireGpu(SDL_SubmitGPUCommandBuffer(cmd), "Submit mesh upload");
    return buffer;
}
PackedMaps packMaps(const std::filesystem::path& folder, const Registration& d, bool compactConstants) {
    const auto [w, h] = d.pixels;
    std::map<std::string, Image> maps;
    for (const auto& [role, name] : d.maps) {
        maps.emplace(role, decode(folder / name, w, h));
    }
    // Only pigment RGB uses sRGB decoding. Preserve all three linear normal components
    // and register height in their alpha. Industrial roughness and masks share a separate map.
    std::vector<Uint8> color(size_t(w) * h * 4);
    // An albedo-only registration has two spatially constant companion textures at every mip.
    // Store their exact RGBA8 texels once. Full registrations retain every source sample.
    const bool compact = compactConstants && d.maps.size() == 1;
    std::vector<Uint8> detail =
        compact ? std::vector<Uint8>{128, 128, 255, 0} : std::vector<Uint8>(color.size());
    std::vector<Uint8> response =
        compact ? std::vector<Uint8>{179, 0, 0, 255} : std::vector<Uint8>(color.size());
    auto image = [&](const char* role) {
        auto it = maps.find(role);
        return it == maps.end() ? nullptr : it->second.get();
    };
    auto* pigment = image("albedo");
    auto* normals = image("normal");
    auto* height = image("height");
    auto* rough = image("roughness");
    // A brass mask and a metal map are the same channel: how much of the surface is bare metal.
    auto* brass = image("brass-mask") ? image("brass-mask") : image("metal");
    auto* transmission = image("transmission");
    auto* id = image("id");
    for (int y = 0; y < h; ++y) {
        auto row = [&](SDL_Surface* s) {
            return s ? static_cast<const Uint8*>(s->pixels) + size_t(y) * s->pitch : nullptr;
        };
        const auto* n = row(normals);
        const auto* z = row(height);
        const auto* r = row(rough);
        const auto* m = row(brass);
        const auto* t = row(transmission);
        const auto* e = row(id);
        std::memcpy(color.data() + size_t(y) * w * 4, row(pigment), size_t(w) * 4);
        if (compact) {
            continue;
        }
        for (int x = 0; x < w; ++x) {
            const auto k = (size_t(y) * w + x) * 4;
            detail[k] = n ? n[x * 4] : 128;
            detail[k + 1] = n ? n[x * 4 + 1] : 128;
            detail[k + 2] = n ? n[x * 4 + 2] : 255;
            detail[k + 3] = z ? z[x * 4] : 0;
            response[k] = r ? r[x * 4] : 179;
            response[k + 1] = m ? m[x * 4] : 0;
            response[k + 2] = t ? t[x * 4] : 0;
            response[k + 3] = e ? e[x * 4] : 255;
        }
    }
    return {std::move(color), std::move(detail), std::move(response)};
}
SurfaceMaps neutralMaps(SDL_GPUDevice* device) {
    SurfaceMaps result;
    result.albedo = uploadTexture(device, {102, 105, 105, 255}, 1, 1, true, result.bytes);
    result.relief = uploadTexture(device, {128, 128, 255, 0}, 1, 1, false, result.bytes);
    result.response = uploadTexture(device, {190, 0, 0, 255}, 1, 1, false, result.bytes);
    SDL_GPUSamplerCreateInfo settings{};
    result.sampler = {SDL_CreateGPUSampler(device, &settings), {device}};
    requireGpu(bool(result.sampler), "Create fallback sampler");
    result.constantHeight = true;
    return result;
}
namespace {
// Average each 2 × 2 block of an RGBA8 image with even sides, as the first mip level would.
std::vector<Uint8> halve(const std::vector<Uint8>& source, int w, int h) {
    std::vector<Uint8> out(size_t(w / 2) * size_t(h / 2) * 4);
    for (int y = 0; y < h / 2; ++y) {
        const auto* upper = source.data() + size_t(2 * y) * size_t(w) * 4;
        const auto* lower = upper + size_t(w) * 4;
        auto* target = out.data() + size_t(y) * size_t(w / 2) * 4;
        for (int x = 0; x < w / 2 * 4; ++x) {
            const int k = x / 4 * 8 + x % 4;
            target[x] = Uint8((upper[k] + upper[k + 4] + lower[k] + lower[k + 4] + 2) / 4);
        }
    }
    return out;
}
} // namespace
SurfaceMaps loadMaps(SDL_GPUDevice* device, const std::filesystem::path& folder, const Registration& d,
                     RenderStats& stats, double texelsPerMetre) {
    auto start = SDL_GetTicksNS();
    auto [w, h] = d.pixels;
    auto [color, detail, response] = packMaps(folder, d, true);
    const bool constant = detail.size() == 4;
    while (texelsPerMetre > 0 && d.repeat != Repeat::None && w % 2 == 0 && h % 2 == 0 &&
           w / d.sizeM.x > texelsPerMetre && h / d.sizeM.y > texelsPerMetre) {
        color = halve(color, w, h);
        if (!constant) {
            detail = halve(detail, w, h);
            response = halve(response, w, h);
        }
        w /= 2;
        h /= 2;
    }
    stats.decodeMs += double(SDL_GetTicksNS() - start) / 1e6;
    start = SDL_GetTicksNS();
    SurfaceMaps result;
    result.albedo = uploadTexture(device, color, w, h, true, result.bytes);
    result.relief = uploadTexture(device, detail, constant ? 1 : w, constant ? 1 : h, false, result.bytes);
    result.response =
        uploadTexture(device, response, constant ? 1 : w, constant ? 1 : h, false, result.bytes);
    result.constantHeight = !d.maps.contains("height");
    SDL_GPUSamplerCreateInfo sampler{};
    sampler.min_filter = sampler.mag_filter = SDL_GPU_FILTER_LINEAR;
    sampler.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR;
    sampler.max_lod = 32;
    sampler.address_mode_u = d.repeat == Repeat::Both || d.repeat == Repeat::Along
                                 ? SDL_GPU_SAMPLERADDRESSMODE_REPEAT
                                 : SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    sampler.address_mode_v = d.repeat == Repeat::Both ? SDL_GPU_SAMPLERADDRESSMODE_REPEAT
                                                      : SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    result.sampler = {SDL_CreateGPUSampler(device, &sampler), {device}};
    requireGpu(bool(result.sampler), "Create material sampler");
    stats.uploadMs += double(SDL_GetTicksNS() - start) / 1e6;
    return result;
}
LayerMaps loadLayers(SDL_GPUDevice* device, const std::filesystem::path& folder, const LayerPack& pack,
                     RenderStats& stats) {
    auto start = SDL_GetTicksNS();
    LayerMaps result;
    std::vector<Uint8> albedo, relief, breakup;
    Uint32 layers = 1, w = 1, h = 1, fieldW = 1, fieldH = 1;
    if (pack.layers.empty()) {
        // Nothing to reveal: a neutral layer, and breakup fields in which nothing ever appears.
        albedo = {128, 128, 128, 0};
        relief = {128, 128, 179, 0};
        breakup.assign(8, 0);
    } else {
        layers = Uint32(pack.layers.size());
        w = Uint32(pack.layers.front().pixels[0]);
        h = Uint32(pack.layers.front().pixels[1]);
        for (const auto& layer : pack.layers) {
            auto [color, detail, response] = packMaps(folder, layer);
            for (size_t k = 0; k < color.size(); k += 4) {
                color[k + 3] = response[k + 1];
                detail[k + 2] = response[k];
            }
            albedo.insert(albedo.end(), color.begin(), color.end());
            relief.insert(relief.end(), detail.begin(), detail.end());
        }
        fieldW = Uint32(pack.breakup.front().pixels[0]);
        fieldH = Uint32(pack.breakup.front().pixels[1]);
        breakup.assign(size_t(fieldW) * fieldH * 8, 0);
        for (size_t field = 0; field < pack.breakup.size(); ++field) {
            const auto& f = pack.breakup[field];
            const auto image = decode(folder / f.maps.at("growth"), int(fieldW), int(fieldH));
            const size_t offset = field < 4 ? field : size_t(fieldW) * fieldH * 4;
            for (Uint32 y = 0; y < fieldH; ++y) {
                const auto* row = static_cast<const Uint8*>(image->pixels) + size_t(y) * image->pitch;
                for (Uint32 x = 0; x < fieldW; ++x) {
                    breakup[offset + (size_t(y) * fieldW + x) * 4] = row[x * 4];
                }
            }
        }
    }
    // Four greyscale maps of each field as the channels of one layer; `empty` where the pack has none.
    const auto gather = [&](std::span<const Registration> fields, const auto& names, Uint8 empty, Uint32& fw,
                            Uint32& fh) {
        if (fields.empty()) {
            fw = fh = 1;
            return std::vector<Uint8>(4, empty);
        }
        fw = Uint32(fields.front().pixels[0]);
        fh = Uint32(fields.front().pixels[1]);
        std::vector<Uint8> packed(size_t(fw) * fh * 4 * fields.size());
        for (size_t f = 0; f < fields.size(); ++f) {
            for (size_t c = 0; c < 4; ++c) {
                const auto image =
                    decode(folder / fields[f].maps.at(std::string(names[c])), int(fw), int(fh));
                for (Uint32 y = 0; y < fh; ++y) {
                    const auto* row = static_cast<const Uint8*>(image->pixels) + size_t(y) * image->pitch;
                    for (Uint32 x = 0; x < fw; ++x) {
                        packed[((f * fh + y) * fw + x) * 4 + c] = row[x * 4];
                    }
                }
            }
        }
        return packed;
    };
    Uint32 coatW, coatH, brushW, brushH;
    const auto coats = gather(pack.coats, coatMaps, 0, coatW, coatH);
    const auto brushwork =
        gather(pack.brushwork.maps.empty() ? std::span<const Registration>{} : std::span(&pack.brushwork, 1),
               brushworkMaps, 128, brushW, brushH);
    stats.decodeMs += double(SDL_GetTicksNS() - start) / 1e6;
    start = SDL_GetTicksNS();
    result.albedo = uploadTexture(device, albedo, w, h, true, result.bytes, layers);
    result.relief = uploadTexture(device, relief, w, h, false, result.bytes, layers);
    result.breakup = uploadTexture(device, breakup, fieldW, fieldH, false, result.bytes, 2);
    result.coats = uploadTexture(device, coats, coatW, coatH, false, result.bytes,
                                 Uint32(std::max<size_t>(pack.coats.size(), 1)));
    result.brushwork = uploadTexture(device, brushwork, brushW, brushH, false, result.bytes);
    SDL_GPUSamplerCreateInfo sampler{};
    sampler.min_filter = sampler.mag_filter = SDL_GPU_FILTER_LINEAR;
    sampler.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR;
    sampler.max_lod = 32;
    sampler.address_mode_u = sampler.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
    result.sampler = {SDL_CreateGPUSampler(device, &sampler), {device}};
    requireGpu(bool(result.sampler), "Create layer sampler");
    stats.uploadMs += double(SDL_GetTicksNS() - start) / 1e6;
    return result;
}
} // namespace prkos::paint
