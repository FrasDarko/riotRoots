// Port of src/material.js (Rock.material). Keep the order of floating-point operations: the colour rule
// is checked bit for bit against a fixture (see prkosEngine/procgen/terrain/DETERMINISM.md).
#include "prkos/procgen/terrainPaint/material.hpp"

#include "prkos/procgen/terrain/core.hpp"
#include "prkos/procgen/terrain/jsMath.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>

namespace prkos::terrain::paint {
namespace {
using nlohmann::json;

// ---------------------------------------------------------------- JSONC reader with named errors
[[noreturn]] void bad(const std::string& path, const std::string& why) {
    throw MaterialError("material descriptor: " + (path.empty() ? std::string("the document") : path) + " " +
                        why);
}
// strips // and /* */ comments (outside strings) and trailing commas before ] or }
std::string stripJsonc(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    size_t i = 0;
    bool inStr = false;
    while (i < text.size()) {
        const char ch = text[i], nx = i + 1 < text.size() ? text[i + 1] : '\0';
        if (inStr) {
            out += ch;
            if (ch == '\\' && i + 1 < text.size()) {
                out += nx;
                i += 2;
                continue;
            }
            if (ch == '"') {
                inStr = false;
            }
            i++;
            continue;
        }
        if (ch == '"') {
            inStr = true;
            out += ch;
            i++;
            continue;
        }
        if (ch == '/' && nx == '/') {
            while (i < text.size() && text[i] != '\n') {
                i++;
            }
            continue;
        }
        if (ch == '/' && nx == '*') {
            i += 2;
            while (i < text.size() && !(text[i] == '*' && i + 1 < text.size() && text[i + 1] == '/')) {
                i++;
            }
            i += 2;
            continue;
        }
        if (ch == ']' || ch == '}') {
            // a trailing comma: the last character before this bracket that is not white space
            size_t k = out.size();
            while (k > 0 &&
                   (out[k - 1] == ' ' || out[k - 1] == '\t' || out[k - 1] == '\n' || out[k - 1] == '\r')) {
                k--;
            }
            if (k > 0 && out[k - 1] == ',') {
                out[k - 1] = ' ';
            }
        }
        out += ch;
        i++;
    }
    return out;
}

// A member of an object: null when the object does not have it (the default is then kept).
const json* member(const json& object, const char* key) {
    const auto it = object.find(key);
    return it == object.end() ? nullptr : &*it;
}
std::string join(const std::string& path, const char* key) {
    return path.empty() ? std::string(key) : path + "." + key;
}
double numberOf(const json& value, const std::string& path) {
    if (!value.is_number()) {
        bad(path, "must be a number, found " + value.dump());
    }
    const double x = value.get<double>();
    if (!std::isfinite(x)) {
        bad(path, "must be a finite number");
    }
    return x;
}
void readNumber(const json& object, const std::string& path, const char* key, double& out) {
    if (const json* v = member(object, key)) {
        out = numberOf(*v, join(path, key));
    }
}
template <size_t N> std::array<double, N> numbersOf(const json& value, const std::string& path) {
    if (!value.is_array() || value.size() != N) {
        bad(path, "must be an array of " + std::to_string(N) + " numbers, found " + value.dump());
    }
    std::array<double, N> out{};
    for (size_t i = 0; i < N; i++) {
        out[i] = numberOf(value[i], path + "[" + std::to_string(i) + "]");
    }
    return out;
}
template <size_t N>
void readNumbers(const json& object, const std::string& path, const char* key, std::array<double, N>& out) {
    if (const json* v = member(object, key)) {
        out = numbersOf<N>(*v, join(path, key));
    }
}
// A field that may be null in the descriptor (= automatic / none).
template <size_t N>
void readOptionalNumbers(const json& object, const std::string& path, const char* key,
                         std::optional<std::array<double, N>>& out) {
    if (const json* v = member(object, key)) {
        if (v->is_null()) {
            out.reset();
        } else {
            out = numbersOf<N>(*v, join(path, key));
        }
    }
}
void readOptionalString(const json& object, const std::string& path, const char* key,
                        std::optional<std::string>& out) {
    if (const json* v = member(object, key)) {
        if (v->is_null()) {
            out.reset();
        } else if (v->is_string()) {
            out = v->get<std::string>();
        } else {
            bad(join(path, key), "must be a file name or null, found " + v->dump());
        }
    }
}
// The object under `key`, or null when it is missing or null (every default is then kept, as the
// reference's merge does).
const json* section(const json& object, const std::string& path, const char* key) {
    const json* v = member(object, key);
    if (!v || v->is_null()) {
        return nullptr;
    }
    if (!v->is_object()) {
        bad(join(path, key), "must be an object, found " + v->dump());
    }
    return v;
}
int hexDigit(char c) {
    return c >= '0' && c <= '9'   ? c - '0'
           : c >= 'a' && c <= 'f' ? c - 'a' + 10
           : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                  : -1;
}
std::array<int, 3> hexColour(const json& value, const std::string& path) {
    const std::string text = value.is_string() ? value.get<std::string>() : std::string();
    std::array<int, 3> rgb{};
    bool ok = text.size() == 7 && text[0] == '#';
    for (size_t c = 0; ok && c < 3; c++) {
        const int hi = hexDigit(text[1 + 2 * c]), lo = hexDigit(text[2 + 2 * c]);
        ok = hi >= 0 && lo >= 0;
        rgb[c] = hi * 16 + lo;
    }
    if (!ok) {
        bad(path, "must be a colour \"#rrggbb\", found " + value.dump());
    }
    return rgb;
}
void readPart(const json& parts, const std::string& path, const char* key, PartStyle& out) {
    if (const json* p = section(parts, path, key)) {
        const std::string here = join(path, key);
        readNumber(*p, here, "value", out.value);
        readNumber(*p, here, "warmth", out.warmth);
        readNumber(*p, here, "detail", out.detail);
        readNumber(*p, here, "cracks", out.cracks);
        readNumber(*p, here, "stains", out.stains);
    }
}
void readFace(const json& faces, const std::string& path, const char* key, FaceStyle& out) {
    if (const json* f = section(faces, path, key)) {
        const std::string here = join(path, key);
        readNumber(*f, here, "value", out.value);
        readNumber(*f, here, "warmth", out.warmth);
        readNumber(*f, here, "detail", out.detail);
    }
}
void requirePositive(double value, const char* path) {
    if (!(value > 0)) {
        bad(path, "must be greater than 0 (the colour rule divides by it), found " + std::to_string(value));
    }
}

// ---------------------------------------------------------------- automatic colours (see the header)
// user: the colours of the rings around the holes and of everything else are chosen automatically. The
// light colours of the scene and the cool tints here were set by hand for one stone (the painting's teal
// sky over its orange sandstone); they are kept as the colours for that REFERENCE stone and turn with the
// stone of any other material (the hue offsets they have from the reference stone: sky +161 deg, bounce
// -5, stains and cavities +228, in HSV)
double luma(const Colour& c) {
    return 0.299 * c[0] + 0.587 * c[1] + 0.114 * c[2];
}
// (cb, cr) of a colour at luma 1
std::array<double, 2> cbcr(const Colour& n) {
    return {(n[2] - 1) / 1.772, (n[0] - 1) / 1.402};
}

// Math.hypot with three arguments, as the reference engine (SpiderMonkey) computes it: a scaled sum of
// squares. jsm::hypot has two arguments only; sqrt(x*x + y*y + z*z) differs in the last bit.
void hypotStep(double& scale, double& sumsq, double x) {
    const double xabs = std::abs(x);
    if (scale < xabs) {
        sumsq = 1 + sumsq * (scale / xabs) * (scale / xabs);
        scale = xabs;
    } else if (scale != 0) {
        sumsq += (xabs / scale) * (xabs / scale);
    }
}
double hypot3(double x, double y, double z) {
    if (std::isinf(x) || std::isinf(y) || std::isinf(z)) {
        return std::numeric_limits<double>::infinity();
    }
    if (std::isnan(x) || std::isnan(y) || std::isnan(z)) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    double scale = 0, sumsq = 1;
    hypotStep(scale, sumsq, x);
    hypotStep(scale, sumsq, y);
    hypotStep(scale, sumsq, z);
    return scale * std::sqrt(sumsq);
}

// ---------------------------------------------------------------- compile
bool powerOfTwo(int n) {
    return n > 0 && (n & (n - 1)) == 0;
}
// mip chain of a texture (box filter), channels as floats 0..1
std::vector<MipLevel> mipChain(const Texture* img, const char* name) {
    std::vector<MipLevel> mips;
    if (!img) {
        return mips;
    }
    int w = img->width, h = img->height;
    if (!powerOfTwo(w) || !powerOfTwo(h)) {
        throw MaterialError(std::string("material ") + name +
                            " texture: width and height must be powers of two, found " + std::to_string(w) +
                            " x " + std::to_string(h));
    }
    if (img->rgba.size() != static_cast<size_t>(w) * static_cast<size_t>(h) * 4) {
        throw MaterialError(std::string("material ") + name +
                            " texture: " + std::to_string(img->rgba.size()) + " bytes of RGBA data for " +
                            std::to_string(w) + " x " + std::to_string(h) + " pixels");
    }
    MipLevel first{w, h, std::vector<float>(img->rgba.size())};
    for (size_t i = 0; i < img->rgba.size(); i++) {
        first.px[i] = static_cast<float>(img->rgba[i] / 255.0);
    }
    mips.push_back(std::move(first));
    while (w > 4 && h > 4) {
        const int nw = w >> 1, nh = h >> 1;
        const std::vector<float>& src = mips.back().px;
        MipLevel next{nw, nh, std::vector<float>(static_cast<size_t>(nw) * static_cast<size_t>(nh) * 4)};
        for (int y = 0; y < nh; y++) {
            for (int x = 0; x < nw; x++) {
                for (int c = 0; c < 4; c++) {
                    const size_t i =
                        (static_cast<size_t>(2 * y) * static_cast<size_t>(w) + static_cast<size_t>(2 * x)) *
                            4 +
                        static_cast<size_t>(c);
                    const size_t below = i + static_cast<size_t>(w) * 4;
                    next.px[(static_cast<size_t>(y) * static_cast<size_t>(nw) + static_cast<size_t>(x)) * 4 +
                            static_cast<size_t>(c)] =
                        static_cast<float>(
                            0.25 * (static_cast<double>(src[i]) + static_cast<double>(src[i + 4]) +
                                    static_cast<double>(src[below]) + static_cast<double>(src[below + 4])));
                }
            }
        }
        mips.push_back(std::move(next));
        w = nw;
        h = nh;
    }
    return mips;
}

// The four texels around (u, v) of a mip level and the two blend factors.
struct Tap {
    size_t a, b, c, e;
    double tx, ty;
};
inline Tap tapOf(const MipLevel& m, double u, double v) {
    const int w = m.w, h = m.h, mw = w - 1, mh = h - 1; // sizes: powers of two
    const double fx = (u - std::floor(u)) * w - 0.5, fy = (v - std::floor(v)) * h - 0.5;
    const double x0 = std::floor(fx), y0 = std::floor(fy);
    const int ix = static_cast<int>(x0), iy = static_cast<int>(y0);
    const size_t xa = static_cast<size_t>(ix & mw), xb = static_cast<size_t>((ix + 1) & mw);
    const size_t ya = static_cast<size_t>(iy & mh), yb = static_cast<size_t>((iy + 1) & mh);
    const size_t sw = static_cast<size_t>(w);
    return {(ya * sw + xa) * 4, (ya * sw + xb) * 4, (yb * sw + xa) * 4, (yb * sw + xb) * 4, fx - x0, fy - y0};
}
inline double blend(const float* px, const Tap& t, size_t k) {
    const double pa = px[t.a + k], pb = px[t.b + k], pc = px[t.c + k], pe = px[t.e + k];
    const double top = pa + (pb - pa) * t.tx, bot = pc + (pe - pc) * t.tx;
    return top + (bot - top) * t.ty;
}
// One channel of the bilinear, wrapping sample (the same arithmetic as sample(), for one channel).
inline double sample1(const MipLevel& m, double u, double v, size_t channel) {
    return blend(m.px.data(), tapOf(m, u, v), channel);
}
} // namespace

std::vector<RampStop> Descriptor::defaultRamp() {
    // fitted to reference.png (tools/calibrate.html?rampfit=1): stops at quantiles of the modulated value v'
    // of the reference preset; each stop is the colour that makes the rendered band match the mean colour of
    // the reference pixels at the same luminance quantile (tints applied after the ramp included)
    return {{0, {0x24, 0x17, 0x1a}},     {0.19, {0x45, 0x34, 0x24}},  {0.232, {0x48, 0x35, 0x29}},
            {0.272, {0x58, 0x41, 0x2e}}, {0.299, {0x6d, 0x4b, 0x32}}, {0.337, {0x7e, 0x57, 0x3b}},
            {0.435, {0x8c, 0x65, 0x44}}, {0.554, {0xa2, 0x70, 0x48}}, {0.667, {0xbe, 0x81, 0x4b}},
            {0.782, {0xda, 0x9a, 0x5a}}, {0.858, {0xf6, 0xc2, 0x83}}, {0.904, {0xfb, 0xe3, 0xb1}},
            {0.959, {0xfb, 0xf6, 0xd3}}, {0.984, {0xfb, 0xfc, 0xde}}, {1.3, {0xff, 0xfb, 0xe4}}};
}

Descriptor parseDescriptor(std::string_view jsoncText) {
    json root;
    try {
        root = json::parse(stripJsonc(jsoncText));
    } catch (const json::parse_error& error) {
        throw MaterialError(std::string("material descriptor: not valid JSON: ") + error.what());
    }
    if (!root.is_object()) {
        bad("", "must be a JSON object");
    }
    Descriptor d;
    if (const json* v = member(root, "format")) {
        if (!v->is_string() || v->get<std::string>() != "rock-material") {
            bad("format", "must be \"rock-material\", found " + v->dump());
        }
    }
    if (const json* v = member(root, "version")) {
        const double version = numberOf(*v, "version");
        if (version != 1) {
            bad("version", "is " + v->dump() + ", this reader knows version 1");
        }
    }
    if (const json* v = member(root, "name")) {
        if (!v->is_string()) {
            bad("name", "must be a string, found " + v->dump());
        }
        d.name = v->get<std::string>();
    }
    if (const json* ramp = member(root, "ramp")) {
        // (not an array, or fewer than two stops: the default ramp stays, as in the reference)
        if (ramp->is_array() && ramp->size() >= 2) {
            d.ramp.clear();
            for (size_t i = 0; i < ramp->size(); i++) {
                const json& stop = (*ramp)[i];
                const std::string path = "ramp[" + std::to_string(i) + "]";
                if (!stop.is_array() || stop.size() != 2) {
                    bad(path, "must be [value, \"#rrggbb\"], found " + stop.dump());
                }
                d.ramp.push_back({numberOf(stop[0], path + "[0]"), hexColour(stop[1], path + "[1]")});
            }
        } else if (!ramp->is_array() && !ramp->is_null()) {
            bad("ramp", "must be an array of [value, \"#rrggbb\"] stops");
        }
    }
    if (const json* parts = section(root, "", "parts")) {
        readPart(*parts, "parts", "recess", d.parts.recess);
        readPart(*parts, "parts", "body", d.parts.body);
        readPart(*parts, "parts", "cap", d.parts.cap);
        readPart(*parts, "parts", "capLow", d.parts.capLow);
        readPart(*parts, "parts", "talus", d.parts.talus);
    }
    if (const json* faces = section(root, "", "faces")) {
        readFace(*faces, "faces", "front", d.faces.front);
        readFace(*faces, "faces", "top", d.faces.top);
        readFace(*faces, "faces", "side", d.faces.side);
        readFace(*faces, "faces", "floor", d.faces.floor);
    }
    if (const json* s = section(root, "", "stains")) {
        readOptionalNumbers(*s, "stains", "tint", d.stains.tint);
        readNumber(*s, "stains", "amount", d.stains.amount);
        readNumber(*s, "stains", "coverage", d.stains.coverage);
        readNumber(*s, "stains", "scale", d.stains.scale);
        readOptionalNumbers(*s, "stains", "fade", d.stains.fade);
        if (const json* dr = section(*s, "stains", "drips")) {
            readNumber(*dr, "stains.drips", "amount", d.stains.drips.amount);
            readNumber(*dr, "stains.drips", "length", d.stains.drips.length);
            readNumber(*dr, "stains.drips", "scale", d.stains.drips.scale);
            readNumber(*dr, "stains.drips", "stretch", d.stains.drips.stretch);
            readNumber(*dr, "stains.drips", "coverage", d.stains.drips.coverage);
        }
    }
    if (const json* c = section(root, "", "cavity")) {
        readOptionalNumbers(*c, "cavity", "tint", d.cavity.tint);
        readNumber(*c, "cavity", "amount", d.cavity.amount);
    }
    if (const json* w = section(root, "", "warmth")) {
        readNumbers(*w, "warmth", "red", d.warmth.red);
        readNumbers(*w, "warmth", "gold", d.warmth.gold);
        readNumber(*w, "warmth", "variation", d.warmth.variation);
        readNumber(*w, "warmth", "scale", d.warmth.scale);
    }
    if (const json* s = section(root, "", "saturation")) {
        readNumber(*s, "saturation", "variation", d.saturation.variation);
        readNumber(*s, "saturation", "strokes", d.saturation.strokes);
        readNumber(*s, "saturation", "cells", d.saturation.cells);
        readNumbers(*s, "saturation", "range", d.saturation.range);
        readNumber(*s, "saturation", "cavity", d.saturation.cavity);
        readNumbers(*s, "saturation", "dust", d.saturation.dust);
    }
    if (const json* det = section(root, "", "detail")) {
        readOptionalString(*det, "detail", "image", d.detail.image);
        readNumber(*det, "detail", "unitsPerTile", d.detail.unitsPerTile);
        readNumber(*det, "detail", "mottle", d.detail.mottle);
        readNumber(*det, "detail", "streaks", d.detail.streaks);
        readNumber(*det, "detail", "streakAngle", d.detail.streakAngle);
        readNumber(*det, "detail", "grain", d.detail.grain);
        readNumber(*det, "detail", "cracks", d.detail.cracks);
        readNumber(*det, "detail", "patches", d.detail.patches);
        if (const json* f = section(*det, "detail", "facets")) {
            readOptionalString(*f, "detail.facets", "image", d.detail.facets.image);
            readNumber(*f, "detail.facets", "amount", d.detail.facets.amount);
            readNumber(*f, "detail.facets", "value", d.detail.facets.value);
            readNumber(*f, "detail.facets", "seam", d.detail.facets.seam);
        }
    }
    // Values the colour rule divides by. The reference does not check them and would paint NaN.
    requirePositive(d.detail.unitsPerTile, "detail.unitsPerTile");
    requirePositive(d.warmth.scale, "warmth.scale");
    requirePositive(d.stains.scale, "stains.scale");
    requirePositive(luma(d.saturation.dust), "saturation.dust (its luminance)");
    if (d.stains.fade && !((*d.stains.fade)[1] > (*d.stains.fade)[0])) {
        bad("stains.fade", "must be [v0, v1] with v1 > v0");
    }
    if (d.saturation.range[0] > d.saturation.range[1]) {
        bad("saturation.range", "must be [low, high] with low <= high");
    }
    return d;
}

Colour stoneOf(const std::vector<float>& lut) {
    Colour s{0, 0, 0};
    for (int i = 0; i < 256; i++) {
        const double v = i / 255.0 * VMAX;
        if (v >= STONE_V[0] && v <= STONE_V[1]) {
            for (size_t c = 0; c < 3; c++) {
                s[c] += static_cast<double>(lut[static_cast<size_t>(i) * 3 + c]);
            }
        }
    }
    const double lum = luma(s);
    const double y = lum != 0 ? lum : 1; // luma(s) || 1
    return {s[0] / y, s[1] / y, s[2] / y};
}

// warm = how warm the stone is against the reference (its Cr / the reference's, 0..1): the COOL colours (sky
// light, rings, stains, cavities) turn by turn x warm - they follow the complement of a warm stone, next to a
// cool stone they stay the cool colours of the reference (a blue-grey stone under the turned, orange "sky"
// went beige: the light cancelled the stone's own colour); the light the stone reflects (the bounce) turns
// all the way
StoneTurn stoneTurnOf(const Colour& stone) {
    const auto [b0, r0] = cbcr(STONE_REF);
    const auto [b1, r1] = cbcr(stone);
    const double s = jsm::hypot(b1, r1) / jsm::hypot(b0, r0);
    double d = jsm::atan2(r1, b1) - jsm::atan2(r0, b0);
    d -= 2 * jsm::PI * jsm::round(d / (2 * jsm::PI));
    return {d * std::min(1.0, 2 * s), s, std::max(0.0, std::min(1.0, r1 / r0))};
}

Colour harmonize(const StoneTurn& t, const Colour& colour, bool reflected) {
    const double k = reflected ? std::min(1.5, t.chroma) : 1, a = reflected ? t.angle : t.angle * t.warm;
    const double y = luma(colour);
    if ((std::abs(a) < 1e-9 && std::abs(k - 1) < 1e-9) || !(y > 0)) {
        return colour; // the reference stone: as set
    }
    const auto [cb, cr] = cbcr({colour[0] / y, colour[1] / y, colour[2] / y});
    const double ca = jsm::cos(a), sa = jsm::sin(a);
    const double b = k * (cb * ca - cr * sa), r = k * (cb * sa + cr * ca);
    const double R = 1 + 1.402 * r, B = 1 + 1.772 * b, G = (1 - 0.299 * R - 0.114 * B) / 0.587;
    return {std::max(0.0, y * R), std::max(0.0, y * G), std::max(0.0, y * B)};
}

Material compile(const Descriptor& desc, const Texture* detail, const Texture* facets) {
    Material m;
    m.desc = desc;
    const Descriptor& d = m.desc;
    // ramp as a 256-entry lookup table over [0, VMAX]
    std::vector<RampStop> stops = d.ramp.size() >= 2 ? d.ramp : Descriptor::defaultRamp();
    std::stable_sort(stops.begin(), stops.end(),
                     [](const RampStop& a, const RampStop& b) { return a.v < b.v; });
    m.lut.assign(256 * 3, 0.0f);
    for (int i = 0; i < 256; i++) {
        const double v = i / 255.0 * VMAX;
        size_t k = 0;
        while (k + 2 < stops.size() && stops[k + 1].v < v) {
            k++;
        }
        const RampStop& sa = stops[k];
        const RampStop& sb = stops[k + 1];
        const double t = core::clamp((v - sa.v) / std::max(1e-6, sb.v - sa.v), 0, 1);
        for (size_t c = 0; c < 3; c++) {
            m.lut[static_cast<size_t>(i) * 3 + c] =
                static_cast<float>(sa.rgb[c] + (sb.rgb[c] - sa.rgb[c]) * t);
        }
    }
    m.parts = {PartStyle{}, d.parts.recess, d.parts.body, d.parts.cap, d.parts.capLow, d.parts.talus};
    m.faces = {d.faces.front, d.faces.top, d.faces.side, d.faces.floor};
    // mip chains of the textures (box filter), channels as floats 0..1
    m.mips = mipChain(detail, "detail");
    m.fmips = mipChain(facets, "facet");
    const Detail& det = d.detail;
    // the stone and its turn (automatic colours): the tints left null follow the stone
    m.stone = stoneOf(m.lut);
    m.stoneTurn = stoneTurnOf(m.stone);
    m.unitsPerTile = det.unitsPerTile;
    m.mottle = det.mottle;
    m.streaks = det.streaks;
    m.streakAngle = det.streakAngle * jsm::PI / 180;
    m.grain = det.grain;
    m.cracks = det.cracks;
    m.patches = det.patches;
    m.red = d.warmth.red;
    m.gold = d.warmth.gold;
    m.variation = d.warmth.variation;
    m.warmScale = d.warmth.scale;
    m.stainTint = d.stains.tint ? *d.stains.tint : harmonize(m.stoneTurn, STAIN_TINT);
    m.stainAmount = d.stains.amount;
    m.stainCover = d.stains.coverage;
    m.stainScale = d.stains.scale;
    m.stainFade = d.stains.fade ? *d.stains.fade : std::array<double, 2>{VMAX, VMAX + 1};
    // (`x || default` in the reference: a zero takes the default too)
    const Drips& drips = d.stains.drips;
    m.dripAmount = drips.amount;
    m.dripLen = drips.length != 0 ? drips.length : 50;
    m.dripScale = drips.scale != 0 ? drips.scale : 1;
    m.dripStretch = drips.stretch != 0 ? drips.stretch : 4;
    m.dripCover = drips.coverage;
    m.cavityTint = d.cavity.tint ? *d.cavity.tint : harmonize(m.stoneTurn, CAVITY_TINT);
    m.cavityAmount = d.cavity.amount;
    m.satVariation = d.saturation.variation;
    m.satStrokes = d.saturation.strokes;
    m.satCells = d.saturation.cells;
    m.satRange = d.saturation.range;
    m.satCavity = d.saturation.cavity;
    {
        const Colour& dust = d.saturation.dust;
        const double y = 0.299 * dust[0] + 0.587 * dust[1] + 0.114 * dust[2];
        m.satDust = {dust[0] / y, dust[1] / y, dust[2] / y};
    }
    m.facetAmount = det.facets.amount;
    m.facetValue = det.facets.value;
    m.facetSeam = det.facets.seam;
    return m;
}

int mipLevel(const Material& m, double scale) {
    if (m.mips.empty()) {
        return 0;
    }
    const double texelsPerPixel = m.mips[0].w / m.unitsPerTile / scale;
    return static_cast<int>(core::clamp(jsm::round(jsm::log2(std::max(1.0, texelsPerPixel))), 0,
                                        static_cast<double>(m.mips.size() - 1)));
}

std::array<double, 4> sample(const MipLevel& level, double u, double v) {
    const Tap t = tapOf(level, u, v);
    const float* px = level.px.data();
    return {blend(px, t, 0), blend(px, t, 1), blend(px, t, 2), blend(px, t, 3)};
}

// ---------------------------------------------------------------- facets (see the header)
void facetNormal(const Material& m, MaterialState& state, double n[3], int kind, int face, double wx,
                 double wy, double angle, int level) {
    state.fv = 1;
    const FaceStyle& F = m.faces[face >= 0 && face < 4 ? static_cast<size_t>(face) : 0];
    const PartStyle& P = m.parts[kind >= 0 && kind < 6 ? static_cast<size_t>(kind) : 2];
    const double dk = F.detail * P.detail;
    if (m.fmips.empty() || dk == 0 || m.facetAmount == 0) {
        return;
    }
    if (!(angle == state.ang)) {
        state.ang = angle;
        state.ca = jsm::cos(angle);
        state.sa = jsm::sin(angle);
    }
    const double T = m.unitsPerTile, ca = state.ca, sa = state.sa;
    const size_t lv = static_cast<size_t>(std::clamp(level, 0, static_cast<int>(m.fmips.size()) - 1));
    const std::array<double, 4> s = sample(m.fmips[lv], (wx * ca + wy * sa) / T, (-wx * sa + wy * ca) / T);
    const double tu = (s[0] - 0.5) * 2, tv = (s[1] - 0.5) * 2, k = m.facetAmount * dk * n[2];
    n[0] += k * (tu * ca - tv * sa);
    n[1] += k * (tu * sa + tv * ca);
    const double length = hypot3(n[0], n[1], n[2]);
    const double l = length != 0 ? length : 1;
    n[0] /= l;
    n[1] /= l;
    n[2] /= l;
    const double e = (s[3] * 255 - 128) / 127, seam = e < 0.25 ? 1 - 4 * std::max(0.0, e) : 0;
    state.fv = (1 + m.facetValue * dk * (s[2] - 0.5) * 2) * (1 - m.facetSeam * dk * seam);
}

// ---------------------------------------------------------------- the colour rule (see the header)
void colour(const Material& m, MaterialState& state, Colour& out, double v, int kind, int face, double wx,
            double wy, double angle, int level, double ao, double dTop, const Colour* light, double grey) {
    finishColour(m, state, colourTerms(m, state, kind, face, wx, wy, angle, level, ao, dTop), out, v, light,
                 grey);
}

ColourTerms colourTerms(const Material& m, MaterialState& state, int kind, int face, double wx, double wy,
                        double angle, int level, double ao, double dTop) {
    const PartStyle& P = m.parts[kind >= 0 && kind < 6 ? static_cast<size_t>(kind) : 2];
    const FaceStyle& F = m.faces[face >= 0 && face < 4 ? static_cast<size_t>(face) : 0];
    ColourTerms terms;
    terms.value = P.value * F.value * state.fv;
    state.fv = 1;
    double w = P.warmth + F.warmth, stain = 0, sat = 1;
    if (!m.mips.empty()) {
        if (!(angle == state.ang)) {
            state.ang = angle;
            state.ca = jsm::cos(angle);
            state.sa = jsm::sin(angle);
        }
        const double T = m.unitsPerTile, ca = state.ca, sa = state.sa;
        const int top = static_cast<int>(m.mips.size()) - 1;
        const auto mip = [&m, top](int l) -> const MipLevel& {
            return m.mips[static_cast<size_t>(std::min(top, l))];
        };
        const MipLevel& base = mip(std::max(0, level));
        const double u = (wx * ca + wy * sa) / T, t = (-wx * sa + wy * ca) / T; // streaks run along u
        const std::array<double, 4> s0 = sample(base, u, t);
        const double sR = s0[0], sG = s0[1], sB = s0[2], sA = s0[3], dk = F.detail * P.detail;
        // patches: the detail is stronger in some areas than in others (worn smooth surfaces next to rough
        // flaky ones)
        double dp = dk;
        if (m.patches != 0) {
            const double r =
                sample1(mip(level + 2), (wx + 0.29 * T) / (T * 1.5), (wy + 0.83 * T) / (T * 1.5), 0);
            dp *= 1 + m.patches * (2 * std::max(0.0, std::min(1.0, 0.5 + 2.5 * (r - 0.5))) - 1);
        }
        const double mod =
            1 + dp * 2 * (m.mottle * (sR - 0.5) + m.streaks * (sG - 0.5) + m.grain * (sB - 0.5));
        const double crack = (1 - sA) * (255.0 / 127.0);
        terms.detail = mod * (1 - dp * m.cracks * P.cracks * (crack > 0 ? crack : 0));
        const double big = sample1(mip(level + 2), wx / (T * m.warmScale), wy / (T * m.warmScale), 0);
        w += m.variation * (big - 0.5) * 2;
        const double st = sample1(mip(level + 1), (wx + 0.37 * T) / (T * m.stainScale),
                                  (wy + 0.61 * T) / (T * m.stainScale), 0);
        const double e0 = 1 - m.stainCover - 0.08, x = (st - e0) / 0.16;
        stain = (x <= 0 ? 0 : x >= 1 ? 1 : x * x * (3 - 2 * x)) * m.stainAmount;
        // drips: desert varnish running down from the top edge of the front face (see the header)
        if (m.dripAmount != 0 && dTop >= 0 && dTop < m.dripLen * 1.7) {
            const double r = sample1(mip(level + 1), wx / (T * 0.3) + 0.17, 0.43, 0);
            const double k = std::max(0.0, std::min(1.0, 0.5 + 2.5 * (r - 0.5))),
                         len = m.dripLen * (0.3 + 1.4 * k);
            if (dTop < len) {
                // a mip coarser: soft streaks
                const double ds = m.dripScale * T;
                const double g = sample1(mip(level + 1), wy / (ds * m.dripStretch) + 0.31, wx / ds + 0.57, 1);
                const double xd = (g - (1 - m.dripCover - 0.08)) / 0.16, f = (dTop - 0.3 * len) / (0.7 * len);
                const double drip = (xd <= 0   ? 0
                                     : xd >= 1 ? 1
                                               : xd * xd * (3 - 2 * xd)) *
                                    (f <= 0 ? 1 : 1 - f * f * (3 - 2 * f)) * m.dripAmount;
                if (drip > stain) {
                    stain = drip;
                }
            }
        }
        stain *= dk * P.stains;
        if (m.satVariation != 0) {
            // saturation field (see the header), every term at its own offset
            const double ks = m.satStrokes, kc = !m.fmips.empty() ? m.satCells : 0;
            const double fine =
                sample1(mip(level + 2), (wx + 0.13 * T) / (T * 0.25), (wy + 0.71 * T) / (T * 0.25), 0);
            const double mid = sample1(base, (wx + 0.53 * T) / T, (wy + 0.29 * T) / T, 0);
            const Tap tap2 = tapOf(base, u + 0.41, t + 0.67);
            const double grain = blend(base.px.data(), tap2, 2), strokes = blend(base.px.data(), tap2, 1);
            // (facet cells scaled to flakes of about 18 x 12 units: the facet texture has 3 x 10 cells per
            // tile)
            const double cell = kc != 0 ? sample1(m.fmips[static_cast<size_t>(std::min(
                                                      static_cast<int>(m.fmips.size()) - 1, level + 1))],
                                                  u / 0.34 + 0.37, t / 0.75 + 0.19, 2)
                                        : 0.5;
            // = 0.5 * the weighted sum of the (X - .5) * 2 terms
            const double n = fine + mid + grain + ks * strokes + kc * cell - (3 + ks + kc) * 0.5;
            sat = core::clamp(1 + m.satVariation * dk * n, m.satRange[0], m.satRange[1]);
        }
    }
    // (ao = 1 gives exactly what the reference gives without an occlusion value)
    if (m.satCavity != 0) {
        sat *= 1 - m.satCavity * std::max(0.0, std::min(1.0, (1 - ao) / 0.7));
    }
    terms.warmth = w < 0 ? 0 : w > 1 ? 1 : w;
    terms.stain = stain;
    terms.saturation = sat;
    terms.cavity = std::max(0.0, std::min(1.0, (1 - ao) / 0.7)) * m.cavityAmount;
    return terms;
}

void finishColour(const Material& m, MaterialState& state, const ColourTerms& terms, Colour& out, double v,
                  const Colour* light, double grey) {
    v *= terms.value;
    v *= terms.detail; // (1 without a detail texture: exactly v)
    state.v = v;
    double stain = terms.stain;
    if (stain != 0) {
        const double f = (v - m.stainFade[0]) / (m.stainFade[1] - m.stainFade[0]);
        stain *= f <= 0 ? 1 : f >= 1 ? 0 : 1 - f * f * (3 - 2 * f);
    }
    const double w = terms.warmth, cav = terms.cavity, sat = terms.saturation;
    const size_t i = static_cast<size_t>(v <= 0 ? 0 : v >= VMAX ? 255 : static_cast<int>(v / VMAX * 255)) * 3;
    const float* lut = m.lut.data();
    const Colour& ST = m.stainTint;
    const Colour& CT = m.cavityTint;
    for (size_t c = 0; c < 3; c++) {
        const double tint =
            (m.red[c] + (m.gold[c] - m.red[c]) * w) * (1 + (ST[c] - 1) * stain) * (1 + (CT[c] - 1) * cav);
        // (clamped once, at the end: a warm tint over 1 must not cut the highlights before the light's
        // colour)
        out[c] = static_cast<double>(lut[i + c]) * tint;
    }
    if (sat != 1) {
        const double Y = 0.299 * out[0] + 0.587 * out[1] + 0.114 * out[2];
        const Colour& DU = m.satDust;
        for (size_t c = 0; c < 3; c++) {
            const double g = Y * DU[c], o = g + (out[c] - g) * sat;
            out[c] = o < 0 ? 0 : o;
        }
    }
    if (grey != 0) { // towards a neutral grey of the same luminance (the light's colour then shows on it)
        const double Y = 0.299 * out[0] + 0.587 * out[1] + 0.114 * out[2];
        for (size_t c = 0; c < 3; c++) {
            out[c] = Y + (out[c] - Y) * (1 - grey);
        }
    }
    for (size_t c = 0; c < 3; c++) {
        const double o = light ? out[c] * (*light)[c] : out[c];
        out[c] = o > 255 ? 255 : o;
    }
}
} // namespace prkos::terrain::paint
