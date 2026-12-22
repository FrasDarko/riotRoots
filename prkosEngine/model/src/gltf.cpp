#include "prkos/model/gltf.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <fstream>
#include <stdexcept>

namespace prkos::model {
namespace {
using Json = nlohmann::json;
using math::Affine;
using math::Vec3;

[[noreturn]] void fail(const std::string& what) {
    throw std::runtime_error("glb: " + what);
}

std::uint32_t u32(std::span<const std::uint8_t> bytes, std::size_t at) {
    if (at + 4 > bytes.size()) {
        fail("the file is cut short");
    }
    return std::uint32_t{bytes[at]} | std::uint32_t{bytes[at + 1]} << 8 | std::uint32_t{bytes[at + 2]} << 16 |
           std::uint32_t{bytes[at + 3]} << 24;
}

int componentsOf(const std::string& type) {
    if (type == "SCALAR") {
        return 1;
    }
    if (type == "VEC2") {
        return 2;
    }
    if (type == "VEC3") {
        return 3;
    }
    if (type == "VEC4") {
        return 4;
    }
    if (type == "MAT4") {
        return 16;
    }
    fail("accessor type " + type + " is not supported");
}

// Reads accessors out of the binary chunk.
class Reader {
public:
    Reader(const Json& document, std::span<const std::uint8_t> binary) : doc(document), bin(binary) {}

    // Every element of an accessor as `components` numbers; normalised integers become 0..1 or -1..1.
    std::vector<double> numbers(int accessor, int components, bool normaliseIntegers) const {
        const Json& a = doc.at("accessors").at(static_cast<std::size_t>(accessor));
        if (a.contains("sparse")) {
            fail("sparse accessors are not supported");
        }
        if (componentsOf(a.at("type").get<std::string>()) != components) {
            fail("an accessor has " + a.at("type").get<std::string>() + " where " +
                 std::to_string(components) + " components are needed");
        }
        const int type = a.at("componentType").get<int>();
        const std::size_t count = a.at("count").get<std::size_t>();
        const bool normalised = a.value("normalized", false) || normaliseIntegers;
        std::size_t size = 0;
        switch (type) {
        case 5120:
        case 5121:
            size = 1;
            break;
        case 5122:
        case 5123:
            size = 2;
            break;
        case 5125:
        case 5126:
            size = 4;
            break;
        default:
            fail("accessor component type " + std::to_string(type) + " is not supported");
        }
        std::vector<double> out(count * static_cast<std::size_t>(components));
        if (!a.contains("bufferView")) {
            return out; // all zeros, by the format's rule
        }
        const Json& view = doc.at("bufferViews").at(a.at("bufferView").get<std::size_t>());
        if (view.value("buffer", 0) != 0) {
            fail("only the file's own binary chunk is supported as a buffer");
        }
        const std::size_t element = size * static_cast<std::size_t>(components);
        const std::size_t stride = view.value("byteStride", std::size_t{0}) != 0
                                       ? view.at("byteStride").get<std::size_t>()
                                       : element;
        const std::size_t start =
            view.value("byteOffset", std::size_t{0}) + a.value("byteOffset", std::size_t{0});
        if (count != 0 && start + stride * (count - 1) + element > bin.size()) {
            fail("an accessor reaches past the end of the binary chunk");
        }
        for (std::size_t i = 0; i < count; ++i) {
            for (std::size_t c = 0; c < static_cast<std::size_t>(components); ++c) {
                const std::uint8_t* p = bin.data() + start + i * stride + c * size;
                double value = 0;
                switch (type) {
                case 5120: {
                    const auto v = static_cast<std::int8_t>(*p);
                    value = normalised ? std::max(v / 127.0, -1.0) : v;
                    break;
                }
                case 5121:
                    value = normalised ? *p / 255.0 : *p;
                    break;
                case 5122: {
                    std::int16_t v;
                    std::memcpy(&v, p, 2);
                    value = normalised ? std::max(v / 32767.0, -1.0) : v;
                    break;
                }
                case 5123: {
                    std::uint16_t v;
                    std::memcpy(&v, p, 2);
                    value = normalised ? v / 65535.0 : v;
                    break;
                }
                case 5125: {
                    std::uint32_t v;
                    std::memcpy(&v, p, 4);
                    value = v;
                    break;
                }
                default: {
                    float v;
                    std::memcpy(&v, p, 4);
                    value = v;
                }
                }
                out[i * static_cast<std::size_t>(components) + c] = value;
            }
        }
        return out;
    }

    std::span<const std::uint8_t> view(std::size_t index) const {
        const Json& v = doc.at("bufferViews").at(index);
        if (v.value("buffer", 0) != 0) {
            fail("only the file's own binary chunk is supported as a buffer");
        }
        const std::size_t start = v.value("byteOffset", std::size_t{0});
        const std::size_t length = v.at("byteLength").get<std::size_t>();
        if (start + length > bin.size()) {
            fail("a buffer view reaches past the end of the binary chunk");
        }
        return bin.subspan(start, length);
    }

private:
    const Json& doc;
    std::span<const std::uint8_t> bin;
};

Affine fromColumns(const std::vector<double>& m, std::size_t at = 0) {
    return {{m[at], m[at + 1], m[at + 2]},
            {m[at + 4], m[at + 5], m[at + 6]},
            {m[at + 8], m[at + 9], m[at + 10]},
            {m[at + 12], m[at + 13], m[at + 14]}};
}

Affine localTransform(const Json& node) {
    if (node.contains("matrix")) {
        return fromColumns(node.at("matrix").get<std::vector<double>>());
    }
    Affine out;
    if (node.contains("scale")) {
        const auto s = node.at("scale").get<std::vector<double>>();
        out = Affine::scaling({s.at(0), s.at(1), s.at(2)});
    }
    if (node.contains("rotation")) {
        const auto r = node.at("rotation").get<std::vector<double>>();
        out = Affine::rotation(math::normalized(math::Quat{r.at(0), r.at(1), r.at(2), r.at(3)})) * out;
    }
    if (node.contains("translation")) {
        const auto t = node.at("translation").get<std::vector<double>>();
        out = Affine::translation({t.at(0), t.at(1), t.at(2)}) * out;
    }
    return out;
}

void readPngSize(Image& image) {
    static constexpr std::uint8_t signature[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    const auto& b = image.encoded;
    if (b.size() < 24 || !std::equal(std::begin(signature), std::end(signature), b.begin())) {
        return;
    }
    image.width = static_cast<int>(std::uint32_t{b[16]} << 24 | std::uint32_t{b[17]} << 16 |
                                   std::uint32_t{b[18]} << 8 | b[19]);
    image.height = static_cast<int>(std::uint32_t{b[20]} << 24 | std::uint32_t{b[21]} << 16 |
                                    std::uint32_t{b[22]} << 8 | b[23]);
}

int imageOf(const Json& doc, const Json& holder, const char* key) {
    if (!holder.contains(key)) {
        return -1;
    }
    const Json& texture = doc.at("textures").at(holder.at(key).at("index").get<std::size_t>());
    return texture.contains("source") ? texture.at("source").get<int>() : -1;
}

Material readMaterial(const Json& doc, const Json& m) {
    Material out;
    out.name = m.value("name", std::string());
    if (m.contains("pbrMetallicRoughness")) {
        const Json& pbr = m.at("pbrMetallicRoughness");
        if (pbr.contains("baseColorFactor")) {
            const auto c = pbr.at("baseColorFactor").get<std::vector<float>>();
            out.baseColour = {c.at(0), c.at(1), c.at(2), c.at(3)};
        }
        out.metallic = pbr.value("metallicFactor", 1.0f);
        out.roughness = pbr.value("roughnessFactor", 1.0f);
        out.baseColourImage = imageOf(doc, pbr, "baseColorTexture");
        out.metallicRoughnessImage = imageOf(doc, pbr, "metallicRoughnessTexture");
    }
    out.normalImage = imageOf(doc, m, "normalTexture");
    if (m.contains("normalTexture")) {
        out.normalScale = m.at("normalTexture").value("scale", 1.0f);
    }
    out.occlusionImage = imageOf(doc, m, "occlusionTexture");
    if (m.contains("occlusionTexture")) {
        out.occlusionStrength = m.at("occlusionTexture").value("strength", 1.0f);
    }
    out.emissiveImage = imageOf(doc, m, "emissiveTexture");
    if (m.contains("emissiveFactor")) {
        const auto e = m.at("emissiveFactor").get<std::vector<float>>();
        out.emissive = {e.at(0), e.at(1), e.at(2)};
    }
    const std::string alpha = m.value("alphaMode", std::string("OPAQUE"));
    out.alphaMode = alpha == "MASK"    ? AlphaMode::Mask
                    : alpha == "BLEND" ? AlphaMode::Blend
                                       : AlphaMode::Opaque;
    out.alphaCutoff = m.value("alphaCutoff", 0.5f);
    out.doubleSided = m.value("doubleSided", false);
    return out;
}

// A rig can drive an authored turn by sampling a range of its keys in either direction.
// Keep the keys on both sides of the interval so its ends need not coincide with keyframes.
void readRotations(const Json& doc, const Reader& reader, const std::vector<int>& jointOfNode,
                   const RotationRange& clip, Model& model) {
    const double duration = clip.toSeconds - clip.fromSeconds;
    if (!(clip.fromSeconds >= 0 && duration > 0 && std::isfinite(duration))) {
        fail("invalid time range for animation " + clip.name);
    }
    const auto& animations = doc.at("animations");
    const auto animation = std::find_if(animations.begin(), animations.end(),
                                        [&](const Json& a) { return a.value("name", "") == clip.name; });
    if (animation == animations.end()) {
        fail("no animation named " + clip.name);
    }
    double last = -1;
    for (const auto& channel : animation->at("channels")) {
        const auto& target = channel.at("target");
        if (target.at("path") != "rotation" || !target.contains("node")) {
            continue;
        }
        const auto node = target.at("node").get<std::size_t>();
        if (node >= jointOfNode.size()) {
            fail("rotation in " + clip.name + " names a missing node");
        }
        if (jointOfNode[node] < 0) {
            continue;
        }
        auto& joint = model.joints[static_cast<std::size_t>(jointOfNode[node])];
        const auto& sampler = animation->at("samplers").at(channel.at("sampler").get<std::size_t>());
        if (!joint.rotations.empty() || sampler.value("interpolation", "LINEAR") != "LINEAR") {
            fail("expected one LINEAR rotation track for " + joint.name);
        }
        const auto times = reader.numbers(sampler.at("input").get<int>(), 1, false);
        const auto keys = reader.numbers(sampler.at("output").get<int>(), 4, true);
        if (times.empty() || keys.size() != times.size() * 4) {
            fail("rotation key count mismatch for " + joint.name);
        }
        // glTF keys replace the node's local rotation. The skin already contains the bind
        // orientation, so apply only the difference to the joint in its own axes.
        const auto rest = doc.at("nodes").at(node).value("rotation", std::array<double, 4>{0, 0, 0, 1});
        const auto undo = math::conjugate(math::normalized(math::Quat{rest[0], rest[1], rest[2], rest[3]}));
        joint.rotations.reserve(times.size());
        double previous = -1;
        for (std::size_t k = 0; k < times.size(); ++k) {
            const auto t = times[k];
            const auto i = 4 * k;
            const math::Quat q{keys[i], keys[i + 1], keys[i + 2], keys[i + 3]};
            const double lengthSquared = q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w;
            if (!std::isfinite(t) || t < 0 || t <= previous || !std::isfinite(lengthSquared) ||
                lengthSquared < 1e-12) {
                fail("invalid rotation key for " + joint.name);
            }
            joint.rotations.push_back({(t - clip.fromSeconds) / duration, undo * math::normalized(q)});
            previous = t;
        }
        last = std::max(last, times.back());
    }
    if (last + 1e-6 < clip.toSeconds) {
        fail("joint rotations do not cover the requested range of " + clip.name);
    }
}

Model build(const Json& doc, std::span<const std::uint8_t> bin, std::string name, const RotationRange& clip) {
    if (doc.contains("extensionsRequired") && !doc.at("extensionsRequired").empty()) {
        fail("the file requires the extension " + doc.at("extensionsRequired").at(0).get<std::string>());
    }
    const Reader reader(doc, bin);
    Model model;
    model.name = std::move(name);

    // Images and materials.
    if (doc.contains("images")) {
        for (const Json& i : doc.at("images")) {
            if (!i.contains("bufferView")) {
                fail("images outside the file are not supported");
            }
            Image image;
            image.name = i.value("name", std::string());
            const auto bytes = reader.view(i.at("bufferView").get<std::size_t>());
            image.encoded.assign(bytes.begin(), bytes.end());
            readPngSize(image);
            model.images.push_back(std::move(image));
        }
    }
    if (doc.contains("materials")) {
        for (const Json& m : doc.at("materials")) {
            model.materials.push_back(readMaterial(doc, m));
        }
    }

    // Where every node is: parents, then world transforms from the scene's roots down.
    const Json empty = Json::array();
    const Json& nodes = doc.contains("nodes") ? doc.at("nodes") : empty;
    std::vector<int> parent(nodes.size(), -1);
    for (std::size_t n = 0; n < nodes.size(); ++n) {
        if (nodes[n].contains("children")) {
            for (const Json& child : nodes[n].at("children")) {
                parent.at(child.get<std::size_t>()) = static_cast<int>(n);
            }
        }
    }
    std::vector<Affine> world(nodes.size());
    std::vector<bool> placed(nodes.size(), false);
    const auto place = [&](auto&& self, std::size_t n) -> const Affine& {
        if (!placed[n]) {
            placed[n] = true; // set first: a cycle in a broken file ends here instead of recursing for ever
            const Affine local = localTransform(nodes[n]);
            world[n] = parent[n] >= 0 ? self(self, static_cast<std::size_t>(parent[n])) * local : local;
        }
        return world[n];
    };
    for (std::size_t n = 0; n < nodes.size(); ++n) {
        place(place, n);
    }

    // The skin's joints, in the skin's order.
    std::vector<int> jointOfNode(nodes.size(), -1);
    if (doc.contains("skins") && !doc.at("skins").empty()) {
        const Json& skin = doc.at("skins").at(0);
        const auto jointNodes = skin.at("joints").get<std::vector<std::size_t>>();
        if (jointNodes.size() > 255) {
            fail("more than 255 joints");
        }
        std::vector<double> inverse;
        if (skin.contains("inverseBindMatrices")) {
            inverse = reader.numbers(skin.at("inverseBindMatrices").get<int>(), 16, false);
            if (inverse.size() < jointNodes.size() * 16) {
                fail("the skin has fewer inverse bind matrices than joints");
            }
        }
        for (std::size_t j = 0; j < jointNodes.size(); ++j) {
            jointOfNode.at(jointNodes[j]) = static_cast<int>(j);
        }
        for (std::size_t j = 0; j < jointNodes.size(); ++j) {
            Joint joint;
            const std::size_t node = jointNodes[j];
            joint.name = nodes.at(node).value("name", "joint" + std::to_string(j));
            joint.inverseBind = inverse.empty() ? math::inverse(world[node]) : fromColumns(inverse, j * 16);
            joint.bind = math::inverse(joint.inverseBind);
            for (int up = parent[node]; up >= 0; up = parent[static_cast<std::size_t>(up)]) {
                if (jointOfNode[static_cast<std::size_t>(up)] >= 0) {
                    joint.parent = jointOfNode[static_cast<std::size_t>(up)];
                    break;
                }
            }
            model.joints.push_back(std::move(joint));
        }
    }
    if (!clip.name.empty()) {
        readRotations(doc, reader, jointOfNode, clip, model);
    }
    // The joint a node that is not skinned follows: the nearest joint above it, or `root`.
    int rootJoint = -1;
    const auto carrier = [&](std::size_t node) {
        for (int at = static_cast<int>(node); at >= 0; at = parent[static_cast<std::size_t>(at)]) {
            if (jointOfNode[static_cast<std::size_t>(at)] >= 0) {
                return jointOfNode[static_cast<std::size_t>(at)];
            }
        }
        if (rootJoint < 0) {
            if (model.joints.size() >= 255) {
                fail("more than 255 joints");
            }
            rootJoint = static_cast<int>(model.joints.size());
            model.joints.push_back({"root", -1, {}, {}});
        }
        return rootJoint;
    };

    // Meshes, node by node.
    std::vector<bool> needsNormal;
    std::vector<bool> needsTangent;
    for (std::size_t n = 0; n < nodes.size(); ++n) {
        const Json& node = nodes[n];
        if (!node.contains("mesh")) {
            continue;
        }
        const bool skinned = node.contains("skin");
        if (skinned && node.at("skin").get<int>() != 0) {
            fail("only one skin is supported");
        }
        const Affine placement = skinned ? Affine{} : world[n];
        const bool mirrored = math::determinant(placement) < 0;
        const int rigidJoint = skinned ? -1 : carrier(n);
        const Json& mesh = doc.at("meshes").at(node.at("mesh").get<std::size_t>());
        const std::string meshName = mesh.value("name", node.value("name", std::string()));
        for (const Json& primitive : mesh.at("primitives")) {
            if (primitive.value("mode", 4) != 4) {
                fail("mesh '" + meshName + "' is not a triangle list");
            }
            const Json& attributes = primitive.at("attributes");
            if (!attributes.contains("POSITION")) {
                fail("mesh '" + meshName + "' has no positions");
            }
            const auto positions = reader.numbers(attributes.at("POSITION").get<int>(), 3, false);
            const std::size_t count = positions.size() / 3;
            const auto optional = [&](const char* key, int components, bool normalise) {
                return attributes.contains(key)
                           ? reader.numbers(attributes.at(key).get<int>(), components, normalise)
                           : std::vector<double>();
            };
            const auto normals = optional("NORMAL", 3, false);
            const auto tangents = optional("TANGENT", 4, false);
            const auto uvs = optional("TEXCOORD_0", 2, true);
            const auto joints = skinned ? optional("JOINTS_0", 4, false) : std::vector<double>();
            auto weights = skinned ? optional("WEIGHTS_0", 4, true) : std::vector<double>();
            if (skinned && (joints.size() != count * 4 || weights.size() != count * 4)) {
                fail("skinned mesh '" + meshName + "' lacks joints or weights");
            }
            const auto base = static_cast<std::uint32_t>(model.vertices.size());
            for (std::size_t i = 0; i < count; ++i) {
                Vertex v;
                const Vec3 p =
                    placement.point({positions[i * 3], positions[i * 3 + 1], positions[i * 3 + 2]});
                v.position = {static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(p.z)};
                if (normals.size() == count * 3) {
                    // Exact for rotations and uniform scales, which is what placed meshes have.
                    const Vec3 d =
                        placement.direction({normals[i * 3], normals[i * 3 + 1], normals[i * 3 + 2]});
                    const Vec3 nrm = math::length(d) > 1e-20 ? math::normalized(d) : Vec3{0, 0, 1};
                    v.normal = {static_cast<float>(nrm.x), static_cast<float>(nrm.y),
                                static_cast<float>(nrm.z)};
                }
                if (tangents.size() == count * 4) {
                    const Vec3 d =
                        placement.direction({tangents[i * 4], tangents[i * 4 + 1], tangents[i * 4 + 2]});
                    const Vec3 t = math::length(d) > 1e-20 ? math::normalized(d) : Vec3{1, 0, 0};
                    v.tangent = {static_cast<float>(t.x), static_cast<float>(t.y), static_cast<float>(t.z),
                                 static_cast<float>(mirrored ? -tangents[i * 4 + 3] : tangents[i * 4 + 3])};
                }
                if (uvs.size() == count * 2) {
                    v.uv = {static_cast<float>(uvs[i * 2]), static_cast<float>(uvs[i * 2 + 1])};
                }
                if (skinned) {
                    double sum = 0;
                    for (std::size_t k = 0; k < 4; ++k) {
                        sum += weights[i * 4 + k];
                    }
                    for (std::size_t k = 0; k < 4; ++k) {
                        const double w = sum > 1e-12 ? weights[i * 4 + k] / sum : (k == 0 ? 1.0 : 0.0);
                        const double j = joints[i * 4 + k];
                        if (w > 0 && j >= static_cast<double>(model.joints.size())) {
                            fail("mesh '" + meshName + "' names a joint the skin does not have");
                        }
                        v.joints[k] = static_cast<std::uint8_t>(w > 0 ? j : 0);
                        v.weights[k] = static_cast<float>(w);
                    }
                } else {
                    v.joints = {static_cast<std::uint8_t>(rigidJoint), 0, 0, 0};
                }
                model.vertices.push_back(v);
                needsNormal.push_back(normals.size() != count * 3);
                needsTangent.push_back(tangents.size() != count * 4);
            }
            Part part;
            part.name = meshName;
            part.firstIndex = static_cast<std::uint32_t>(model.indices.size());
            part.material = primitive.value("material", -1);
            if (part.material >= static_cast<int>(model.materials.size())) {
                fail("mesh '" + meshName + "' names a material the file does not have");
            }
            // Vertex colours: a vertex has no colour here, so their mean multiplies the material's base
            // colour (a copy of the material, for this primitive only). A gradient flattens to its average.
            if (attributes.contains("COLOR_0")) {
                const auto colours =
                    reader.numbers(attributes.at("COLOR_0").get<int>(),
                                   componentsOf(doc.at("accessors")
                                                    .at(attributes.at("COLOR_0").get<std::size_t>())
                                                    .at("type")
                                                    .get<std::string>()),
                                   true);
                const std::size_t width = count > 0 ? colours.size() / count : 0;
                if (width >= 3) {
                    std::array<double, 4> mean{0, 0, 0, 0};
                    for (std::size_t i = 0; i < count; ++i) {
                        for (std::size_t k = 0; k < width; ++k) {
                            mean[k] += colours[i * width + k] / static_cast<double>(count);
                        }
                    }
                    mean[3] = width == 4 ? mean[3] : 1;
                    if (std::abs(mean[0] - 1) + std::abs(mean[1] - 1) + std::abs(mean[2] - 1) +
                            std::abs(mean[3] - 1) >
                        1e-3) {
                        Material tinted = part.material >= 0
                                              ? model.materials[static_cast<std::size_t>(part.material)]
                                              : Material{};
                        for (std::size_t k = 0; k < 4; ++k) {
                            tinted.baseColour[k] *= static_cast<float>(mean[k]);
                        }
                        tinted.name += " (vertex colour)";
                        model.materials.push_back(std::move(tinted));
                        part.material = static_cast<int>(model.materials.size()) - 1;
                    }
                }
            }
            if (primitive.contains("indices")) {
                for (const double index : reader.numbers(primitive.at("indices").get<int>(), 1, false)) {
                    if (index >= static_cast<double>(count)) {
                        fail("mesh '" + meshName + "' has an index past its vertices");
                    }
                    model.indices.push_back(base + static_cast<std::uint32_t>(index));
                }
            } else {
                for (std::size_t i = 0; i < count; ++i) {
                    model.indices.push_back(base + static_cast<std::uint32_t>(i));
                }
            }
            const std::size_t added = model.indices.size() - part.firstIndex;
            if (added % 3 != 0) {
                fail("mesh '" + meshName + "' has an index count that is not a multiple of three");
            }
            if (mirrored) { // a mirrored placement turns faces inside out: turn them back
                for (std::size_t i = part.firstIndex; i + 2 < model.indices.size(); i += 3) {
                    std::swap(model.indices[i + 1], model.indices[i + 2]);
                }
            }
            part.indexCount = static_cast<std::uint32_t>(added);
            model.parts.push_back(std::move(part));
        }
    }
    if (model.joints.empty()) {
        model.joints.push_back({"root", -1, {}, {}});
    }

    // Normals and tangents the file left out, without touching the ones it gave.
    if (std::find(needsNormal.begin(), needsNormal.end(), true) != needsNormal.end() ||
        std::find(needsTangent.begin(), needsTangent.end(), true) != needsTangent.end()) {
        Model computed = model;
        computed.images.clear();
        if (std::find(needsNormal.begin(), needsNormal.end(), true) != needsNormal.end()) {
            computeNormals(computed);
            for (std::size_t i = 0; i < model.vertices.size(); ++i) {
                if (needsNormal[i]) {
                    model.vertices[i].normal = computed.vertices[i].normal;
                } else {
                    computed.vertices[i].normal = model.vertices[i].normal;
                }
            }
        }
        computeTangents(computed);
        for (std::size_t i = 0; i < model.vertices.size(); ++i) {
            if (needsTangent[i]) {
                model.vertices[i].tangent = computed.vertices[i].tangent;
            }
        }
    }
    measure(model);
    return model;
}

} // namespace

Model parseGlb(std::span<const std::uint8_t> bytes, std::string name, const RotationRange& clip) {
    if (bytes.size() < 20 || u32(bytes, 0) != 0x46546C67) {
        fail("not a binary glTF file");
    }
    if (u32(bytes, 4) != 2) {
        fail("glTF version " + std::to_string(u32(bytes, 4)) + " is not supported");
    }
    const std::size_t total = std::min<std::size_t>(u32(bytes, 8), bytes.size());
    std::span<const std::uint8_t> json;
    std::span<const std::uint8_t> binary;
    for (std::size_t at = 12; at + 8 <= total;) {
        const std::size_t length = u32(bytes, at);
        const std::uint32_t type = u32(bytes, at + 4);
        if (at + 8 + length > total) {
            fail("a chunk reaches past the end of the file");
        }
        if (type == 0x4E4F534A && json.empty()) {
            json = bytes.subspan(at + 8, length);
        } else if (type == 0x004E4942 && binary.empty()) {
            binary = bytes.subspan(at + 8, length);
        }
        at += 8 + length + (4 - length % 4) % 4;
    }
    if (json.empty()) {
        fail("the file has no JSON chunk");
    }
    try {
        const Json doc = Json::parse(json.begin(), json.end());
        return build(doc, binary, std::move(name), clip);
    } catch (const Json::exception& error) {
        fail(std::string("the file's description is malformed: ") + error.what());
    }
}

Model loadGlb(const std::filesystem::path& file, const RotationRange& clip) {
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        throw std::runtime_error("glb: cannot open " + file.string());
    }
    const std::vector<char> raw((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    try {
        return parseGlb({reinterpret_cast<const std::uint8_t*>(raw.data()), raw.size()}, file.stem().string(),
                        clip);
    } catch (const std::runtime_error& error) {
        throw std::runtime_error(file.string() + ": " + error.what());
    }
}

} // namespace prkos::model
