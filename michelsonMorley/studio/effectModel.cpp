#include "studio/effectModel.hpp"

#include "studio/effectSchema.hpp"

#include "prkos/aether/definition.hpp"

#include <algorithm>
#include <array>
#include <map>
#include <set>

namespace michelsonMorley {
namespace aether = prkos::aether;

namespace {
constexpr double pi = 3.141592653589793;

/// @return Radians of the structs in the file's degrees. Divided by pi first, so that pi/2 gives exactly
/// 90 and pi exactly 180 (multiplying by 180/pi would leave a last-bit error).
double degrees(double radians) {
    return radians / pi * 180;
}

Json point(prkos::WorldPoint p) {
    return Json::array({p.x, p.y});
}

Json rgb(aether::Rgb c) {
    return Json::array({double(c.r), double(c.g), double(c.b)});
}

/// @return A constant range in the file's form: one number, or [low, high].
Json range(const aether::Range& r, double factor = 1) {
    if (r.low.constant == r.high.constant) {
        return r.low.constant * factor;
    }
    return Json::array({r.low.constant * factor, r.high.constant * factor});
}

template <class E, std::size_t N> Json name(E value, const std::array<const char*, N>& names) {
    return names[std::size_t(value)];
}

// The file's names of Aether's enumerations, in the order of their enumerators (definition.hpp, curves.hpp).
constexpr std::array<const char*, 3> interpolationNames{"step", "linear", "smooth"};
constexpr std::array<const char*, 2> readOrderNames{"rows", "columns"};
constexpr std::array<const char*, 2> colourSpaceNames{"srgb", "linear"};
constexpr std::array<const char*, 2> alphaNames{"straight", "premultiplied"};
constexpr std::array<const char*, 3> spaceNames{"world", "local", "screen"};
constexpr std::array<const char*, 4> shapeKindNames{"point", "segment", "disc", "box"};
constexpr std::array<const char*, 4> collisionNames{"none", "die", "bounce", "stick"};
constexpr std::array<const char*, 4> renderKindNames{"none", "sprite", "trail", "beam"};
constexpr std::array<const char*, 2> blendNames{"premultiplied", "additive"};
constexpr std::array<const char*, 2> groupNames{"sharp", "soft"};
constexpr std::array<const char*, 3> layerNames{"behind", "inside", "front"};
constexpr std::array<const char*, 2> clockNames{"fps", "lifetime"};
constexpr std::array<const char*, 3> endNames{"loop", "hold", "once"};
constexpr std::array<const char*, 7> channelNames{"none",  "alpha", "luminance", "red",
                                                  "green", "blue",  "map"};
constexpr std::array<const char*, 4> triggerNames{"birth", "death", "contact", "time"};
constexpr std::array<const char*, 3> sourceShapeNames{"disc", "segment", "box"};
constexpr std::array<const char*, 7> mediumKindNames{"puff",      "source", "hollow", "impulse",
                                                     "shockwave", "wind",   "vortex"};
constexpr std::array<const char*, 3> offscreenNames{"simulate", "pause", "cull"};

FieldDefault is(Json value, std::string note = {}) {
    return {std::move(value), std::move(note)};
}
FieldDefault noted(std::string note) {
    return {std::nullopt, std::move(note)};
}

/// @brief The default of a field in the file's units, read from a default-constructed Aether struct.
FieldDefault defaultOf(NodeKind kind, std::string_view key) {
    switch (kind) {
    case NodeKind::Effect: {
        const aether::EffectDefinition d{};
        if (key == "schema") {
            return is(d.schema);
        }
        if (key == "obstacleRadius") {
            return is(d.obstacleRadius);
        }
        if (key == "id") {
            return noted("required");
        }
        return is("", "none");
    }
    case NodeKind::Parameter: {
        const aether::Parameter p{};
        if (key == "name") {
            return noted("required");
        }
        if (key == "default") {
            return noted("required");
        }
        if (key == "unit") {
            return is(p.unit, "none");
        }
        if (key == "min") {
            return is(p.minimum);
        }
        if (key == "max") {
            return is(p.maximum);
        }
        if (key == "interpolation") {
            return is(name(p.interpolation, interpolationNames));
        }
        if (key == "easeSeconds") {
            return is(p.easeSeconds);
        }
        if (key == "tunable") {
            return is(p.tunable);
        }
        break;
    }
    case NodeKind::Texture: {
        const aether::TextureDef t{};
        if (key == "id" || key == "path") {
            return noted("required");
        }
        if (key == "emission" || key == "density" || key == "occlusion") {
            return noted("none");
        }
        if (key == "columns") {
            return is(t.columns);
        }
        if (key == "rows") {
            return is(t.rows);
        }
        if (key == "first") {
            return is(t.first);
        }
        if (key == "frames") {
            return noted("all cells from first: columns x rows - first");
        }
        if (key == "order") {
            return is(name(t.order, readOrderNames));
        }
        if (key == "colourSpace") {
            return is(name(t.colourSpace, colourSpaceNames));
        }
        if (key == "alpha") {
            return is(name(t.alpha, alphaNames));
        }
        if (key == "padding") {
            return is(t.paddingPx);
        }
        if (key == "maxMip") {
            return is(t.maxMip, "-1: derived from the padding");
        }
        if (key == "sharp") {
            return is(t.sharp);
        }
        break;
    }
    case NodeKind::Emitter: {
        const aether::EmitterDef e{};
        if (key == "id") {
            return noted("required");
        }
        if (key == "space") {
            return is(name(e.space, spaceNames));
        }
        if (key == "start") {
            return is(e.timing.start);
        }
        if (key == "duration") {
            return is(e.timing.duration, "0: never ends");
        }
        if (key == "loop") {
            return is(e.timing.loop);
        }
        if (key == "rate") {
            return is(e.timing.rate.constant);
        }
        if (key == "bursts") {
            return is(Json::array(), "none");
        }
        if (key == "spawnedOnly") {
            return is(e.spawnedOnly);
        }
        return noted("its own defaults");
    }
    case NodeKind::Shape: {
        const aether::EmitterShape s{};
        if (key == "kind") {
            return is(name(s.kind, shapeKindNames));
        }
        if (key == "offset") {
            return is(point(s.offset));
        }
        if (key == "to") {
            return noted("the same as offset");
        }
        if (key == "radius") {
            return is(s.radius);
        }
        if (key == "halfSize") {
            return is(point(s.halfSize));
        }
        if (key == "edgeOnly") {
            return is(s.edgeOnly);
        }
        break;
    }
    case NodeKind::Particle: {
        const aether::ParticleDef p{};
        const std::map<std::string_view, FieldDefault> table{
            {"lifetime", is(range(p.lifetime))},
            {"speed", is(range(p.speed))},
            {"directionDeg", is(degrees(p.directionRad), "up (y grows downwards)")},
            {"spreadDeg", is(degrees(p.spreadRad))},
            {"inheritVelocity", is(p.inheritVelocity)},
            {"acceleration", is(point(p.acceleration))},
            {"drag", is(p.drag)},
            {"followMedium", is(p.followMedium)},
            {"rotationDeg", is(range(p.rotation, 180 / pi))},
            {"spinDeg", is(range(p.spin, 180 / pi))},
            {"collision", is(name(p.collision, collisionNames))},
            {"restitution", is(p.restitution)},
            {"friction", is(p.friction)},
            {"size", is(range(p.size))},
            {"sizeOverLife", is(1, "empty curve: 1")},
            {"colourOverLife", is(rgb({1, 1, 1}), "empty curve: white")},
            {"alphaOverLife", is(1, "empty curve: 1")},
            {"emissionOverLife", is(0, "empty curve: no light")},
            {"densityOverLife", is(0, "empty curve: no density")},
            {"occlusionOverLife", is(0, "empty curve: blocks nothing")},
        };
        if (const auto found = table.find(key); found != table.end()) {
            return found->second;
        }
        break;
    }
    case NodeKind::Render: {
        const aether::RenderDef r{};
        const std::map<std::string_view, FieldDefault> table{
            {"kind", is(name(r.kind, renderKindNames))},
            {"texture", noted("none: a soft round dot")},
            {"anchor", is(point(r.anchor))},
            {"blend", is(name(r.blend, blendNames))},
            {"order", is(r.order)},
            {"group", is(name(r.group, groupNames))},
            {"layer", is(name(r.layer, layerNames))},
            {"animation", noted("its own defaults")},
            {"emission", is(name(r.emission.kind, channelNames))},
            {"density", is(name(r.density.kind, channelNames))},
            {"occlusion", is(name(r.occlusion.kind, channelNames))},
            {"onlyThroughMedium", is(r.onlyThroughMedium)},
            {"bloomScale", is(double(r.bloomScale))},
            {"importance", is(double(r.importance))},
            {"trailStrength", is(double(r.trailStrength))},
            {"softness", is(double(r.softness))},
            {"trailPoints", is(r.trailPoints)},
            {"trailSeconds", is(r.trailSeconds)},
            {"width", is(r.widthM)},
        };
        if (const auto found = table.find(key); found != table.end()) {
            return found->second;
        }
        break;
    }
    case NodeKind::Animation: {
        const aether::Animation a{};
        if (key == "clock") {
            return is(name(a.clock, clockNames));
        }
        if (key == "fps") {
            return is(a.fps);
        }
        if (key == "end") {
            return is(name(a.end, endNames));
        }
        if (key == "phase") {
            return is(a.phaseFrames);
        }
        if (key == "randomPhase") {
            return is(a.randomPhase);
        }
        if (key == "interpolate") {
            return is(a.interpolate);
        }
        break;
    }
    case NodeKind::Event: {
        const aether::EventDef v{};
        const std::map<std::string_view, FieldDefault> table{
            {"on", is(name(v.on, triggerNames))},
            {"at", is(v.atSeconds)},
            {"emitter", noted("exactly one of emitter and effect")},
            {"effect", noted("exactly one of emitter and effect")},
            {"delay", is(v.delaySeconds)},
            {"probability", is(v.probability)},
            {"count", is(range(v.count))},
            {"maxPerSecond", is(v.maxPerSecond, "0: no limit")},
            {"inheritVelocity", is(v.inheritVelocity)},
        };
        if (const auto found = table.find(key); found != table.end()) {
            return found->second;
        }
        break;
    }
    case NodeKind::Light: {
        const aether::LightDef l{};
        const std::map<std::string_view, FieldDefault> table{
            {"id", noted("required")},
            {"shape", is(name(l.shape, sourceShapeNames))},
            {"offset", is(point(l.offset))},
            {"to", noted("the same as offset")},
            {"radius", is(l.radius)},
            {"halfSize", is(point(l.halfSize))},
            {"colour", is(rgb(l.colour))},
            {"intensity", is(l.intensity.constant)},
            {"overTime", is(1, "empty curve: 1")},
            {"start", is(l.start)},
            {"duration", is(l.duration, "0: while the effect plays")},
            {"directional", is(l.directional)},
            {"directionDeg", is(degrees(l.directionRad))},
            {"apertureDeg", is(degrees(l.apertureRad))},
            {"followEmitter", noted("none: sits at its offset")},
            {"opaque", is(l.opaque)},
            {"alsoIn3D", is(l.alsoIn3D, "also light game surfaces with this disc, outside the workbench")},
        };
        if (const auto found = table.find(key); found != table.end()) {
            return found->second;
        }
        break;
    }
    case NodeKind::MediumEvent: {
        const aether::MediumEventDef m{};
        const std::map<std::string_view, FieldDefault> table{
            {"kind", is(name(m.kind, mediumKindNames))},
            {"offset", is(point(m.offset))},
            {"at", is(m.at)},
            {"duration", is(m.duration, "0: while the effect plays")},
            {"radius", is(m.radius)},
            {"amount", is(m.amount.constant)},
            {"speed", is(m.speed)},
            {"width", is(m.width)},
            {"directionDeg", is(degrees(m.directionRad))},
            {"followEmitter", noted("none: sits at its offset")},
        };
        if (const auto found = table.find(key); found != table.end()) {
            return found->second;
        }
        break;
    }
    case NodeKind::Cost: {
        const aether::CostDef c{};
        const std::map<std::string_view, FieldDefault> table{
            {"priority", is(c.priority, "0 essential .. 3 decorative")},
            {"maxParticles", is(c.maxParticles)},
            {"maxDepth", is(c.maxDepth)},
            {"maxChildren", is(c.maxChildren)},
            {"maxEventsPerStep", is(c.maxEventsPerStep)},
            {"reach", is(c.reachM)},
            {"offscreen", is(name(c.offscreen, offscreenNames))},
            {"mayThin", is(c.mayThin)},
            {"mayStepFrames", is(c.mayStepFrames)},
            {"stopSeconds", is(c.stopSeconds)},
        };
        if (const auto found = table.find(key); found != table.end()) {
            return found->second;
        }
        break;
    }
    default:
        break;
    }
    return {};
}

bool endsWith(std::string_view text, std::string_view tail) {
    return text.size() >= tail.size() && text.substr(text.size() - tail.size()) == tail;
}

/// @brief The unit of a field, read from its name (the format names units in keys: `spreadDeg`,
/// `easeSeconds`) and from the conventions of EFFECTS.md for the others.
std::string unitOf(NodeKind kind, std::string_view key) {
    if (key == "spinDeg") {
        return "deg/s";
    }
    if (endsWith(key, "Deg")) {
        return "deg";
    }
    if (endsWith(key, "Seconds")) {
        return "s";
    }
    static const std::map<std::string_view, std::string_view> byName{
        {"at", "s"},
        {"start", "s"},
        {"duration", "s"},
        {"delay", "s"},
        {"lifetime", "s"},
        {"rate", "1/s"},
        {"maxPerSecond", "1/s"},
        {"fps", "1/s"},
        {"speed", "m/s"},
        {"acceleration", "m/s2"},
        {"drag", "1/s"},
        {"followMedium", "1/s"},
        {"size", "m"},
        {"radius", "m"},
        {"width", "m"},
        {"reach", "m"},
        {"offset", "m"},
        {"to", "m"},
        {"halfSize", "m"},
        {"colour", "linear RGB"},
        {"colourOverLife", "linear RGB"},
        {"padding", "px"},
        {"anchor", "frame 0..1"},
        {"phase", "frames"},
        {"count", "particles"},
        {"maxParticles", "particles"},
        {"maxChildren", "particles"},
        {"trailPoints", "points"},
        {"intensity", "power"},
    };
    if (kind == NodeKind::MediumEvent && key == "amount") {
        return "per kind (density, share or m/s)";
    }
    const auto found = byName.find(key);
    return found == byName.end() ? std::string() : std::string(found->second);
}

ApplyPolicy policyOf(NodeKind kind, std::string_view key) {
    switch (kind) {
    case NodeKind::Effect:
        if (key == "name" || key == "origin") {
            return ApplyPolicy::NoEffect;
        }
        return key == "cost" ? ApplyPolicy::NextFrame : ApplyPolicy::NewLayout;
    case NodeKind::Parameter:
        if (key == "name") {
            return ApplyPolicy::NewLayout;
        }
        if (key == "default") {
            return ApplyPolicy::NewInstances;
        }
        return key == "unit" || key == "tunable" ? ApplyPolicy::NoEffect : ApplyPolicy::NextFrame;
    case NodeKind::Texture:
        return key == "id" || key == "path" || key == "columns" || key == "rows" ? ApplyPolicy::NewLayout
                                                                                 : ApplyPolicy::NextFrame;
    case NodeKind::Emitter:
        return key == "id" || key == "space" ? ApplyPolicy::NewLayout : ApplyPolicy::NextBirths;
    case NodeKind::Shape:
    case NodeKind::Particle:
        return ApplyPolicy::NextBirths;
    case NodeKind::Render:
        return key == "kind" || key == "trailStrength" || key == "trailPoints" ? ApplyPolicy::NewLayout
                                                                               : ApplyPolicy::NextFrame;
    case NodeKind::Light:
        if (key == "id") {
            return ApplyPolicy::NewLayout;
        }
        return key == "alsoIn3D" ? ApplyPolicy::NoEffect : ApplyPolicy::NextFrame;
    default:
        return ApplyPolicy::NextFrame;
    }
}

const Json& schemaDocument() {
    static const Json schema = Json::parse(effectSchemaText());
    return schema;
}

/// @return The schema object of a node kind's fields, or null for groups.
const Json* schemaObject(NodeKind kind) {
    const Json& s = schemaDocument();
    const auto def = [&](const char* name) { return &s["$defs"][name]; };
    switch (kind) {
    case NodeKind::Effect:
        return &s;
    case NodeKind::Parameter:
        return def("parameter");
    case NodeKind::Texture:
        return def("texture");
    case NodeKind::Emitter:
        return def("emitter");
    case NodeKind::Shape:
        return def("shape");
    case NodeKind::Particle:
        return def("particle");
    case NodeKind::Render:
        return def("render");
    case NodeKind::Animation:
        return def("animation");
    case NodeKind::Event:
        return def("event");
    case NodeKind::Light:
        return def("light");
    case NodeKind::MediumEvent:
        return def("mediumEvent");
    case NodeKind::Cost:
        return def("cost");
    default:
        return nullptr;
    }
}

FieldDescriptor describeField(NodeKind kind, const std::string& key, const Json& property,
                              const Json& owner) {
    FieldDescriptor d;
    d.key = key;
    d.description = valueOr(property, "description", std::string());
    if (owner.contains("required")) {
        for (const Json& r : owner["required"]) {
            d.required = d.required || r == key;
        }
    }
    const auto numeric = [&](const Json& p) {
        if (p.contains("minimum")) {
            d.minimum = p["minimum"].get<double>();
        }
        if (p.contains("exclusiveMinimum")) {
            d.minimum = p["exclusiveMinimum"].get<double>();
            d.exclusiveMinimum = true;
        }
        if (p.contains("maximum")) {
            d.maximum = p["maximum"].get<double>();
        }
    };
    if (property.contains("$ref")) {
        const std::string ref = property["$ref"].get<std::string>();
        const std::string def = ref.substr(ref.rfind('/') + 1);
        d.schemaType = "$defs/" + def;
        static const std::map<std::string, FieldType> types{
            {"point", FieldType::Point},           {"colour", FieldType::Colour},
            {"scalar", FieldType::Scalar},         {"range", FieldType::Range},
            {"floatCurve", FieldType::FloatCurve}, {"colourCurve", FieldType::ColourCurve},
            {"channel", FieldType::Channel},       {"interpolation", FieldType::Choice},
        };
        static const std::map<std::string, NodeKind> children{{"shape", NodeKind::Shape},
                                                              {"particle", NodeKind::Particle},
                                                              {"render", NodeKind::Render},
                                                              {"animation", NodeKind::Animation},
                                                              {"cost", NodeKind::Cost}};
        static const std::map<std::string, std::string> references{{"texture", "texture"},
                                                                   {"emitter", "emitter"},
                                                                   {"effect", "effect"},
                                                                   {"followEmitter", "emitter"},
                                                                   {"param", "parameter"}};
        if (def == "id") {
            const auto r = references.find(key);
            d.type = r == references.end() ? FieldType::Id : FieldType::Reference;
            d.referenceTo = r == references.end() ? std::string() : r->second;
        } else if (const auto t = types.find(def); t != types.end()) {
            d.type = t->second;
        } else if (const auto c = children.find(def); c != children.end()) {
            d.type = FieldType::Object;
            d.child = c->second;
        } else {
            d.type = FieldType::String;
        }
        if (def == "interpolation") {
            for (const Json& v : schemaDocument()["$defs"]["interpolation"]["enum"]) {
                d.choices.push_back(v.get<std::string>());
            }
        }
    } else if (property.contains("const")) {
        d.type = FieldType::String;
        d.schemaType = "const";
        d.choices.push_back(property["const"].get<std::string>());
    } else if (property.contains("enum")) {
        d.type = FieldType::Choice;
        d.schemaType = "enum";
        for (const Json& v : property["enum"]) {
            d.choices.push_back(v.get<std::string>());
        }
    } else {
        const std::string type = valueOr(property, "type", std::string("string"));
        d.schemaType = type;
        d.type = type == "number"    ? FieldType::Number
                 : type == "integer" ? FieldType::Integer
                 : type == "boolean" ? FieldType::Boolean
                 : type == "array"   ? FieldType::List
                                     : FieldType::String;
        numeric(property);
    }
    d.defaultValue = defaultOf(kind, key);
    d.unit = unitOf(kind, key);
    d.policy = policyOf(kind, key);
    return d;
}

/// The members that are nodes of the outline rather than fields of their parent.
bool isNodeMember(NodeKind kind, std::string_view key) {
    if (kind == NodeKind::Effect) {
        return key == "parameters" || key == "textures" || key == "emitters" || key == "lights" ||
               key == "medium";
    }
    return kind == NodeKind::Emitter && key == "events";
}

const std::map<NodeKind, std::vector<FieldDescriptor>>& allFields() {
    static const std::map<NodeKind, std::vector<FieldDescriptor>> fields = [] {
        std::map<NodeKind, std::vector<FieldDescriptor>> out;
        for (int k = 0; k <= int(NodeKind::Cost); ++k) {
            const NodeKind kind = NodeKind(k);
            std::vector<FieldDescriptor>& list = out[kind];
            const Json* object = schemaObject(kind);
            if (!object || !object->contains("properties")) {
                continue;
            }
            for (const auto& [key, property] : (*object)["properties"].items()) {
                if (!isNodeMember(kind, key)) {
                    list.push_back(describeField(kind, key, property, *object));
                }
            }
        }
        return out;
    }();
    return fields;
}

const Json* member(const Json& object, const char* key) {
    if (!object.is_object()) {
        return nullptr;
    }
    const auto found = object.find(key);
    return found == object.end() ? nullptr : &*found;
}

std::string text(const Json& object, const char* key, std::string fallback = {}) {
    const Json* m = member(object, key);
    return m && m->is_string() ? m->get<std::string>() : fallback;
}

const char* arrayKey(ItemKind kind) {
    switch (kind) {
    case ItemKind::Parameter:
        return "parameters";
    case ItemKind::Texture:
        return "textures";
    case ItemKind::Emitter:
        return "emitters";
    case ItemKind::Light:
        return "lights";
    }
    return "emitters";
}

const char* idKey(ItemKind kind) {
    return kind == ItemKind::Parameter ? "name" : "id";
}

const char* itemName(ItemKind kind) {
    switch (kind) {
    case ItemKind::Parameter:
        return "parameter";
    case ItemKind::Texture:
        return "texture";
    case ItemKind::Emitter:
        return "emitter";
    case ItemKind::Light:
        return "light";
    }
    return "item";
}

/// @return The index of the item with this id in its array, or nothing.
std::optional<std::size_t> itemIndex(const Json& effect, ItemKind kind, std::string_view id) {
    const Json* list = member(effect, arrayKey(kind));
    if (!list || !list->is_array()) {
        return std::nullopt;
    }
    for (std::size_t k = 0; k < list->size(); ++k) {
        if (text((*list)[k], idKey(kind)) == id) {
            return k;
        }
    }
    return std::nullopt;
}

bool validId(std::string_view id) {
    if (id.empty() || id.size() > 64 || !((id[0] >= 'a' && id[0] <= 'z') || (id[0] >= '0' && id[0] <= '9'))) {
        return false;
    }
    return std::all_of(id.begin(), id.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.';
    });
}

std::string uniqueIn(const std::set<std::string>& taken, const std::string& base) {
    std::string candidate = base;
    for (int n = 2; taken.contains(candidate); ++n) {
        candidate = base + "-" + std::to_string(n);
    }
    return candidate;
}

std::set<std::string> idsOf(const Json& effect, ItemKind kind) {
    std::set<std::string> ids;
    if (const Json* list = member(effect, arrayKey(kind)); list && list->is_array()) {
        for (const Json& item : *list) {
            ids.insert(text(item, idKey(kind)));
        }
    }
    return ids;
}

bool isBinding(const Json& value) {
    if (!value.is_object() || !value.contains("param") || !value["param"].is_string()) {
        return false;
    }
    for (const auto& [key, v] : value.items()) {
        if (key != "param" && key != "scale" && key != "offset") {
            return false;
        }
    }
    return true;
}

void findBindings(const Json& value, const std::string& pointer, std::string_view parameter,
                  std::vector<std::pair<std::string, const Json*>>& out) {
    if (isBinding(value)) {
        if (value["param"] == parameter) {
            out.emplace_back(pointer, &value);
        }
        return;
    }
    if (value.is_object()) {
        for (const auto& [key, child] : value.items()) {
            if (pointer.empty() && key == "parameters") {
                continue; // the parameters themselves bind nothing
            }
            findBindings(child, pointerAppend(pointer, key), parameter, out);
        }
    } else if (value.is_array()) {
        for (std::size_t k = 0; k < value.size(); ++k) {
            findBindings(value[k], pointerAppend(pointer, k), parameter, out);
        }
    }
}

ModelEdit failed(std::string why) {
    ModelEdit edit;
    edit.error = std::move(why);
    return edit;
}

ModelEdit finished(const JsonEditor& editor, std::string description, std::string target) {
    if (!editor.ok()) {
        return failed(editor.error());
    }
    ModelEdit edit;
    edit.ok = true;
    edit.text = editor.text();
    edit.description = std::move(description);
    edit.target = std::move(target);
    return edit;
}
} // namespace

const char* nodeKindName(NodeKind kind) {
    static constexpr std::array<const char*, 18> names{
        "effect",  "parameters", "parameter", "textures", "texture",      "emitters",
        "emitter", "shape",      "particle",  "render",   "animation",    "events",
        "event",   "lights",     "light",     "medium",   "medium event", "cost"};
    return names[std::size_t(kind)];
}

const char* fieldTypeName(FieldType type) {
    static constexpr std::array<const char*, 16> names{
        "number", "integer", "boolean", "string",      "choice",       "id",      "reference", "point",
        "colour", "scalar",  "range",   "float curve", "colour curve", "channel", "object",    "list"};
    return names[std::size_t(type)];
}

const char* policyName(ApplyPolicy policy) {
    static constexpr std::array<const char*, 6> names{"live",       "new instances", "next births",
                                                      "next frame", "new layout",    "no effect"};
    return names[std::size_t(policy)];
}

const char* policyExplanation(ApplyPolicy policy) {
    switch (policy) {
    case ApplyPolicy::Live:
        return "Applies at once to the playing instance, eased per the parameter's interpolation over its "
               "easeSeconds.";
    case ApplyPolicy::NewInstances:
        return "Instances created from now on start with it; the playing ones keep their current value.";
    case ApplyPolicy::NextBirths:
        return "Applies to particles born from now on; use Replay to Current Time to see it on the living "
               "ones.";
    case ApplyPolicy::NextFrame:
        return "Applies from the next frame: the playing instance switches to the new definition (same "
               "layout).";
    case ApplyPolicy::NewLayout:
        return "Changes the effect's layout: playing instances restart in the preview "
               "(SystemSettings::restartChangedLayouts); in the game they would finish with the old version.";
    case ApplyPolicy::NoEffect:
        return "Changes nothing that plays (a note for people and tools).";
    }
    return "";
}

const char* valueSourceName(ValueSource source) {
    static constexpr std::array<const char*, 4> names{"schema default", "definition", "instance override",
                                                      "preview override"};
    return names[std::size_t(source)];
}

const std::vector<FieldDescriptor>& fieldsOf(NodeKind kind) {
    return allFields().at(kind);
}

const FieldDescriptor* fieldOf(NodeKind kind, std::string_view key) {
    for (const FieldDescriptor& f : fieldsOf(kind)) {
        if (f.key == key) {
            return &f;
        }
    }
    return nullptr;
}

std::optional<std::pair<NodeKind, std::string>> fieldAt(std::string_view pointer) {
    const std::vector<std::string> t = pointerTokens(pointer);
    if (t.empty()) {
        return std::nullopt;
    }
    NodeKind kind = NodeKind::Effect;
    std::size_t k = 0;
    if (t[0] == "parameters" || t[0] == "textures" || t[0] == "emitters" || t[0] == "lights" ||
        t[0] == "medium") {
        if (t.size() < 3) {
            return std::nullopt;
        }
        kind = t[0] == "parameters" ? NodeKind::Parameter
               : t[0] == "textures" ? NodeKind::Texture
               : t[0] == "emitters" ? NodeKind::Emitter
               : t[0] == "lights"   ? NodeKind::Light
                                    : NodeKind::MediumEvent;
        k = 2;
        if (kind == NodeKind::Emitter) {
            if (t[k] == "events") {
                if (t.size() < k + 3) {
                    return std::nullopt;
                }
                kind = NodeKind::Event;
                k += 2;
            } else if ((t[k] == "shape" || t[k] == "particle" || t[k] == "render") && t.size() > k + 1) {
                kind = t[k] == "shape"      ? NodeKind::Shape
                       : t[k] == "particle" ? NodeKind::Particle
                                            : NodeKind::Render;
                ++k;
                if (kind == NodeKind::Render && t[k] == "animation" && t.size() > k + 1) {
                    kind = NodeKind::Animation;
                    ++k;
                }
            }
        }
    } else if (t[0] == "cost" && t.size() > 1) {
        kind = NodeKind::Cost;
        k = 1;
    }
    if (!fieldOf(kind, t[k])) {
        return std::nullopt;
    }
    return std::make_pair(kind, t[k]);
}

std::vector<OutlineNode> outline(const Json& effect) {
    std::vector<OutlineNode> nodes;
    const auto add = [&](NodeKind kind, std::string pointer, std::string label, int parent, bool present) {
        OutlineNode n;
        n.kind = kind;
        n.identity = stablePathOf(effect, pointer);
        n.pointer = std::move(pointer);
        n.label = std::move(label);
        n.parent = parent;
        n.depth = parent < 0 ? 0 : nodes[std::size_t(parent)].depth + 1;
        n.present = present;
        nodes.push_back(std::move(n));
        return int(nodes.size() - 1);
    };
    const int root = add(NodeKind::Effect, "", text(effect, "name", text(effect, "id", "effect")), -1, true);
    const auto group = [&](NodeKind kind, const char* key, const char* label) {
        const Json* list = member(effect, key);
        return std::make_pair(add(kind, std::string("/") + key, label, root, list != nullptr),
                              list && list->is_array() ? list : nullptr);
    };
    if (auto [g, list] = group(NodeKind::Parameters, "parameters", "Parameters"); list) {
        for (std::size_t k = 0; k < list->size(); ++k) {
            add(NodeKind::Parameter, pointerAppend("/parameters", k), text((*list)[k], "name", "parameter"),
                g, true);
        }
    }
    if (auto [g, list] = group(NodeKind::Textures, "textures", "Textures"); list) {
        for (std::size_t k = 0; k < list->size(); ++k) {
            add(NodeKind::Texture, pointerAppend("/textures", k), text((*list)[k], "id", "texture"), g, true);
        }
    }
    if (auto [g, list] = group(NodeKind::Emitters, "emitters", "Emitters"); list) {
        for (std::size_t k = 0; k < list->size(); ++k) {
            const Json& emitter = (*list)[k];
            const std::string at = pointerAppend("/emitters", k);
            const int e = add(NodeKind::Emitter, at, text(emitter, "id", "emitter"), g, true);
            add(NodeKind::Shape, at + "/shape", "Shape", e, member(emitter, "shape") != nullptr);
            add(NodeKind::Particle, at + "/particle", "Particle", e, member(emitter, "particle") != nullptr);
            const Json* render = member(emitter, "render");
            const int r = add(NodeKind::Render, at + "/render", "Render", e, render != nullptr);
            add(NodeKind::Animation, at + "/render/animation", "Animation", r,
                render && member(*render, "animation") != nullptr);
            const Json* events = member(emitter, "events");
            const int ev = add(NodeKind::Events, at + "/events", "Events", e, events != nullptr);
            if (events && events->is_array()) {
                for (std::size_t v = 0; v < events->size(); ++v) {
                    const Json& event = (*events)[v];
                    const std::string target = member(event, "effect") ? "effect " + text(event, "effect")
                                                                       : text(event, "emitter", "?");
                    add(NodeKind::Event, pointerAppend(at + "/events", v),
                        text(event, "on", "death") + " -> " + target, ev, true);
                }
            }
        }
    }
    if (auto [g, list] = group(NodeKind::Lights, "lights", "Lights"); list) {
        for (std::size_t k = 0; k < list->size(); ++k) {
            add(NodeKind::Light, pointerAppend("/lights", k), text((*list)[k], "id", "light"), g, true);
        }
    }
    if (auto [g, list] = group(NodeKind::Medium, "medium", "Medium"); list) {
        for (std::size_t k = 0; k < list->size(); ++k) {
            add(NodeKind::MediumEvent, pointerAppend("/medium", k), text((*list)[k], "kind", "puff"), g,
                true);
        }
    }
    add(NodeKind::Cost, "/cost", "Cost", root, member(effect, "cost") != nullptr);
    return nodes;
}

std::vector<ArtistParameter> artistParameters(const Json& effect) {
    std::vector<ArtistParameter> out;
    const Json* list = member(effect, "parameters");
    if (!list || !list->is_array()) {
        return out;
    }
    const aether::Parameter defaults{};
    for (std::size_t k = 0; k < list->size(); ++k) {
        const Json& p = (*list)[k];
        ArtistParameter a;
        a.name = text(p, "name");
        a.unit = text(p, "unit");
        a.minimum = valueOr(p, "min", defaults.minimum);
        a.maximum = valueOr(p, "max", defaults.maximum);
        a.defaultValue = valueOr(p, "default", a.minimum);
        a.interpolation = text(p, "interpolation", interpolationNames[std::size_t(defaults.interpolation)]);
        a.easeSeconds = valueOr(p, "easeSeconds", defaults.easeSeconds);
        a.tunable = valueOr(p, "tunable", defaults.tunable);
        a.pointer = pointerAppend("/parameters", k);
        std::vector<std::pair<std::string, const Json*>> found;
        findBindings(effect, "", a.name, found);
        for (const auto& [pointer, binding] : found) {
            ParameterBinding b;
            b.pointer = pointer;
            b.stablePath = stablePathOf(effect, pointer);
            b.scale = valueOr(*binding, "scale", 1.0);
            b.offset = valueOr(*binding, "offset", 0.0);
            a.bindings.push_back(std::move(b));
        }
        out.push_back(std::move(a));
    }
    return out;
}

ValueChain fieldValueChain(const Json& effect, std::string_view pointer) {
    ValueChain chain;
    if (const auto field = fieldAt(pointer)) {
        if (const FieldDescriptor* d = fieldOf(field->first, field->second)) {
            chain.schemaDefault = d->defaultValue.value;
        }
    }
    try {
        chain.definition = effect.at(Json::json_pointer(std::string(pointer)));
    } catch (const Json::exception&) {
    }
    if (chain.definition) {
        chain.source = ValueSource::Definition;
        chain.value = chain.definition;
        chain.afterReset = ValueSource::SchemaDefault;
        chain.resetValue = chain.schemaDefault;
        chain.resetText =
            "Reset removes the value from the definition: " +
            (chain.schemaDefault ? "the default " + compactJson(*chain.schemaDefault) + " applies"
                                 : std::string("the loader's derived default applies"));
    } else {
        chain.source = ValueSource::SchemaDefault;
        chain.value = chain.schemaDefault;
        chain.afterReset = ValueSource::SchemaDefault;
        chain.resetValue = chain.schemaDefault;
        chain.resetText = "Already the default: Reset changes nothing.";
    }
    return chain;
}

ValueChain parameterValueChain(const Json& effect, std::string_view parameter, std::optional<double> instance,
                               std::optional<double> preview) {
    ValueChain chain;
    const aether::Parameter defaults{};
    if (const std::optional<std::size_t> k = itemIndex(effect, ItemKind::Parameter, parameter)) {
        const Json& p = effect["parameters"][*k];
        // `default` is required: it is the bottom layer. Only a file that leaves it out (an error) falls back
        // to the loader's value, the minimum.
        if (const Json* d = member(p, "default")) {
            chain.definition = *d;
        } else {
            chain.schemaDefault = valueOr(p, "min", defaults.minimum);
        }
    }
    if (instance) {
        chain.instance = *instance;
    }
    if (preview) {
        chain.preview = *preview;
    }
    struct Layer {
        ValueSource source;
        const std::optional<Json>* value;
    };
    const Layer layers[] = {{ValueSource::PreviewOverride, &chain.preview},
                            {ValueSource::InstanceOverride, &chain.instance},
                            {ValueSource::Definition, &chain.definition},
                            {ValueSource::SchemaDefault, &chain.schemaDefault}};
    std::size_t top = 0;
    while (top < 4 && !layers[top].value->has_value()) {
        ++top;
    }
    if (top == 4) {
        chain.resetText = "The effect has no parameter of this name.";
        return chain;
    }
    chain.source = layers[top].source;
    chain.value = *layers[top].value;
    std::size_t next = top + 1;
    while (next < 4 && !layers[next].value->has_value()) {
        ++next;
    }
    if (chain.source == ValueSource::SchemaDefault || next == 4) {
        chain.afterReset = chain.source;
        chain.resetValue = chain.value;
        chain.resetText = "Already the default: Reset changes nothing.";
        return chain;
    }
    chain.afterReset = layers[next].source;
    chain.resetValue = *layers[next].value;
    const char* what = chain.source == ValueSource::PreviewOverride    ? "the preview override"
                       : chain.source == ValueSource::InstanceOverride ? "the instance override"
                                                                       : "the definition's default";
    chain.resetText = std::string("Reset removes ") + what + ": back to " +
                      valueSourceName(chain.afterReset) + " " + compactJson(*chain.resetValue) + ".";
    return chain;
}

std::vector<Reference> referencesTo(const Json& effect, ItemKind kind, std::string_view id) {
    std::vector<Reference> refs;
    const auto add = [&](std::string pointer, std::string description) {
        Reference r;
        r.stablePath = stablePathOf(effect, pointer);
        r.pointer = std::move(pointer);
        r.description = std::move(description);
        refs.push_back(std::move(r));
    };
    const Json* emitters = member(effect, "emitters");
    const auto eachEmitter = [&](auto&& visit) {
        if (emitters && emitters->is_array()) {
            for (std::size_t e = 0; e < emitters->size(); ++e) {
                visit(e, (*emitters)[e]);
            }
        }
    };
    switch (kind) {
    case ItemKind::Emitter:
        eachEmitter([&](std::size_t e, const Json& emitter) {
            const Json* events = member(emitter, "events");
            if (!events || !events->is_array()) {
                return;
            }
            for (std::size_t v = 0; v < events->size(); ++v) {
                if (text((*events)[v], "emitter") == id) {
                    add("/emitters/" + std::to_string(e) + "/events/" + std::to_string(v) + "/emitter",
                        "event " + text((*events)[v], "on", "death") + " of " + text(emitter, "id"));
                }
            }
        });
        for (const char* list : {"lights", "medium"}) {
            const Json* items = member(effect, list);
            if (!items || !items->is_array()) {
                continue;
            }
            for (std::size_t k = 0; k < items->size(); ++k) {
                if (text((*items)[k], "followEmitter") == id) {
                    const std::string who = std::string(list) == "lights"
                                                ? "light " + text((*items)[k], "id")
                                                : "medium " + text((*items)[k], "kind", "puff");
                    add(std::string("/") + list + "/" + std::to_string(k) + "/followEmitter",
                        who + " follows it");
                }
            }
        }
        break;
    case ItemKind::Texture:
        eachEmitter([&](std::size_t e, const Json& emitter) {
            const Json* render = member(emitter, "render");
            if (render && text(*render, "texture") == id) {
                add("/emitters/" + std::to_string(e) + "/render/texture", "render of " + text(emitter, "id"));
            }
        });
        break;
    case ItemKind::Parameter: {
        std::vector<std::pair<std::string, const Json*>> found;
        findBindings(effect, "", id, found);
        for (const auto& [pointer, binding] : found) {
            add(pointer + "/param", "binding of " + stablePathOf(effect, pointer));
        }
        break;
    }
    case ItemKind::Light:
        break; // nothing in the format refers to a light
    }
    return refs;
}

ModelEdit addEmitter(const JsonText& effect, std::string id) {
    const std::set<std::string> taken = idsOf(effect.value(), ItemKind::Emitter);
    if (!id.empty() && (!validId(id) || taken.contains(id))) {
        return failed("\"" + id + "\" is not a free emitter id");
    }
    const std::string newId = id.empty() ? uniqueIn(taken, "emitter") : id;
    Json emitter = Json::object();
    emitter["id"] = newId;
    emitter["rate"] = 10;
    JsonEditor editor(effect);
    editor.append("/emitters", emitter);
    return finished(editor, "Add emitter " + newId, "emitters[" + newId + "]");
}

ModelEdit addEffectLight(const JsonText& effect) {
    const std::string id = uniqueIn(idsOf(effect.value(), ItemKind::Light), "flash");
    // Match Furnace Burst at its default power, even in effects without a power parameter.
    const Json light{{"id", id},
                     {"shape", "disc"},
                     {"radius", .35},
                     {"colour", {1, .62, .3}},
                     {"intensity", 60},
                     {"duration", .6},
                     {"overTime", {{0, 1}, {.3, .6}, {1, 0}}},
                     {"alsoIn3D", true}};
    JsonEditor editor(effect);
    editor.append("/lights", light);
    return finished(editor, "Add light " + id, "lights[" + id + "]");
}

ModelEdit duplicateEmitter(const JsonText& effect, std::string_view id, bool withSpawnedTargets) {
    const Json& root = effect.value();
    const std::optional<std::size_t> index = itemIndex(root, ItemKind::Emitter, id);
    if (!index) {
        return failed("no emitter \"" + std::string(id) + "\"");
    }
    std::set<std::string> taken = idsOf(root, ItemKind::Emitter);
    std::vector<std::pair<std::string, std::string>> copies; // old id -> new id, in order
    const auto copyName = [&](const std::string& old) {
        const std::string fresh = uniqueIn(taken, old + "-copy");
        taken.insert(fresh);
        copies.emplace_back(old, fresh);
    };
    copyName(std::string(id));
    // The spawned-only emitters its events start belong to it: they are copied with it, breadth first.
    for (std::size_t next = 0; withSpawnedTargets && next < copies.size(); ++next) {
        const Json& emitter = root["emitters"][*itemIndex(root, ItemKind::Emitter, copies[next].first)];
        const Json* events = member(emitter, "events");
        if (!events || !events->is_array()) {
            continue;
        }
        for (const Json& event : *events) {
            const std::string target = text(event, "emitter");
            const std::optional<std::size_t> t = itemIndex(root, ItemKind::Emitter, target);
            const bool known =
                std::any_of(copies.begin(), copies.end(), [&](const auto& c) { return c.first == target; });
            if (t && !known && valueOr(root["emitters"][*t], "spawnedOnly", false)) {
                copyName(target);
            }
        }
    }
    const auto renamed = [&](const std::string& old) -> std::optional<std::string> {
        for (const auto& [from, to] : copies) {
            if (from == old) {
                return to;
            }
        }
        return std::nullopt;
    };
    JsonEditor editor(effect);
    std::string also;
    for (const auto& [from, to] : copies) {
        Json copy = root["emitters"][*itemIndex(root, ItemKind::Emitter, from)];
        copy["id"] = to;
        if (copy.contains("events") && copy["events"].is_array()) {
            for (Json& event : copy["events"]) {
                if (const auto target = renamed(text(event, "emitter"))) {
                    event["emitter"] = *target;
                }
            }
        }
        editor.append("/emitters", copy);
        if (from != id) {
            also += (also.empty() ? " with " : ", ") + from;
        }
    }
    return finished(editor, "Duplicate emitter " + std::string(id) + also,
                    "emitters[" + copies.front().second + "]");
}

ModelEdit renameItem(const JsonText& effect, ItemKind kind, std::string_view oldId, std::string_view newId) {
    const Json& root = effect.value();
    const std::optional<std::size_t> index = itemIndex(root, kind, oldId);
    if (!index) {
        return failed(std::string("no ") + itemName(kind) + " \"" + std::string(oldId) + "\"");
    }
    if (oldId == newId) {
        return failed("the new name is the old one");
    }
    if (!validId(newId)) {
        return failed("\"" + std::string(newId) +
                      "\" is not an id: lower case letters, digits, '-', '_', '.'");
    }
    if (idsOf(root, kind).contains(std::string(newId))) {
        return failed(std::string("another ") + itemName(kind) + " is called \"" + std::string(newId) + "\"");
    }
    JsonEditor editor(effect);
    editor.replace(std::string("/") + arrayKey(kind) + "/" + std::to_string(*index) + "/" + idKey(kind),
                   std::string(newId));
    for (const Reference& r : referencesTo(root, kind, oldId)) {
        editor.replace(r.pointer, std::string(newId));
    }
    return finished(editor,
                    std::string("Rename ") + itemName(kind) + " " + std::string(oldId) + " to " +
                        std::string(newId),
                    std::string(arrayKey(kind)) + "[" + std::string(newId) + "]");
}

ModelEdit deleteItem(const JsonText& effect, ItemKind kind, std::string_view id,
                     DanglingReferences dangling) {
    const Json& root = effect.value();
    const std::optional<std::size_t> index = itemIndex(root, kind, id);
    if (!index) {
        return failed(std::string("no ") + itemName(kind) + " \"" + std::string(id) + "\"");
    }
    const std::string itemPointer = std::string("/") + arrayKey(kind) + "/" + std::to_string(*index);
    std::vector<Reference> refs = referencesTo(root, kind, id);
    std::erase_if(refs, [&](const Reference& r) { return r.pointer.rfind(itemPointer + "/", 0) == 0; });
    // A render whose texture goes cannot read a channel of it any more (Aether refuses a sprite's colour
    // emission and any "map" channel without a texture): those channels become the soft dot's alpha together
    // with the delete, and are listed with the references.
    std::vector<Reference> channels;
    if (kind == ItemKind::Texture) {
        for (const Reference& r : refs) {
            const std::string render = pointerParent(r.pointer);
            const Json& rj = root.at(Json::json_pointer(render));
            const bool sprite = text(rj, "kind", "sprite") == "sprite";
            for (const char* channel : {"emission", "density", "occlusion"}) {
                const Json* c = member(rj, channel);
                if (!c || !(c->is_string() || c->is_object())) {
                    continue;
                }
                const std::string from = c->is_object() ? text(*c, "from") : c->get<std::string>();
                const bool colour = !from.empty() && from != "none" && from != "alpha";
                if (from == "map" || (sprite && colour && std::string_view(channel) == "emission")) {
                    const std::string at = render + "/" + channel + (c->is_object() ? "/from" : "");
                    channels.push_back(
                        {at, stablePathOf(root, at),
                         std::string(channel) + " reads the texture's " + from + ": becomes alpha"});
                }
            }
        }
    }
    if (!refs.empty() && dangling == DanglingReferences::Report) {
        ModelEdit edit =
            failed(std::to_string(refs.size()) + (refs.size() == 1 ? " reference" : " references") + " to " +
                   itemName(kind) + " " + std::string(id) +
                   " would be left without a target: change them together or cancel");
        edit.dangling = std::move(refs);
        edit.dangling.insert(edit.dangling.end(), channels.begin(), channels.end());
        return edit;
    }
    // Edits are applied from the end of the text towards its start, so the pointers of the original
    // document stay valid for every edit still to come.
    struct Step {
        std::string pointer;
        std::optional<Json> replacement; ///< None: remove.
    };
    std::vector<Step> steps;
    for (const Reference& r : refs) {
        if (kind == ItemKind::Emitter && r.pointer.ends_with("/emitter")) {
            steps.push_back({pointerParent(r.pointer), std::nullopt}); // the event that would start nothing
        } else if (kind == ItemKind::Parameter) {
            const std::string binding = pointerParent(r.pointer);
            const Json& b = root.at(Json::json_pointer(binding));
            const Json& p = root["parameters"][*index];
            const double value = valueOr(b, "offset", 0.0) +
                                 valueOr(b, "scale", 1.0) * valueOr(p, "default", valueOr(p, "min", 0.0));
            steps.push_back({binding, Json(value)}); // frozen at the value it has by default
        } else {
            steps.push_back({r.pointer, std::nullopt}); // followEmitter, texture
        }
    }
    for (const Reference& c : channels) {
        steps.push_back({c.pointer, Json("alpha")});
    }
    steps.push_back({itemPointer, std::nullopt});
    std::sort(steps.begin(), steps.end(), [&](const Step& a, const Step& b) {
        return effect.span(a.pointer)->value.begin > effect.span(b.pointer)->value.begin;
    });
    steps.erase(std::unique(steps.begin(), steps.end(),
                            [](const Step& a, const Step& b) { return a.pointer == b.pointer; }),
                steps.end());
    JsonEditor editor(effect);
    for (const Step& step : steps) {
        if (step.replacement) {
            editor.replace(step.pointer, *step.replacement);
        } else {
            editor.remove(step.pointer);
        }
    }
    ModelEdit edit =
        finished(editor,
                 std::string("Delete ") + itemName(kind) + " " + std::string(id) +
                     (refs.empty() ? "" : " and change " + std::to_string(refs.size()) + " references"),
                 arrayKey(kind));
    edit.dangling = std::move(refs);
    edit.dangling.insert(edit.dangling.end(), channels.begin(), channels.end());
    return edit;
}

ModelEdit promoteToDefinition(const JsonText& effect, std::string_view parameter, double value) {
    const std::optional<std::size_t> index = itemIndex(effect.value(), ItemKind::Parameter, parameter);
    if (!index) {
        return failed("no parameter \"" + std::string(parameter) + "\"");
    }
    JsonEditor editor(effect);
    editor.set("/parameters/" + std::to_string(*index) + "/default", value);
    ModelEdit edit = finished(editor,
                              "Promote " + std::string(parameter) + " = " + formatNumber(value) +
                                  " to the definition's default",
                              "parameters[" + std::string(parameter) + "]/default");
    if (edit && editor.document()) {
        edit.diff = twoWayDiff(effect.value(), editor.document()->value());
    }
    return edit;
}
} // namespace michelsonMorley
