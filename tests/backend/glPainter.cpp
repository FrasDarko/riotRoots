#include "glPainter.hpp"
#include "../../src/render/gpuResources.hpp"
#include "glFunctions.hpp"
#include <algorithm>
#include <bit>
#include <fstream>
#include <iterator>

namespace evaluation {
namespace {
using namespace riot;
using namespace riot::paint;
double elapsed(Uint64 start) {
    return double(SDL_GetTicksNS() - start) / 1e6;
}
std::string readShader(const std::filesystem::path& path) {
    std::ifstream file(path);
    if (!file) {
        throw std::runtime_error("Cannot open " + path.string());
    }
    return {std::istreambuf_iterator<char>(file), {}};
}
GLuint compile(const GlFunctions& gl, GLenum stage, const std::string& source) {
    auto shader = gl.createShader(stage);
    auto* text = source.c_str();
    gl.shaderSource(shader, 1, &text, nullptr);
    gl.compileShader(shader);
    GLint ok{};
    gl.getShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2048]{};
        gl.getShaderInfoLog(shader, sizeof(log), nullptr, log);
        throw std::runtime_error(log);
    }
    return shader;
}
GLuint link(const GlFunctions& gl, const std::string& vertex, const std::string& fragment) {
    auto program = gl.createProgram();
    for (const auto& [stage, text] :
         {std::pair{GL_VERTEX_SHADER, &vertex}, {GL_FRAGMENT_SHADER, &fragment}}) {
        auto shader = compile(gl, stage, *text);
        gl.attachShader(program, shader);
        gl.deleteShader(shader);
    }
    gl.linkProgram(program);
    GLint ok{};
    gl.getProgramiv(program, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048]{};
        gl.getProgramInfoLog(program, sizeof(log), nullptr, log);
        throw std::runtime_error(log);
    }
    return program;
}
bool intersects(const organic::Bounds& a, const organic::Bounds& b) {
    return a.left <= b.right && a.right >= b.left && a.top <= b.bottom && a.bottom >= b.top;
}
organic::Bounds vertexBounds(std::span<const Vertex> vertices) {
    organic::Bounds bounds{1e30, -1e30, 1e30, -1e30};
    for (const auto& v : vertices) {
        bounds.left = std::min(bounds.left, double(v.x));
        bounds.right = std::max(bounds.right, double(v.x));
        bounds.top = std::min(bounds.top, double(v.y));
        bounds.bottom = std::max(bounds.bottom, double(v.y));
    }
    return bounds;
}
// Paint operations may cross each other only if their complete triangle bounds are disjoint.
// Consecutive same-material draws in the resulting topological order become one contiguous range.
void batchDisjoint(Mesh& mesh) {
    std::vector<organic::Bounds> bounds;
    for (const auto& batch : mesh.batches) {
        bounds.push_back(vertexBounds(std::span(mesh.vertices).subspan(batch.first, batch.count)));
    }
    std::vector<size_t> pending;
    for (size_t i = 0; i < bounds.size(); ++i) {
        pending.push_back(i);
    }
    std::vector<Vertex> vertices(mesh.vertices.begin(), mesh.vertices.begin() + mesh.maskCount);
    vertices.reserve(mesh.vertices.size());
    std::vector<Batch> batches;
    while (!pending.empty()) {
        auto next = pending.begin();
        if (!batches.empty()) {
            for (auto it = pending.begin(); it != pending.end(); ++it) {
                if (mesh.batches[*it].material == batches.back().material &&
                    std::none_of(pending.begin(), it,
                                 [&](size_t prior) { return intersects(bounds[prior], bounds[*it]); })) {
                    next = it;
                    break;
                }
            }
        }
        const auto source = mesh.batches[*next];
        if (batches.empty() || batches.back().material != source.material) {
            batches.push_back({source.material, static_cast<GLuint>(vertices.size()), 0});
        }
        batches.back().count += source.count;
        const auto first = mesh.vertices.begin() + source.first;
        vertices.insert(vertices.end(), first, first + source.count);
        pending.erase(next);
    }
    mesh.vertices = std::move(vertices);
    mesh.batches = std::move(batches);
}
struct Chunk {
    organic::Bounds bounds;
    GLuint first, count;
};
struct Range {
    size_t begin, end;
};
} // namespace
struct GlPainter::Impl {
    // The context exclusively owns every GL name. Its destruction also retires partially initialized
    // objects on failure. Target, buffer and query names are reused across every scene and resize.
    std::unique_ptr<SDL_GLContextState, decltype(&SDL_GL_DestroyContext)> context;
    GlFunctions gl;
    std::filesystem::path assets;
    Catalog catalog;
    GLuint mask{}, paint{}, composite{}, vao{}, buffer{}, query{};
    GLint maskCamera{}, paintCamera{};
    std::array<GLint, 3> parameters{};
    bool timer{}, measureCoverage{};
    std::array<GLuint, 2> sampleQueries{};
    std::array<GLuint, 2> frames{}, colors{};
    GLuint stencil{};
    int width{}, height{};
    size_t mapBytes{}, meshBytes{};
    std::array<std::array<GLuint, 3>, size_t(Material::Count)> textures{};
    std::shared_ptr<const organic::Structure> identity;
    Mesh mesh;
    bool batched{};
    std::vector<Chunk> chunks;
    std::vector<Range> ranges;
    explicit Impl(SDL_Window* window, const std::filesystem::path& folder)
        : context(createContext(window), SDL_GL_DestroyContext), assets(folder),
          catalog(loadCatalog(folder / "materials/catalog.json")) {
        GLint profile{}, major{}, minor{}, bits{};
        gl.getIntegerv(GL_CONTEXT_PROFILE_MASK, &profile);
        gl.getIntegerv(GL_MAJOR_VERSION, &major);
        gl.getIntegerv(GL_MINOR_VERSION, &minor);
        if (!(profile & GL_CONTEXT_CORE_PROFILE_BIT) || major < 3 || (major == 3 && minor < 3)) {
            throw std::runtime_error("OpenGL core 3.3 required");
        }
        gl.getQueryiv(GL_TIME_ELAPSED, GL_QUERY_COUNTER_BITS, &bits);
        timer = bits > 0;
        SDL_Log("GL %s | %s | %s | elapsed query bits %d", gl.getString(GL_VERSION),
                gl.getString(GL_RENDERER), gl.getString(GL_SHADING_LANGUAGE_VERSION), bits);
        const auto vertex = readShader(folder / "casting.vert.330");
        mask = link(gl, vertex, readShader(folder / "parity.frag.330"));
        paint = link(gl, vertex, readShader(folder / "casting.frag.330"));
        maskCamera = gl.getUniformLocation(mask, "camera");
        paintCamera = gl.getUniformLocation(paint, "camera");
        gl.useProgram(paint);
        int unit = 0;
        for (auto name : {"pigment", "reliefMap", "responseMap"}) {
            gl.uniform1i(gl.getUniformLocation(paint, name), unit++);
        }
        int index = 0;
        for (auto name : {"sizeReliefPlane", "lightMode", "slotScale"}) {
            parameters[index++] = gl.getUniformLocation(paint, name);
        }
        // A single triangle covers the destination without a diagonal seam. Source/destination
        // texel centres coincide and the same straight-alpha operator as SDL composites the canvas.
        composite = link(gl, R"(#version 330 core
out vec2 uv;
void main(){uv=vec2((gl_VertexID<<1)&2,gl_VertexID&2);gl_Position=vec4(uv*2.-1.,0.,1.);})",
                         R"(#version 330 core
in vec2 uv; out vec4 pixel; uniform sampler2D canvas;
void main(){pixel=texture(canvas,uv);})");
        gl.genVertexArrays(1, &vao);
        gl.bindVertexArray(vao);
        gl.genBuffers(1, &buffer);
        gl.bindBuffer(GL_ARRAY_BUFFER, buffer);
        const int sizes[] = {4, 4, 2};
        const size_t offsets[] = {offsetof(Vertex, x), offsetof(Vertex, tx), offsetof(Vertex, capShift)};
        for (unsigned i = 0; i < 3; ++i) {
            gl.enableVertexAttribArray(i);
            gl.vertexAttribPointer(i, sizes[i], GL_FLOAT, GL_FALSE, sizeof(Vertex),
                                   reinterpret_cast<void*>(offsets[i]));
        }
        gl.genQueries(1, &query);
        gl.genQueries(2, sampleQueries.data());
        gl.genFramebuffers(2, frames.data());
        gl.genTextures(2, colors.data());
        gl.genRenderbuffers(1, &stencil);
        gl.clearStencil(0);
        gl.disable(GL_DITHER);
        gl.enable(GL_BLEND);
        gl.blendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        check();
    }
    static SDL_GLContext createContext(SDL_Window* window) {
        auto result = SDL_GL_CreateContext(window);
        requireGpu(result != nullptr, "Create OpenGL core context");
        return result;
    }
    void check() const {
        const auto error = gl.getError();
        if (error != GL_NO_ERROR) {
            throw std::runtime_error("OpenGL error " + std::to_string(error));
        }
    }
    void resize(const Viewport& v) {
        if (width == v.pixelWidth && height == v.pixelHeight) {
            return;
        }
        width = v.pixelWidth;
        height = v.pixelHeight;
        gl.bindRenderbuffer(GL_RENDERBUFFER, stencil);
        gl.renderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, width, height);
        for (size_t i = 0; i < frames.size(); ++i) {
            gl.bindTexture(GL_TEXTURE_2D, colors[i]);
            gl.texImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
            gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            gl.bindFramebuffer(GL_FRAMEBUFFER, frames[i]);
            gl.framebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, colors[i], 0);
            if (i == 0) {
                gl.framebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER,
                                           stencil);
            }
            if (gl.checkFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
                throw std::runtime_error("Incomplete OpenGL comparison framebuffer");
            }
        }
        gl.viewport(0, 0, width, height);
    }
    void maps(Material material, RenderStats& stats) {
        auto& names = textures[size_t(material)];
        if (names[0]) {
            return;
        }
        const auto& d = catalog[size_t(material)];
        auto start = SDL_GetTicksNS();
        const auto packed = packMaps(assets / "materials", d);
        stats.decodeMs += elapsed(start);
        start = SDL_GetTicksNS();
        gl.genTextures(3, names.data());
        const std::vector<Uint8>* pixels[] = {&packed.color, &packed.detail, &packed.response};
        const auto [w, h] = d.pixels;
        for (size_t i = 0; i < names.size(); ++i) {
            gl.bindTexture(GL_TEXTURE_2D, names[i]);
            gl.texImage2D(GL_TEXTURE_2D, 0, i == 0 ? GL_SRGB8_ALPHA8 : GL_RGBA8, w, h, 0, GL_RGBA,
                          GL_UNSIGNED_BYTE, pixels[i]->data());
            gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
            gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S,
                             d.repeat == Repeat::Both || d.repeat == Repeat::Along ? GL_REPEAT
                                                                                   : GL_CLAMP_TO_EDGE);
            gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T,
                             d.repeat == Repeat::Both ? GL_REPEAT : GL_CLAMP_TO_EDGE);
            gl.generateMipmap(GL_TEXTURE_2D);
            for (int level = 0; level < int(std::bit_width(unsigned(std::max(w, h)))); ++level) {
                mapBytes += size_t(std::max(1, w >> level)) * std::max(1, h >> level) * 4;
            }
        }
        stats.mapUploads += 3;
        stats.uploadMs += elapsed(start);
    }
    void prepare(const std::shared_ptr<const organic::Structure>& world, Sample& sample, Work work) {
        auto& stats = sample.render;
        if (identity != world || batched != (work == Work::Batch)) {
            batched = (work == Work::Batch);
            identity = world;
            mesh = prepareMesh(*world, catalog);
            if (batched) {
                auto start = SDL_GetTicksNS();
                batchDisjoint(mesh);
                sample.indexMs = elapsed(start);
            }
            meshBytes = mesh.vertices.size() * sizeof(Vertex);
            stats.maskMs = mesh.maskMs;
            stats.uvMs = mesh.uvMs;
            ++stats.builds;
            const auto start = SDL_GetTicksNS();
            gl.bufferData(GL_ARRAY_BUFFER, GLsizeiptr(meshBytes), mesh.vertices.data(), GL_STATIC_DRAW);
            stats.uploadMs += elapsed(start);
            chunks.clear();
            ranges.clear();
            for (const auto& batch : mesh.batches) {
                maps(batch.material, stats);
            }
        }
        if (work == Work::Chunks && ranges.empty()) {
            const auto start = SDL_GetTicksNS();
            // Only the spatial experiment incurs index construction. Bounds contain every vertex
            // of every triangle including the anchor of concave parity fans. Preserve source order.
            auto split = [&](Batch batch) {
                Range range{chunks.size(), 0};
                for (GLuint first = batch.first; first < batch.first + batch.count;) {
                    const auto count = std::min(96u, batch.first + batch.count - first);
                    auto b = vertexBounds(std::span(mesh.vertices).subspan(first, count));
                    chunks.push_back({b, first, count});
                    first += count;
                }
                range.end = chunks.size();
                ranges.push_back(range);
            };
            split({Material::Steel, 0, mesh.maskCount});
            for (auto batch : mesh.batches) {
                split(batch);
            }
            sample.indexMs = elapsed(start);
        }
    }
    // Coalesce adjacent surviving chunks of the same original draw. The one-pixel guard
    // covers projection roundoff. No clipping or remeshing occurs as the camera moves.
    template <class Emit>
    void visibleRanges(size_t index, const organic::Bounds& clip, bool partition, Sample& sample,
                       Emit emit) const {
        if (!partition) {
            auto batch = index ? mesh.batches[index - 1] : Batch{Material::Steel, 0, mesh.maskCount};
            emit(batch.first, batch.count);
            return;
        }
        GLuint first = 0, count = 0;
        const auto& range = ranges[index];
        for (size_t i = range.begin; i < range.end; ++i) {
            const auto& chunk = chunks[i];
            ++sample.chunkTests;
            if (intersects(chunk.bounds, clip)) {
                if (!count) {
                    first = chunk.first;
                }
                count += chunk.count;
            } else if (count) {
                emit(first, count);
                count = 0;
            }
        }
        if (count) {
            emit(first, count);
        }
    }
    void island(WorldPoint center, bool rear, double ppm, const Appearance& look, Work work, Sample& sample) {
        const std::array projection{float(center.x), float(center.y), float(2 * ppm / width),
                                    float(-2 * ppm / height)};
        const auto dx = (width * .5 + 1) / ppm, dy = (height * .5 + 1) / ppm;
        const organic::Bounds clip{center.x - dx, center.x + dx, center.y - dy, center.y + dy};
        const bool partition = work == Work::Chunks;
        gl.stencilMask(1);
        gl.clear(GL_STENCIL_BUFFER_BIT);
        if (work == Work::ClearOnly) {
            return;
        }
        gl.stencilFunc(GL_ALWAYS, 1, 1);
        gl.stencilOp(GL_KEEP, GL_KEEP, GL_INVERT);
        gl.colorMask(false, false, false, false);
        gl.useProgram(mask);
        gl.uniform4fv(maskCamera, 1, projection.data());
        auto draw = [&](GLuint first, GLuint count) {
            gl.drawArrays(GL_TRIANGLES, GLint(first), GLsizei(count));
            ++sample.render.draws;
            sample.render.vertices += count;
        };
        if (measureCoverage) {
            gl.beginQuery(GL_SAMPLES_PASSED, sampleQueries[0]);
        }
        visibleRanges(0, clip, partition, sample, draw);
        if (measureCoverage) {
            gl.endQuery(GL_SAMPLES_PASSED);
            gl.beginQuery(GL_SAMPLES_PASSED, sampleQueries[1]);
        }
        gl.colorMask(true, true, true, true);
        gl.stencilMask(0);
        gl.stencilFunc(GL_EQUAL, 1, 1);
        gl.stencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
        if (work == Work::MaskOnly) {
            return;
        }
        if (look.view == View::Silhouette) {
            draw(mesh.maskCount, 6);
            return;
        }
        const bool flat = work == Work::Flat;
        gl.useProgram(flat ? mask : paint);
        gl.uniform4fv(flat ? maskCamera : paintCamera, 1, projection.data());
        if (work == Work::SwitchOnly) {
            return;
        }
        for (size_t i = 0; i < mesh.batches.size(); ++i) {
            const auto slot = size_t(mesh.batches[i].material);
            bool bound = false;
            visibleRanges(i + 1, clip, partition, sample, [&](GLuint first, GLuint count) {
                if (!bound) {
                    const auto& d = catalog[slot];
                    const std::array shape{float(d.sizeM.x), float(d.sizeM.y), float(d.reliefM),
                                           rear ? .72f : 1.f};
                    const std::array light{look.light[0], look.light[1], look.light[2], float(look.view)};
                    const std::array surface{float(slot), look.relief, 0.f, 0.f};
                    if (!flat) {
                        gl.uniform4fv(parameters[0], 1, shape.data());
                        gl.uniform4fv(parameters[1], 1, light.data());
                        gl.uniform4fv(parameters[2], 1, surface.data());
                    }
                    if (work == Work::UniformOnly) {
                        return;
                    }
                    for (unsigned unit = 0; unit < 3; ++unit) {
                        gl.activeTexture(GL_TEXTURE0 + unit);
                        gl.bindTexture(GL_TEXTURE_2D, textures[slot][unit]);
                    }
                    bound = true;
                }
                if (work != Work::BindOnly) {
                    draw(first, work == Work::EmptyDraw ? 0 : count);
                }
            });
        }
        if (measureCoverage) {
            gl.endQuery(GL_SAMPLES_PASSED);
        }
    }
    Sample frame(std::span<const Instance> scene, const Camera& camera, const Viewport& view,
                 const Appearance& look, Work work) {
        Sample sample;
        auto& stats = sample.render;
        resize(view);
        prepare(scene.front().world, sample, work);
        sample.chunkBytes = chunks.capacity() * sizeof(Chunk) + ranges.capacity() * sizeof(Range);
        stats.textureBytes = mapBytes;
        stats.meshBytes = meshBytes;
        stats.targetBytes = size_t(width) * height * 8;
        const auto start = SDL_GetTicksNS();
        const auto ppm = camera.pixelsPerMeter(view);
        auto tl = camera.unproject({0, 0}, view);
        auto br = camera.unproject({double(width), double(height)}, view);
        gl.bindFramebuffer(GL_FRAMEBUFFER, frames[0]);
        if (timer) {
            gl.beginQuery(GL_TIME_ELAPSED, query);
        }
        gl.clearColor(0, 0, 0, 0);
        gl.clear(GL_COLOR_BUFFER_BIT);
        gl.enable(GL_STENCIL_TEST);
        for (bool rear : {true, false}) {
            for (const auto& object : scene) {
                if (rear != object.rear) {
                    continue;
                }
                auto offset = object.offset;
                if (!intersects(mesh.bounds,
                                {tl.x - offset.x, br.x - offset.x, tl.y - offset.y, br.y - offset.y})) {
                    continue;
                }
                ++stats.visible;
                island(
                    {camera.center.x - offset.x - mesh.origin.x, camera.center.y - offset.y - mesh.origin.y},
                    rear, ppm, look, work, sample);
            }
        }
        if (timer) {
            gl.endQuery(GL_TIME_ELAPSED);
        }
        stats.encodeMs = elapsed(start);
        auto mark = SDL_GetTicksNS();
        gl.flush();
        stats.submitMs = elapsed(mark);
        mark = SDL_GetTicksNS();
        gl.finish();
        stats.fenceMs = elapsed(mark);
        if (timer) {
            GLuint64 ns{};
            gl.getQueryObjectui64v(query, GL_QUERY_RESULT, &ns);
            sample.gpuMs = double(ns) / 1e6;
        }
        mark = SDL_GetTicksNS();
        gl.disable(GL_STENCIL_TEST);
        gl.bindFramebuffer(GL_FRAMEBUFFER, frames[1]);
        gl.clearColor(18 / 255.f, 27 / 255.f, 33 / 255.f, 1);
        gl.clear(GL_COLOR_BUFFER_BIT);
        gl.useProgram(composite);
        gl.activeTexture(GL_TEXTURE0);
        gl.bindTexture(GL_TEXTURE_2D, colors[0]);
        gl.drawArrays(GL_TRIANGLES, 0, 3);
        gl.flush();
        sample.compositionMs = elapsed(mark);
        mark = SDL_GetTicksNS();
        gl.finish();
        sample.drainMs = elapsed(mark);
        check();
        return sample;
    }
};
GlPainter::GlPainter(SDL_Window* window, const std::filesystem::path& assets)
    : impl(std::make_unique<Impl>(window, assets)) {}
GlPainter::~GlPainter() = default;
Sample GlPainter::draw(std::span<const Instance> scene, const Camera& camera, const Viewport& view,
                       const Appearance& look, Work work) {
    return impl->frame(scene, camera, view, look, work);
}
std::array<std::uint64_t, 2> GlPainter::countSamples(std::span<const Instance> scene, const Camera& camera,
                                                     const Viewport& view, const Appearance& look) {
    if (scene.size() != 1 || look.view != View::Lit) {
        throw std::invalid_argument("Coverage requires one painted assembly");
    }
    impl->measureCoverage = true;
    draw(scene, camera, view, look, Work::Full);
    impl->measureCoverage = false;
    std::array<std::uint64_t, 2> counts{};
    for (size_t i = 0; i < counts.size(); ++i) {
        GLuint64 result{};
        impl->gl.getQueryObjectui64v(impl->sampleQueries[i], GL_QUERY_RESULT, &result);
        counts[i] = result;
    }
    impl->check();
    return counts;
}
void GlPainter::capture(const std::filesystem::path& path) const {
    const auto& state = *impl;
    std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> image(
        SDL_CreateSurface(state.width, state.height, SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface);
    requireGpu(bool(image), "Allocate comparison capture");
    state.gl.readPixels(0, 0, state.width, state.height, GL_RGBA, GL_UNSIGNED_BYTE, image->pixels);
    requireGpu(SDL_FlipSurface(image.get(), SDL_FLIP_VERTICAL), "Convert GL screen origin");
    requireGpu(SDL_SavePNG(image.get(), path.string().c_str()), "Save GL capture");
    state.check();
}
} // namespace evaluation
