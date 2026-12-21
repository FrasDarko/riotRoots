#include "view/pictures.hpp"

#include "studio/files.hpp"

#include "prkos/aether/flipbook.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace michelsonMorley::view {
namespace aether = prkos::aether;
namespace {
/// Stamps are unique across caches, so a sampler's per-thread memory never mistakes one cache for another.
std::uint64_t nextStamp() {
    static std::atomic<std::uint64_t> stamps{0};
    return ++stamps;
}

int variantOf(aether::ColourSpace space, aether::AlphaMode alpha) {
    return int(space) * 2 + int(alpha);
}

const std::array<float, 256>& srgbTable() {
    static const std::array<float, 256> table = [] {
        std::array<float, 256> t{};
        for (int i = 0; i < 256; ++i) {
            const double c = i / 255.0;
            t[std::size_t(i)] = float(c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4));
        }
        return t;
    }();
    return table;
}

std::string relativeKey(const std::filesystem::path& file, const std::filesystem::path& root) {
    if (file.is_absolute()) {
        return contentRelative(file, root);
    }
    return file.generic_string();
}
} // namespace

float srgbToLinear(std::uint8_t encoded) {
    return srgbTable()[encoded];
}

PictureCache::PictureCache(std::filesystem::path contentRoot) : state(std::make_shared<State>()) {
    state->root = std::move(contentRoot);
    state->stamp = nextStamp();
}

std::uint64_t PictureCache::stamp() const {
    return state->stamp.load();
}

void PictureCache::changed(const std::filesystem::path& file) {
    const std::string key = relativeKey(file, state->root);
    std::lock_guard<std::mutex> l(state->lock);
    const auto found = state->entries.find(key);
    if (found != state->entries.end()) {
        if (found->second.stored) {
            state->previous[key] = std::move(found->second);
        }
        state->entries.erase(found);
    }
    state->stamp = nextStamp();
}

std::shared_ptr<const StoredPicture> PictureCache::loadIn(State& s, const std::string& relativePath) {
    const std::uint64_t stampNow = s.stamp.load();
    {
        std::lock_guard<std::mutex> l(s.lock);
        const auto found = s.entries.find(relativePath);
        if (found != s.entries.end()) {
            return found->second.stored;
        }
    }
    // Read and decode outside the lock: other pictures stay available meanwhile. Two threads may decode
    // the same file at once; both get the same result and the first one is kept.
    const ReadResult read = readWholeFile(normalPath(s.root / relativePath));
    Entry entry;
    if (!read.ok) {
        entry.error = read.exists ? read.error : "missing";
    } else {
        {
            std::lock_guard<std::mutex> l(s.lock);
            const auto old = s.previous.find(relativePath);
            if (old != s.previous.end() && old->second.stored && old->second.stored->hash == read.hash) {
                Entry kept = std::move(old->second);
                s.previous.erase(old);
                const auto [at, added] = s.entries.emplace(relativePath, std::move(kept));
                return at->second.stored;
            }
        }
        SDL_IOStream* io = SDL_IOFromConstMem(read.bytes.data(), read.bytes.size());
        SDL_Surface* decoded = io ? SDL_LoadPNG_IO(io, true) : nullptr;
        if (!decoded) {
            entry.error = std::string("not a PNG SDL can read: ") + SDL_GetError();
        } else {
            auto picture = std::make_shared<StoredPicture>();
            picture->format = SDL_GetPixelFormatName(decoded->format);
            picture->hash = read.hash;
            picture->stamp = stampNow;
            SDL_Surface* rgba = SDL_ConvertSurface(decoded, SDL_PIXELFORMAT_RGBA32);
            SDL_DestroySurface(decoded);
            if (!rgba) {
                entry.error = std::string("cannot convert to RGBA: ") + SDL_GetError();
            } else {
                picture->width = rgba->w;
                picture->height = rgba->h;
                picture->rgba.resize(std::size_t(rgba->w) * std::size_t(rgba->h) * 4);
                for (int y = 0; y < rgba->h; ++y) {
                    std::memcpy(picture->rgba.data() + std::size_t(y) * std::size_t(rgba->w) * 4,
                                static_cast<const std::uint8_t*>(rgba->pixels) + std::size_t(y) * rgba->pitch,
                                std::size_t(rgba->w) * 4);
                }
                SDL_DestroySurface(rgba);
                entry.stored = std::move(picture);
            }
        }
    }
    std::lock_guard<std::mutex> l(s.lock);
    if (s.stamp.load() != stampNow) {
        // The file changed while it was read: this result is not stored, the next use reads it again.
        return entry.stored;
    }
    const auto [at, added] = s.entries.emplace(relativePath, std::move(entry));
    return at->second.stored;
}

std::shared_ptr<const LinearPicture> PictureCache::linearIn(State& s, const std::string& relativePath,
                                                            aether::ColourSpace space,
                                                            aether::AlphaMode alpha) {
    const std::shared_ptr<const StoredPicture> stored = loadIn(s, relativePath);
    if (!stored) {
        return nullptr;
    }
    const int variant = variantOf(space, alpha);
    {
        std::lock_guard<std::mutex> l(s.lock);
        const auto found = s.entries.find(relativePath);
        if (found != s.entries.end() && found->second.stored == stored) {
            const auto v = found->second.variants.find(variant);
            if (v != found->second.variants.end()) {
                return v->second;
            }
        }
    }
    auto picture = std::make_shared<LinearPicture>();
    picture->width = stored->width;
    picture->height = stored->height;
    picture->texels.resize(std::size_t(stored->width) * std::size_t(stored->height));
    const std::array<float, 256>& table = srgbTable();
    const bool srgb = space == aether::ColourSpace::Srgb;
    const bool straight = alpha == aether::AlphaMode::Straight;
    for (std::size_t i = 0; i < picture->texels.size(); ++i) {
        const std::uint8_t* p = stored->rgba.data() + i * 4;
        const float a = float(p[3]) / 255.f;
        aether::Rgba out{0, 0, 0, a};
        for (int c = 0; c < 3; ++c) {
            float value;
            if (srgb && straight) {
                value = table[p[c]] * a;
            } else if (srgb) {
                // Premultiplied in sRGB: undo it where the colour is defined, decode, multiply again.
                const int straightByte = p[3] == 0 ? 0 : std::min(255, int(std::lround(p[c] * 255.0 / p[3])));
                value = table[std::size_t(straightByte)] * a;
            } else {
                value = float(p[c]) / 255.f * (straight ? a : 1.f);
            }
            (c == 0 ? out.r : c == 1 ? out.g : out.b) = value;
        }
        picture->texels[i] = out;
    }
    std::lock_guard<std::mutex> l(s.lock);
    const auto found = s.entries.find(relativePath);
    if (found != s.entries.end() && found->second.stored == stored) {
        found->second.variants[variant] = picture;
    }
    return picture;
}

std::shared_ptr<const StoredPicture> PictureCache::load(const std::string& relativePath) const {
    return loadIn(*state, relativePath);
}

std::shared_ptr<const StoredPicture> PictureCache::stored(const std::string& relativePath) const {
    std::lock_guard<std::mutex> l(state->lock);
    const auto found = state->entries.find(relativePath);
    return found != state->entries.end() ? found->second.stored : nullptr;
}

std::string PictureCache::error(const std::string& relativePath) const {
    std::lock_guard<std::mutex> l(state->lock);
    const auto found = state->entries.find(relativePath);
    return found != state->entries.end() && !found->second.stored ? found->second.error : std::string();
}

void PictureCache::prefetch(const std::string& relativePath, JobQueue& jobs) const {
    {
        std::lock_guard<std::mutex> l(state->lock);
        if (state->entries.count(relativePath) != 0 || !state->loading.insert(relativePath).second) {
            return;
        }
    }
    std::shared_ptr<State> s = state;
    jobs.submit("decode " + relativePath, [s, relativePath]() -> JobQueue::Completion {
        loadIn(*s, relativePath);
        std::lock_guard<std::mutex> l(s->lock);
        s->loading.erase(relativePath);
        return {};
    });
}

std::shared_ptr<const LinearPicture> PictureCache::linear(const std::string& relativePath,
                                                          aether::ColourSpace space,
                                                          aether::AlphaMode alpha) const {
    return linearIn(*state, relativePath, space, alpha);
}

aether::ImageProbe PictureCache::probe() const {
    std::shared_ptr<State> s = state;
    return [s](const std::string& assetPath) -> std::optional<aether::GridSize> {
        const std::shared_ptr<const StoredPicture> picture = loadIn(*s, assetPath);
        if (!picture) {
            return std::nullopt;
        }
        return aether::GridSize{picture->width, picture->height};
    };
}

aether::TextureSampler PictureCache::sampler() const {
    std::shared_ptr<State> s = state;
    return [s](const aether::EffectDefinition& effect, int texture, int cell, prkos::WorldPoint uv) {
        if (texture < 0 || std::size_t(texture) >= effect.textures.size()) {
            return aether::Rgba{};
        }
        const aether::TextureDef& def = effect.textures[std::size_t(texture)];
        struct Memo {
            std::uint64_t stamp = 0;
            std::string path;
            int variant = -1;
            std::shared_ptr<const LinearPicture> image;
        };
        thread_local Memo memo;
        const std::uint64_t now = s->stamp.load();
        const int variant = variantOf(def.colourSpace, def.alpha);
        if (memo.stamp != now || memo.variant != variant || memo.path != def.path) {
            memo = {now, def.path, variant, linearIn(*s, def.path, def.colourSpace, def.alpha)};
        }
        const LinearPicture* image = memo.image.get();
        if (!image || image->width == 0 || image->height == 0) {
            return aether::Rgba{};
        }
        const aether::FrameRect r = aether::frameRect(def, cell, {image->width, image->height});
        const double w = image->width, h = image->height;
        // The cell's pixels after the padding's inset: filtering never reaches past them.
        const int x0 = std::clamp(int(std::floor(r.u0 * w + 1e-4)), 0, image->width - 1);
        const int x1 = std::clamp(int(std::ceil(r.u1 * w - 1e-4)) - 1, x0, image->width - 1);
        const int y0 = std::clamp(int(std::floor(r.v0 * h + 1e-4)), 0, image->height - 1);
        const int y1 = std::clamp(int(std::ceil(r.v1 * h - 1e-4)) - 1, y0, image->height - 1);
        const double u = r.u0 + std::clamp(uv.x, 0.0, 1.0) * (r.u1 - r.u0);
        const double v = r.v0 + std::clamp(uv.y, 0.0, 1.0) * (r.v1 - r.v0);
        const auto at = [image](int x, int y) { return image->texels[std::size_t(y) * image->width + x]; };
        if (def.sharp) {
            return at(std::clamp(int(std::floor(u * w)), x0, x1), std::clamp(int(std::floor(v * h)), y0, y1));
        }
        const double px = std::clamp(u * w - .5, double(x0), double(x1));
        const double py = std::clamp(v * h - .5, double(y0), double(y1));
        const int ix = int(std::floor(px)), iy = int(std::floor(py));
        const int jx = std::min(ix + 1, x1), jy = std::min(iy + 1, y1);
        const float fx = float(px - ix), fy = float(py - iy);
        const aether::Rgba a = at(ix, iy), b = at(jx, iy), c = at(ix, jy), d = at(jx, jy);
        const auto mix = [&](float pa, float pb, float pc, float pd) {
            return (pa * (1 - fx) + pb * fx) * (1 - fy) + (pc * (1 - fx) + pd * fx) * fy;
        };
        return aether::Rgba{mix(a.r, b.r, c.r, d.r), mix(a.g, b.g, c.g, d.g), mix(a.b, b.b, c.b, d.b),
                            mix(a.a, b.a, c.a, d.a)};
    };
}
} // namespace michelsonMorley::view
