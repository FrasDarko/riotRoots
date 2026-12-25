// Reading an effect definition from JSON and checking it field by field.
//
// Every problem names the field by its JSON pointer and says what was found and what was expected, so that a
// person or a tool can fix it without reading this code. Unknown fields are problems too: a misspelt key
// would otherwise be ignored silently and the effect would look wrong for no visible reason. The format is
// described for authors in aether/EFFECTS.md; keep the two together.
#include "prkos/aether/library.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <set>
#include <utility>

namespace prkos::aether {
namespace {
using Json = nlohmann::json;
constexpr double pi = 3.14159265358979323846;
constexpr double toRadians = pi / 180;
constexpr double huge = 1e9; // larger than any sane value; keeps overflow out of later arithmetic

std::string shorten(const Json& j) {
    std::string s = j.dump();
    return s.size() > 60 ? s.substr(0, 57) + "..." : s;
}

std::string number(double v) {
    char buffer[32];
    std::snprintf(buffer, sizeof buffer, "%g", v);
    return buffer;
}

std::string between(double low, double high) {
    return "a number from " + number(low) + " to " + number(high);
}

struct Context {
    std::string effect;
    std::vector<Problem> problems;
    std::vector<std::string> parameterNames;
    ImageProbe images;
    std::vector<std::string> unchecked;

    void fail(const std::string& path, const std::string& received, const std::string& expected) {
        problems.push_back({effect, path, received, expected});
    }
};

/// One JSON object being read: knows its path and refuses keys it does not list.
class Object {
public:
    Object(Context& context, const Json& json, std::string where, std::initializer_list<const char*> keys)
        : c(context), j(json), path(std::move(where)), valid(json.is_object()) {
        if (!valid) {
            c.fail(path, shorten(json), "an object");
            return;
        }
        for (auto it = j.begin(); it != j.end(); ++it) {
            bool known = false;
            std::string list;
            for (const char* key : keys) {
                known = known || it.key() == key;
                list += list.empty() ? key : std::string(", ") + key;
            }
            if (!known) {
                c.fail(path + "/" + it.key(), shorten(it.value()), "no such field; known: " + list);
            }
        }
    }
    const Json* get(const char* key) const {
        if (!valid) {
            return nullptr;
        }
        const auto it = j.find(key);
        return it == j.end() ? nullptr : &*it;
    }
    std::string at(const char* key) const {
        return path + "/" + key;
    }
    bool ok() const {
        return valid;
    }

    double num(const char* key, double fallback, double low, double high, bool required = false) const {
        const Json* v = get(key);
        if (!v) {
            if (required && valid) {
                c.fail(at(key), "nothing", between(low, high));
            }
            return fallback;
        }
        if (!v->is_number()) {
            c.fail(at(key), shorten(*v), between(low, high));
            return fallback;
        }
        const double d = v->get<double>();
        if (!(d >= low && d <= high)) {
            c.fail(at(key), shorten(*v), between(low, high));
            return fallback;
        }
        return d;
    }
    int integer(const char* key, int fallback, int low, int high) const {
        const Json* v = get(key);
        if (!v) {
            return fallback;
        }
        if (!v->is_number_integer() || v->get<long long>() < low || v->get<long long>() > high) {
            c.fail(at(key), shorten(*v),
                   "a whole number from " + std::to_string(low) + " to " + std::to_string(high));
            return fallback;
        }
        return int(v->get<long long>());
    }
    bool flag(const char* key, bool fallback) const {
        const Json* v = get(key);
        if (!v) {
            return fallback;
        }
        if (!v->is_boolean()) {
            c.fail(at(key), shorten(*v), "true or false");
            return fallback;
        }
        return v->get<bool>();
    }
    std::string text(const char* key, bool required = false) const {
        const Json* v = get(key);
        if (!v) {
            if (required && valid) {
                c.fail(at(key), "nothing", "a string");
            }
            return {};
        }
        if (!v->is_string()) {
            c.fail(at(key), shorten(*v), "a string");
            return {};
        }
        return v->get<std::string>();
    }
    template <class E>
    E choice(const char* key, E fallback, std::initializer_list<std::pair<const char*, E>> names) const {
        const Json* v = get(key);
        if (!v) {
            return fallback;
        }
        std::string list;
        for (const auto& [name, value] : names) {
            if (v->is_string() && v->get<std::string>() == name) {
                return value;
            }
            list += list.empty() ? std::string("\"") + name + "\"" : std::string(", \"") + name + "\"";
        }
        c.fail(at(key), shorten(*v), "one of " + list);
        return fallback;
    }
    WorldPoint point(const char* key, WorldPoint fallback, double limit = huge) const {
        const Json* v = get(key);
        if (!v) {
            return fallback;
        }
        if (!v->is_array() || v->size() != 2 || !(*v)[0].is_number() || !(*v)[1].is_number() ||
            !(std::abs((*v)[0].get<double>()) <= limit) || !(std::abs((*v)[1].get<double>()) <= limit)) {
            c.fail(at(key), shorten(*v), "[x, y] in metres, each within " + number(limit));
            return fallback;
        }
        return {(*v)[0].get<double>(), (*v)[1].get<double>()};
    }

    Context& c;
    const Json& j;
    std::string path;

private:
    bool valid;
};

bool validId(const std::string& id) {
    if (id.empty() || id.size() > 64) {
        return false;
    }
    for (std::size_t i = 0; i < id.size(); i++) {
        const char ch = id[i];
        const bool ok = (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') ||
                        (i > 0 && (ch == '-' || ch == '_' || ch == '.'));
        if (!ok) {
            return false;
        }
    }
    return true;
}
const char* idRule =
    "lower-case letters, digits, '-', '_' or '.', starting with a letter or digit, at most 64";

/// A number or a parameter binding: 3, or {"param": "power", "scale": 200, "offset": 0}.
Scalar readScalar(Context& c, const Json& j, const std::string& path, double low, double high) {
    if (j.is_number()) {
        const double d = j.get<double>();
        if (!(d >= low && d <= high)) {
            c.fail(path, shorten(j), between(low, high));
            return {low};
        }
        return {d};
    }
    if (j.is_object()) {
        Object o(c, j, path, {"param", "scale", "offset"});
        Scalar s;
        const std::string name = o.text("param", true);
        s.scale = o.num("scale", 1, -huge, huge);
        s.offset = o.num("offset", 0, -huge, huge);
        for (std::size_t i = 0; i < c.parameterNames.size(); i++) {
            if (c.parameterNames[i] == name) {
                s.parameter = int(i);
            }
        }
        if (s.parameter < 0 && !name.empty()) {
            c.fail(path + "/param", "\"" + name + "\"", "the name of a parameter of this effect");
        }
        s.constant = low > 0 ? low : (high < 0 ? high : 0); // used only if the binding is broken
        return s;
    }
    c.fail(path, shorten(j), between(low, high) + " or {\"param\": name, \"scale\": k, \"offset\": o}");
    return {low > 0 ? low : 0};
}

Scalar scalarField(const Object& o, const char* key, double fallback, double low, double high) {
    const Json* v = o.get(key);
    return v ? readScalar(o.c, *v, o.at(key), low, high) : Scalar{fallback};
}

/// A random range: 2, [1, 3], or a parameter binding (both ends the same).
Range rangeField(const Object& o, const char* key, Range fallback, double low, double high) {
    const Json* v = o.get(key);
    if (!v) {
        return fallback;
    }
    const std::string path = o.at(key);
    if (v->is_array()) {
        if (v->size() != 2) {
            o.c.fail(path, shorten(*v), "[low, high]");
            return fallback;
        }
        Range r{readScalar(o.c, (*v)[0], path + "/0", low, high),
                readScalar(o.c, (*v)[1], path + "/1", low, high)};
        if (r.low.parameter < 0 && r.high.parameter < 0 && r.low.constant > r.high.constant) {
            o.c.fail(path, shorten(*v), "low not above high");
        }
        return r;
    }
    const Scalar s = readScalar(o.c, *v, path, low, high);
    return {s, s};
}

/// Keys of a curve: a constant, [[t, v], ...] or {"keys": [[t, v], ...], "interpolation": "smooth"}.
template <class T, class ReadValue>
Curve<T> curveField(const Object& o, const char* key, ReadValue readValue) {
    Curve<T> curve;
    const Json* v = o.get(key);
    if (!v) {
        return curve;
    }
    const std::string path = o.at(key);
    const Json* keys = v;
    std::string keysPath = path;
    if (v->is_object()) {
        Object inner(o.c, *v, path, {"keys", "interpolation"});
        curve.interpolation = inner.choice("interpolation", Interpolation::Linear,
                                           {{"step", Interpolation::Step},
                                            {"linear", Interpolation::Linear},
                                            {"smooth", Interpolation::Smooth}});
        keys = inner.get("keys");
        keysPath = inner.at("keys");
        if (!keys) {
            o.c.fail(keysPath, "nothing", "[[time, value], ...]");
            return curve;
        }
    }
    if (!keys->is_array()) {
        // A single value: the curve is that constant.
        T value{};
        if (readValue(*keys, keysPath, value)) {
            curve.keys.push_back({0, value});
        }
        return curve;
    }
    if (keys->empty()) {
        o.c.fail(keysPath, "[]", "at least one [time, value]");
    }
    float last = -1;
    for (std::size_t i = 0; i < keys->size(); i++) {
        const Json& k = (*keys)[i];
        const std::string kp = keysPath + "/" + std::to_string(i);
        if (!k.is_array() || k.size() != 2 || !k[0].is_number()) {
            o.c.fail(kp, shorten(k), "[time from 0 to 1, value]");
            continue;
        }
        const double t = k[0].get<double>();
        if (!(t >= 0 && t <= 1) || !(float(t) > last)) {
            o.c.fail(kp + "/0", shorten(k[0]), "a time from 0 to 1, above the previous key's");
            continue;
        }
        T value{};
        if (readValue(k[1], kp + "/1", value)) {
            curve.keys.push_back({float(t), value});
            last = float(t);
        }
    }
    return curve;
}

Curve<float> floatCurve(const Object& o, const char* key, double low, double high) {
    return curveField<float>(o, key, [&](const Json& j, const std::string& path, float& out) {
        if (!j.is_number() || !(j.get<double>() >= low && j.get<double>() <= high)) {
            o.c.fail(path, shorten(j), between(low, high));
            return false;
        }
        out = float(j.get<double>());
        return true;
    });
}

bool readColour(Context& c, const Json& j, const std::string& path, Rgb& out) {
    if (!j.is_array() || j.size() != 3) {
        c.fail(path, shorten(j), "[r, g, b] in linear light, each from 0 to 1000");
        return false;
    }
    float v[3];
    for (int i = 0; i < 3; i++) {
        if (!j[std::size_t(i)].is_number() || !(j[std::size_t(i)].get<double>() >= 0) ||
            !(j[std::size_t(i)].get<double>() <= 1000)) {
            c.fail(path, shorten(j), "[r, g, b] in linear light, each from 0 to 1000");
            return false;
        }
        v[i] = float(j[std::size_t(i)].get<double>());
    }
    out = {v[0], v[1], v[2]};
    return true;
}

Curve<Rgb> colourCurve(const Object& o, const char* key) {
    return curveField<Rgb>(o, key, [&](const Json& j, const std::string& path, Rgb& out) {
        return readColour(o.c, j, path, out);
    });
}

ChannelSource channelField(const Object& o, const char* key) {
    const Json* v = o.get(key);
    if (!v) {
        return {};
    }
    const std::initializer_list<std::pair<const char*, ChannelKind>> kinds{
        {"none", ChannelKind::None}, {"alpha", ChannelKind::Alpha}, {"luminance", ChannelKind::Luminance},
        {"red", ChannelKind::Red},   {"green", ChannelKind::Green}, {"blue", ChannelKind::Blue},
        {"map", ChannelKind::Map}};
    if (v->is_string()) {
        // Shorthand: "alpha" is {"from": "alpha", "scale": 1}.
        Json wrapped = Json::object();
        wrapped["from"] = *v;
        Object inner(o.c, wrapped, o.at(key), {"from", "scale"});
        return {inner.choice("from", ChannelKind::None, kinds), 1};
    }
    Object inner(o.c, *v, o.at(key), {"from", "scale"});
    return {inner.choice("from", ChannelKind::None, kinds), float(inner.num("scale", 1, 0, 1000))};
}

EmitterShape readShape(const Object& parent) {
    EmitterShape s;
    const Json* v = parent.get("shape");
    if (!v) {
        return s;
    }
    Object o(parent.c, *v, parent.at("shape"), {"kind", "offset", "to", "radius", "halfSize", "edgeOnly"});
    s.kind = o.choice("kind", EmitterShapeKind::Point,
                      {{"point", EmitterShapeKind::Point},
                       {"segment", EmitterShapeKind::Segment},
                       {"disc", EmitterShapeKind::Disc},
                       {"box", EmitterShapeKind::Box}});
    s.offset = o.point("offset", {}, 1000);
    s.to = o.point("to", s.offset, 1000);
    s.radius = o.num("radius", 0, 0, 1000);
    s.halfSize = o.point("halfSize", {}, 1000);
    s.edgeOnly = o.flag("edgeOnly", false);
    if (s.halfSize.x < 0 || s.halfSize.y < 0) {
        o.c.fail(o.at("halfSize"), "a negative size", "[half width, half height], both 0 or more");
    }
    return s;
}

ParticleDef readParticle(const Object& parent) {
    ParticleDef p;
    const Json* v = parent.get("particle");
    if (!v) {
        return p;
    }
    Object o(parent.c, *v, parent.at("particle"),
             {"lifetime",
              "speed",
              "directionDeg",
              "spreadDeg",
              "inheritVelocity",
              "acceleration",
              "drag",
              "followMedium",
              "rotationDeg",
              "spinDeg",
              "collision",
              "restitution",
              "friction",
              "size",
              "sizeOverLife",
              "colourOverLife",
              "alphaOverLife",
              "emissionOverLife",
              "densityOverLife",
              "occlusionOverLife"});
    p.lifetime = rangeField(o, "lifetime", p.lifetime, 1e-3, 600);
    p.speed = rangeField(o, "speed", p.speed, 0, 1000);
    p.directionRad = o.num("directionDeg", -90, -360, 360) * toRadians;
    p.spreadRad = o.num("spreadDeg", 0, 0, 360) * toRadians;
    p.inheritVelocity = o.num("inheritVelocity", 0, -10, 10);
    p.acceleration = o.point("acceleration", {}, 1000);
    p.drag = o.num("drag", 0, 0, 1000);
    p.followMedium = o.num("followMedium", 0, 0, 1000);
    Range rotation = rangeField(o, "rotationDeg", Range::fixed(0), -36000, 36000);
    Range spin = rangeField(o, "spinDeg", Range::fixed(0), -36000, 36000);
    // Degrees in the file, radians in memory: scale constants and bindings alike.
    for (Scalar* s : {&rotation.low, &rotation.high, &spin.low, &spin.high}) {
        s->constant *= toRadians;
        s->scale *= toRadians;
        s->offset *= toRadians;
    }
    p.rotation = rotation;
    p.spin = spin;
    p.collision = o.choice("collision", Collision::None,
                           {{"none", Collision::None},
                            {"die", Collision::Die},
                            {"bounce", Collision::Bounce},
                            {"stick", Collision::Stick}});
    p.restitution = o.num("restitution", .3, 0, 1);
    p.friction = o.num("friction", .2, 0, 1);
    p.size = rangeField(o, "size", p.size, 1e-4, 1000);
    p.sizeOverLife = floatCurve(o, "sizeOverLife", 0, 1000);
    p.colourOverLife = colourCurve(o, "colourOverLife");
    p.alphaOverLife = floatCurve(o, "alphaOverLife", 0, 1);
    p.emissionOverLife = floatCurve(o, "emissionOverLife", 0, 1e6);
    p.densityOverLife = floatCurve(o, "densityOverLife", 0, 1e6);
    p.occlusionOverLife = floatCurve(o, "occlusionOverLife", 0, 1);
    return p;
}

RenderDef readRender(const Object& parent, const std::vector<TextureDef>& textures) {
    RenderDef r;
    const Json* v = parent.get("render");
    if (!v) {
        return r;
    }
    Object o(parent.c, *v, parent.at("render"),
             {"kind", "texture", "anchor", "blend", "order", "group", "layer", "animation", "emission",
              "density", "occlusion", "onlyThroughMedium", "bloomScale", "importance", "trailStrength",
              "trailPoints", "trailSeconds", "width", "softness"});
    r.kind = o.choice("kind", RenderKind::Sprite,
                      {{"none", RenderKind::None},
                       {"sprite", RenderKind::Sprite},
                       {"trail", RenderKind::Trail},
                       {"beam", RenderKind::Beam}});
    const std::string texture = o.text("texture");
    if (!texture.empty()) {
        for (std::size_t i = 0; i < textures.size(); i++) {
            if (textures[i].id == texture) {
                r.texture = int(i);
            }
        }
        if (r.texture < 0) {
            o.c.fail(o.at("texture"), "\"" + texture + "\"", "the id of a texture of this effect");
        }
    }
    r.anchor = o.point("anchor", r.anchor, 10);
    r.blend = o.choice("blend", Blend::Premultiplied,
                       {{"premultiplied", Blend::Premultiplied}, {"additive", Blend::Additive}});
    r.order = o.integer("order", 0, -1000, 1000);
    r.group = o.choice("group", ResolutionGroup::Sharp,
                       {{"sharp", ResolutionGroup::Sharp}, {"soft", ResolutionGroup::Soft}});
    r.layer = o.choice("layer", Layer::Inside,
                       {{"behind", Layer::Behind}, {"inside", Layer::Inside}, {"front", Layer::Front}});
    if (const Json* a = o.get("animation")) {
        Object an(o.c, *a, o.at("animation"), {"clock", "fps", "end", "phase", "randomPhase", "interpolate"});
        r.animation.clock = an.choice("clock", AnimationClock::Fps,
                                      {{"fps", AnimationClock::Fps}, {"lifetime", AnimationClock::Lifetime}});
        r.animation.fps = an.num("fps", 24, 1e-3, 1000);
        r.animation.end = an.choice(
            "end", AnimationEnd::Loop,
            {{"loop", AnimationEnd::Loop}, {"hold", AnimationEnd::Hold}, {"once", AnimationEnd::Once}});
        r.animation.phaseFrames = an.num("phase", 0, -1e6, 1e6);
        r.animation.randomPhase = an.flag("randomPhase", false);
        r.animation.interpolate = an.flag("interpolate", false);
    }
    r.emission = channelField(o, "emission");
    r.density = channelField(o, "density");
    r.occlusion = channelField(o, "occlusion");
    r.onlyThroughMedium = o.flag("onlyThroughMedium", false);
    r.bloomScale = float(o.num("bloomScale", 1, 0, 1));
    r.importance = float(o.num("importance", 1, 0, 1));
    r.trailStrength = float(o.num("trailStrength", 0, 0, 1));
    r.trailPoints = o.integer("trailPoints", 16, 2, 64); // maxTrailPoints in system.hpp
    r.trailSeconds = o.num("trailSeconds", .25, 1e-3, 60);
    r.widthM = o.num("width", .05, 1e-4, 100);
    r.softness = float(o.num("softness", 0, 0, 1));
    // A map channel needs the map; say which one is missing instead of drawing nothing later.
    const auto needsMap = [&](const ChannelSource& s, const char* key, const std::string TextureDef::* map) {
        if (s.kind != ChannelKind::Map) {
            return;
        }
        if (r.texture < 0 || (textures[std::size_t(r.texture)].*map).empty()) {
            o.c.fail(o.at(key), "\"map\"",
                     std::string("a texture with a \"") + key + "\" map, or another channel");
        }
    };
    needsMap(r.emission, "emission", &TextureDef::emissionPath);
    needsMap(r.density, "density", &TextureDef::densityPath);
    needsMap(r.occlusion, "occlusion", &TextureDef::occlusionPath);
    if (r.kind == RenderKind::Sprite && r.texture < 0 && r.emission.kind != ChannelKind::None &&
        r.emission.kind != ChannelKind::Alpha) {
        o.c.fail(o.at("emission"), "a colour channel without a texture",
                 "\"alpha\" (the soft dot) or a texture");
    }
    return r;
}

TextureDef readTexture(Context& c, const Json& j, const std::string& path) {
    TextureDef t;
    Object o(c, j, path,
             {"id", "path", "emission", "density", "occlusion", "columns", "rows", "first", "frames", "order",
              "colourSpace", "alpha", "padding", "maxMip", "sharp"});
    t.id = o.text("id", true);
    if (!t.id.empty() && !validId(t.id)) {
        c.fail(o.at("id"), "\"" + t.id + "\"", idRule);
    }
    t.path = o.text("path", true);
    t.emissionPath = o.text("emission");
    t.densityPath = o.text("density");
    t.occlusionPath = o.text("occlusion");
    t.columns = o.integer("columns", 1, 1, 256);
    t.rows = o.integer("rows", 1, 1, 256);
    t.first = o.integer("first", 0, 0, 65535);
    t.frames = o.integer("frames", t.columns * t.rows - t.first, 1, 65536);
    t.order =
        o.choice("order", ReadOrder::Rows, {{"rows", ReadOrder::Rows}, {"columns", ReadOrder::Columns}});
    t.colourSpace = o.choice("colourSpace", ColourSpace::Srgb,
                             {{"srgb", ColourSpace::Srgb}, {"linear", ColourSpace::Linear}});
    t.alpha = o.choice("alpha", AlphaMode::Straight,
                       {{"straight", AlphaMode::Straight}, {"premultiplied", AlphaMode::Premultiplied}});
    t.paddingPx = o.integer("padding", 0, 0, 256);
    t.maxMip = o.integer("maxMip", -1, -1, 16);
    t.sharp = o.flag("sharp", false);
    if (t.first >= t.columns * t.rows) {
        // Also when `frames` is left out: its default would be no frames at all.
        c.fail(path + "/first", std::to_string(t.first),
               "a cell of the grid, below columns x rows = " + std::to_string(t.columns * t.rows));
    } else if (t.first + t.frames > t.columns * t.rows) {
        c.fail(path + "/frames", std::to_string(t.frames),
               "first + frames at most columns x rows = " + std::to_string(t.columns * t.rows));
    }
    // Pixel sizes: each map must divide into the grid, and padding must leave something of every cell.
    const auto checkImage = [&](const std::string& file, const char* key) {
        if (file.empty()) {
            return;
        }
        if (!c.images) {
            c.unchecked.push_back(t.id + ": pixel size of " + file);
            return;
        }
        const std::optional<GridSize> size = c.images(file);
        if (!size) {
            c.fail(o.at(key), "\"" + file + "\"", "an image below the asset folder");
            return;
        }
        if (size->width % t.columns != 0 || size->height % t.rows != 0) {
            c.fail(o.at(key), std::to_string(size->width) + " x " + std::to_string(size->height) + " pixels",
                   "a size divisible into " + std::to_string(t.columns) + " x " + std::to_string(t.rows) +
                       " cells");
        } else if (2 * t.paddingPx >= std::min(size->width / t.columns, size->height / t.rows)) {
            c.fail(path + "/padding", std::to_string(t.paddingPx), "less than half of a cell of " + file);
        }
    };
    checkImage(t.path, "path");
    checkImage(t.emissionPath, "emission");
    checkImage(t.densityPath, "density");
    checkImage(t.occlusionPath, "occlusion");
    return t;
}

Parameter readParameter(Context& c, const Json& j, const std::string& path) {
    Parameter p;
    Object o(c, j, path,
             {"name", "unit", "default", "min", "max", "interpolation", "easeSeconds", "tunable"});
    p.name = o.text("name", true);
    if (!p.name.empty() && !validId(p.name)) {
        c.fail(o.at("name"), "\"" + p.name + "\"", idRule);
    }
    p.unit = o.text("unit");
    p.minimum = o.num("min", 0, -huge, huge);
    p.maximum = o.num("max", 1, -huge, huge);
    p.defaultValue = o.num("default", p.minimum, -huge, huge, true);
    if (p.minimum > p.maximum) {
        c.fail(o.at("max"), number(p.maximum), "at least min = " + number(p.minimum));
    } else if (p.defaultValue < p.minimum || p.defaultValue > p.maximum) {
        c.fail(o.at("default"), number(p.defaultValue), between(p.minimum, p.maximum));
    }
    p.interpolation = o.choice("interpolation", Interpolation::Step,
                               {{"step", Interpolation::Step},
                                {"linear", Interpolation::Linear},
                                {"smooth", Interpolation::Smooth}});
    p.easeSeconds = o.num("easeSeconds", 0, 0, 600);
    p.tunable = o.flag("tunable", true);
    return p;
}

LightDef readLight(Context& c, const Json& j, const std::string& path,
                   const std::vector<std::string>& emitterIds) {
    LightDef l;
    Object o(c, j, path,
             {"id", "shape", "offset", "to", "radius", "halfSize", "colour", "intensity", "overTime", "start",
              "duration", "directional", "directionDeg", "apertureDeg", "followEmitter", "opaque",
              "alsoIn3D"});
    l.id = o.text("id", true);
    if (!l.id.empty() && !validId(l.id)) {
        c.fail(o.at("id"), "\"" + l.id + "\"", idRule);
    }
    l.shape =
        o.choice("shape", SourceShape::Disc,
                 {{"disc", SourceShape::Disc}, {"segment", SourceShape::Segment}, {"box", SourceShape::Box}});
    l.offset = o.point("offset", {}, 1000);
    l.to = o.point("to", l.offset, 1000);
    l.radius = o.num("radius", .1, 1e-4, 1000);
    l.halfSize = o.point("halfSize", l.halfSize, 1000);
    if (const Json* v = o.get("colour")) {
        readColour(c, *v, o.at("colour"), l.colour);
    }
    l.intensity = scalarField(o, "intensity", 1, 0, 1e6);
    l.overTime = floatCurve(o, "overTime", 0, 1e6);
    l.start = o.num("start", 0, 0, 1e6);
    l.duration = o.num("duration", 0, 0, 1e6);
    l.directional = o.flag("directional", false);
    l.directionRad = o.num("directionDeg", 0, -360, 360) * toRadians;
    l.apertureRad = o.num("apertureDeg", 180, 1, 360) * toRadians;
    const std::string follow = o.text("followEmitter");
    for (std::size_t i = 0; i < emitterIds.size(); i++) {
        if (emitterIds[i] == follow) {
            l.followEmitter = int(i);
        }
    }
    if (!follow.empty() && l.followEmitter < 0) {
        c.fail(o.at("followEmitter"), "\"" + follow + "\"", "the id of an emitter of this effect");
    }
    l.opaque = o.flag("opaque", false);
    l.alsoIn3D = o.flag("alsoIn3D", false);
    return l;
}

MediumEventDef readMedium(Context& c, const Json& j, const std::string& path,
                          const std::vector<std::string>& emitterIds) {
    MediumEventDef m;
    Object o(c, j, path,
             {"kind", "offset", "at", "duration", "radius", "amount", "speed", "width", "directionDeg",
              "followEmitter"});
    m.kind = o.choice("kind", MediumKind::Puff,
                      {{"puff", MediumKind::Puff},
                       {"source", MediumKind::Source},
                       {"hollow", MediumKind::Hollow},
                       {"impulse", MediumKind::Impulse},
                       {"shockwave", MediumKind::Shockwave},
                       {"wind", MediumKind::Wind},
                       {"vortex", MediumKind::Vortex}});
    m.offset = o.point("offset", {}, 1000);
    m.at = o.num("at", 0, 0, 1e6);
    m.duration = o.num("duration", 0, 0, 1e6);
    m.radius = o.num("radius", 1, 1e-3, 1000);
    m.amount = scalarField(o, "amount", 1, m.kind == MediumKind::Hollow ? 0 : -1e6,
                           m.kind == MediumKind::Hollow ? 1 : 1e6);
    m.speed = o.num("speed", 20, 1e-3, 1e4);
    m.width = o.num("width", .5, 1e-3, 1000);
    m.directionRad = o.num("directionDeg", 0, -360, 360) * toRadians;
    const std::string follow = o.text("followEmitter");
    for (std::size_t i = 0; i < emitterIds.size(); i++) {
        if (emitterIds[i] == follow) {
            m.followEmitter = int(i);
        }
    }
    if (!follow.empty() && m.followEmitter < 0) {
        c.fail(o.at("followEmitter"), "\"" + follow + "\"", "the id of an emitter of this effect");
    }
    return m;
}

CostDef readCost(const Object& parent) {
    CostDef k;
    const Json* v = parent.get("cost");
    if (!v) {
        return k;
    }
    Object o(parent.c, *v, parent.at("cost"),
             {"priority", "maxParticles", "maxDepth", "maxChildren", "maxEventsPerStep", "reach", "offscreen",
              "mayThin", "mayStepFrames", "stopSeconds"});
    k.priority = o.integer("priority", 2, 0, 3);
    k.maxParticles = o.integer("maxParticles", 1000, 1, 1000000);
    k.maxDepth = o.integer("maxDepth", 2, 0, 8);
    k.maxChildren = o.integer("maxChildren", 512, 0, 1000000);
    k.maxEventsPerStep = o.integer("maxEventsPerStep", 64, 1, 100000);
    k.reachM = o.num("reach", 4, 0, 1000);
    k.offscreen =
        o.choice("offscreen", Offscreen::Simulate,
                 {{"simulate", Offscreen::Simulate}, {"pause", Offscreen::Pause}, {"cull", Offscreen::Cull}});
    k.mayThin = o.flag("mayThin", true);
    k.mayStepFrames = o.flag("mayStepFrames", true);
    k.stopSeconds = o.num("stopSeconds", 3, 0, 600);
    return k;
}

/// Emitter events refer to emitters by id; a chain of them must not lead back to where it began, because a
/// death that spawns its own kind would grow without end within the depth limit's patience.
void checkEmitterCycles(Context& c, const EffectDefinition& e) {
    const std::size_t n = e.emitters.size();
    std::vector<int> state(n, 0); // 0 unseen, 1 on the current path, 2 done
    std::vector<std::size_t> path;
    const auto visit = [&](auto& self, std::size_t i) -> bool {
        state[i] = 1;
        path.push_back(i);
        for (const EventDef& ev : e.emitters[i].events) {
            if (ev.emitter < 0) {
                continue;
            }
            const auto t = std::size_t(ev.emitter);
            if (state[t] == 1) {
                std::string chain;
                bool on = false;
                for (std::size_t p : path) {
                    on = on || p == t;
                    if (on) {
                        chain += e.emitters[p].id + " -> ";
                    }
                }
                c.fail("/emitters/" + std::to_string(i) + "/events", chain + e.emitters[t].id,
                       "events that do not lead back to the emitter they start from");
                return true;
            }
            if (state[t] == 0 && self(self, t)) {
                return true;
            }
        }
        path.pop_back();
        state[i] = 2;
        return false;
    };
    for (std::size_t i = 0; i < n; i++) {
        if (state[i] == 0 && visit(visit, i)) {
            return;
        }
    }
}
} // namespace

std::string Problem::text() const {
    return effect + " " + path + ": got " + received + ", expected " + expected;
}

ParseResult parseEffect(std::string_view json, std::string_view sourceName, const ImageProbe& images) {
    Context c;
    c.effect = std::string(sourceName);
    c.images = images;
    ParseResult result;
    Json root;
    try {
        root = Json::parse(json.begin(), json.end());
    } catch (const nlohmann::json::parse_error& error) {
        // The parser's message says where (byte offset) and what it expected.
        result.problems.push_back(
            {c.effect, "", "text that is not JSON", std::string("valid JSON: ") + error.what()});
        return result;
    }
    auto effect = std::make_shared<EffectDefinition>();
    Object o(c, root, "",
             {"schema", "id", "name", "origin", "obstacleRadius", "parameters", "textures", "emitters",
              "lights", "medium", "cost"});
    if (!o.ok()) {
        result.problems = std::move(c.problems);
        return result;
    }
    const std::string schema = o.text("schema", true);
    if (schema != effectSchema) {
        c.fail("/schema", "\"" + schema + "\"", "\"" + std::string(effectSchema) + "\"");
        result.problems = std::move(c.problems);
        return result; // another version: no use reading further by this one's rules
    }
    effect->id = o.text("id", true);
    if (!validId(effect->id)) {
        c.fail("/id", "\"" + effect->id + "\"", idRule);
    } else {
        c.effect = effect->id;
    }
    effect->name = o.text("name");
    effect->obstacleRadius = o.num("obstacleRadius", 0, 0, 64);
    effect->origin = o.text("origin");

    const auto list = [&](const char* key) -> const Json* {
        const Json* v = o.get(key);
        if (v && !v->is_array()) {
            c.fail(o.at(key), shorten(*v), "an array");
            return nullptr;
        }
        return v;
    };
    // Parameters first: every Scalar below may refer to them by name.
    if (const Json* ps = list("parameters")) {
        std::set<std::string> seen;
        for (std::size_t i = 0; i < ps->size(); i++) {
            Parameter p = readParameter(c, (*ps)[i], "/parameters/" + std::to_string(i));
            if (!seen.insert(p.name).second) {
                c.fail("/parameters/" + std::to_string(i) + "/name", "\"" + p.name + "\"",
                       "a name used once");
            }
            c.parameterNames.push_back(p.name);
            effect->parameters.push_back(std::move(p));
        }
    }
    if (const Json* ts = list("textures")) {
        std::set<std::string> seen;
        for (std::size_t i = 0; i < ts->size(); i++) {
            TextureDef t = readTexture(c, (*ts)[i], "/textures/" + std::to_string(i));
            if (!seen.insert(t.id).second) {
                c.fail("/textures/" + std::to_string(i) + "/id", "\"" + t.id + "\"", "an id used once");
            }
            effect->textures.push_back(std::move(t));
        }
    }
    // Emitter ids are read before the emitters, so that events may name emitters defined after them.
    std::vector<std::string> emitterIds;
    const Json* es = list("emitters");
    if (es) {
        for (const Json& e : *es) {
            emitterIds.push_back(e.is_object() && e.contains("id") && e["id"].is_string()
                                     ? e["id"].get<std::string>()
                                     : std::string());
        }
    }
    if (es) {
        std::set<std::string> seen;
        for (std::size_t i = 0; i < es->size(); i++) {
            const std::string path = "/emitters/" + std::to_string(i);
            Object eo(c, (*es)[i], path,
                      {"id", "shape", "space", "start", "duration", "loop", "rate", "bursts", "spawnedOnly",
                       "particle", "render", "events"});
            EmitterDef e;
            e.id = eo.text("id", true);
            if (!e.id.empty() && !validId(e.id)) {
                c.fail(eo.at("id"), "\"" + e.id + "\"", idRule);
            }
            if (!seen.insert(e.id).second) {
                c.fail(eo.at("id"), "\"" + e.id + "\"", "an id used once");
            }
            e.shape = readShape(eo);
            e.space =
                eo.choice("space", Space::World,
                          {{"world", Space::World}, {"local", Space::Local}, {"screen", Space::Screen}});
            e.timing.start = eo.num("start", 0, 0, 1e6);
            e.timing.duration = eo.num("duration", 0, 0, 1e6);
            e.timing.loop = eo.flag("loop", false);
            if (e.timing.loop && e.timing.duration <= 0) {
                c.fail(eo.at("loop"), "true with no duration", "a duration above 0 for a looping emitter");
            }
            e.timing.rate = scalarField(eo, "rate", 0, 0, 1e6);
            if (const Json* bs = eo.get("bursts")) {
                if (!bs->is_array()) {
                    c.fail(eo.at("bursts"), shorten(*bs), "an array of {\"at\": s, \"count\": n}");
                } else {
                    for (std::size_t b = 0; b < bs->size(); b++) {
                        Object bo(c, (*bs)[b], eo.at("bursts") + "/" + std::to_string(b), {"at", "count"});
                        Burst burst;
                        burst.at = bo.num("at", 0, 0, 1e6);
                        burst.count = rangeField(bo, "count", Range::fixed(1), 0, 1e6);
                        if (e.timing.duration > 0 && burst.at >= e.timing.duration) {
                            c.fail(bo.at("at"), number(burst.at),
                                   "a time before the end of the cycle (" + number(e.timing.duration) +
                                       " s)");
                        }
                        e.timing.bursts.push_back(burst);
                    }
                }
            }
            e.spawnedOnly = eo.flag("spawnedOnly", false);
            e.particle = readParticle(eo);
            e.render = readRender(eo, effect->textures);
            if (const Json* evs = eo.get("events")) {
                if (!evs->is_array()) {
                    c.fail(eo.at("events"), shorten(*evs), "an array of events");
                } else {
                    for (std::size_t k = 0; k < evs->size(); k++) {
                        Object vo(c, (*evs)[k], eo.at("events") + "/" + std::to_string(k),
                                  {"on", "at", "emitter", "effect", "delay", "probability", "count",
                                   "maxPerSecond", "inheritVelocity"});
                        EventDef ev;
                        ev.on = vo.choice("on", Trigger::Death,
                                          {{"birth", Trigger::Birth},
                                           {"death", Trigger::Death},
                                           {"contact", Trigger::Contact},
                                           {"time", Trigger::Time}});
                        ev.atSeconds = vo.num("at", 0, 0, 1e6);
                        const std::string target = vo.text("emitter");
                        ev.effect = vo.text("effect");
                        for (std::size_t t = 0; t < emitterIds.size(); t++) {
                            if (emitterIds[t] == target) {
                                ev.emitter = int(t);
                            }
                        }
                        if (target.empty() == ev.effect.empty()) {
                            c.fail(vo.path, shorten((*evs)[k]), "exactly one of \"emitter\" and \"effect\"");
                        } else if (!target.empty() && ev.emitter < 0) {
                            c.fail(vo.at("emitter"), "\"" + target + "\"",
                                   "the id of an emitter of this effect");
                        } else if (!ev.effect.empty() && !validId(ev.effect)) {
                            c.fail(vo.at("effect"), "\"" + ev.effect + "\"", idRule);
                        }
                        ev.delaySeconds = vo.num("delay", 0, 0, 600);
                        ev.probability = vo.num("probability", 1, 0, 1);
                        ev.count = rangeField(vo, "count", Range::fixed(1), 0, 1e5);
                        ev.maxPerSecond = vo.num("maxPerSecond", 0, 0, 1e6);
                        ev.inheritVelocity = vo.num("inheritVelocity", 0, -10, 10);
                        if (!ev.effect.empty()) {
                            effect->references.push_back(ev.effect);
                        }
                        e.events.push_back(std::move(ev));
                    }
                }
            }
            effect->emitters.push_back(std::move(e));
        }
    }
    if (const Json* ls = list("lights")) {
        std::set<std::string> seen;
        for (std::size_t i = 0; i < ls->size(); i++) {
            LightDef l = readLight(c, (*ls)[i], "/lights/" + std::to_string(i), emitterIds);
            if (!seen.insert(l.id).second) {
                c.fail("/lights/" + std::to_string(i) + "/id", "\"" + l.id + "\"", "an id used once");
            }
            effect->lights.push_back(std::move(l));
        }
    }
    if (const Json* ms = list("medium")) {
        for (std::size_t i = 0; i < ms->size(); i++) {
            effect->medium.push_back(readMedium(c, (*ms)[i], "/medium/" + std::to_string(i), emitterIds));
        }
    }
    effect->cost = readCost(o);
    if (effect->emitters.empty() && effect->lights.empty() && effect->medium.empty()) {
        c.fail("/emitters", "nothing to play", "at least one emitter, light or medium event");
    }
    checkEmitterCycles(c, *effect);
    result.unchecked = std::move(c.unchecked);
    if (!c.problems.empty()) {
        result.problems = std::move(c.problems);
        return result;
    }
    result.definition = std::move(effect);
    return result;
}
} // namespace prkos::aether
