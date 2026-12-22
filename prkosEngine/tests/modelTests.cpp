// Models (prkos/model): a glTF binary file built here in memory reads back as the mesh, joints, materials
// and images put into it; meshes that are not skinned follow the joint they hang from; a palette moves
// vertices as the renderer will; and, when given a character skin's file, it has what a skin must have.
#include "prkos/math/affine.hpp"
#include "prkos/model/gltf.hpp"
#include "prkos/model/model.hpp"

#include <nlohmann/json.hpp>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>

namespace {
using namespace prkos::model;
using prkos::math::Affine;
using prkos::math::Vec3;
using Json = nlohmann::json;

void require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}
bool near(Vec3 a, Vec3 b, double tolerance = 1e-5) {
    return prkos::math::length(a - b) < tolerance;
}

// Collects the binary chunk and the views and accessors that describe it.
struct Builder {
    std::vector<std::uint8_t> bin;
    Json views = Json::array();
    Json accessors = Json::array();

    int view(const void* data, std::size_t bytes) {
        while (bin.size() % 4 != 0) {
            bin.push_back(0);
        }
        views.push_back({{"buffer", 0}, {"byteOffset", bin.size()}, {"byteLength", bytes}});
        const auto* p = static_cast<const std::uint8_t*>(data);
        bin.insert(bin.end(), p, p + bytes);
        return static_cast<int>(views.size()) - 1;
    }
    template <typename T>
    int accessor(const std::vector<T>& values, int componentType, const char* type, int components) {
        const int v = view(values.data(), values.size() * sizeof(T));
        accessors.push_back({{"bufferView", v},
                             {"componentType", componentType},
                             {"count", values.size() / static_cast<std::size_t>(components)},
                             {"type", type}});
        return static_cast<int>(accessors.size()) - 1;
    }
    std::vector<std::uint8_t> glb(Json doc) {
        doc["asset"] = {{"version", "2.0"}};
        doc["bufferViews"] = views;
        doc["accessors"] = accessors;
        doc["buffers"] = Json::array({{{"byteLength", bin.size()}}});
        std::string json = doc.dump();
        while (json.size() % 4 != 0) {
            json.push_back(' ');
        }
        while (bin.size() % 4 != 0) {
            bin.push_back(0);
        }
        std::vector<std::uint8_t> out;
        const auto u32 = [&](std::uint32_t v) {
            for (int k = 0; k < 4; ++k) {
                out.push_back(static_cast<std::uint8_t>(v >> (8 * k)));
            }
        };
        u32(0x46546C67);
        u32(2);
        u32(static_cast<std::uint32_t>(12 + 8 + json.size() + 8 + bin.size()));
        u32(static_cast<std::uint32_t>(json.size()));
        u32(0x4E4F534A);
        out.insert(out.end(), json.begin(), json.end());
        u32(static_cast<std::uint32_t>(bin.size()));
        u32(0x004E4942);
        out.insert(out.end(), bin.begin(), bin.end());
        return out;
    }
};

// A strip of two quads along +Y bending at y = 1: the lower joint holds the bottom, the upper the top;
// a small triangle hangs rigidly from the upper joint, placed by its node; another, mirrored, from none.
std::vector<std::uint8_t> testFile() {
    Builder b;
    const std::vector<float> positions{0, 0, 0, 1, 0, 0, 0, 1, 0, 1, 1, 0, 0, 2, 0, 1, 2, 0};
    const std::vector<float> uvs{0, 1, 1, 1, 0, 0.5f, 1, 0.5f, 0, 0, 1, 0};
    const std::vector<std::uint16_t> joints{0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0,
                                            0, 1, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0};
    const std::vector<std::uint8_t> weights{255, 0,   0, 0, 255, 0, 0, 0, 128, 127, 0, 0,
                                            128, 127, 0, 0, 255, 0, 0, 0, 255, 0,   0, 0};
    const std::vector<std::uint16_t> indices{0, 1, 2, 2, 1, 3, 2, 3, 4, 4, 3, 5};
    // Inverse bind matrices, column-major: joint 0 at the origin, joint 1 at (0, 1, 0).
    const std::vector<float> inverseBind{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0,  0, 1,
                                         1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, -1, 0, 1};
    const std::vector<float> triangle{0, 0, 0, 0.2f, 0, 0, 0, 0.2f, 0};
    const int aPosition = b.accessor(positions, 5126, "VEC3", 3);
    const int aUv = b.accessor(uvs, 5126, "VEC2", 2);
    const int aJoints = b.accessor(joints, 5123, "VEC4", 4);
    const int aWeights = b.accessor(weights, 5121, "VEC4", 4);
    b.accessors.back()["normalized"] = true;
    const int aIndices = b.accessor(indices, 5123, "SCALAR", 1);
    const int aInverse = b.accessor(inverseBind, 5126, "MAT4", 16);
    const int aTriangle = b.accessor(triangle, 5126, "VEC3", 3);
    // Vertex colours for the mirrored triangle: their mean tints its (otherwise default) material.
    const std::vector<float> tint{1, 0.5f, 0.25f, 1, 1, 0.5f, 0.25f, 1, 1, 0.5f, 0.25f, 1};
    const int aTint = b.accessor(tint, 5126, "VEC4", 4);
    // A PNG's first bytes are enough for its size to be read: 64 x 32.
    const std::vector<std::uint8_t> png{0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A, 0, 0,
                                        0,    13,  'I', 'H', 'D',  'R',  0,    0,    0, 64,
                                        0,    0,   0,   32,  8,    6,    0,    0,    0};
    const int pngView = b.view(png.data(), png.size());

    Json doc;
    doc["scene"] = 0;
    doc["scenes"] = Json::array({{{"nodes", {0, 1, 5}}}});
    doc["nodes"] = Json::array({
        {{"name", "strip"}, {"mesh", 0}, {"skin", 0}, {"children", {4}}},
        {{"name", "lower"}, {"children", {2}}},
        {{"name", "upper"}, {"translation", {0, 1, 0}}, {"children", {3}}},
        {{"name", "badge"}, {"mesh", 1}, {"translation", {0.5, 0.5, 0.1}}},
        {{"name", "ignored child"}},
        {{"name", "mirror"}, {"mesh", 2}, {"scale", {-1, 1, 1}}, {"translation", {5, 0, 0}}},
    });
    doc["skins"] = Json::array({{{"joints", {1, 2}}, {"inverseBindMatrices", aInverse}}});
    // Two seconds for half a turn. Only the middle second is sampled by the test.
    const int times = b.accessor(std::vector<float>{0, 2}, 5126, "SCALAR", 1);
    const int rotations = b.accessor(std::vector<float>{0, 0, 0, 1, 0, 0, 1, 0}, 5126, "VEC4", 4);
    doc["animations"] = Json::array({
        {{"name", "turn"},
         {"samplers", Json::array({{{"input", times}, {"output", rotations}}})},
         {"channels", Json::array({{{"sampler", 0}, {"target", {{"node", 2}, {"path", "rotation"}}}}})}},
    });
    doc["meshes"] = Json::array({
        {{"name", "strip"},
         {"primitives", Json::array({{{"attributes",
                                       {{"POSITION", aPosition},
                                        {"TEXCOORD_0", aUv},
                                        {"JOINTS_0", aJoints},
                                        {"WEIGHTS_0", aWeights}}},
                                      {"indices", aIndices},
                                      {"material", 0}}})}},
        {{"name", "badge"}, {"primitives", Json::array({{{"attributes", {{"POSITION", aTriangle}}}}})}},
        {{"name", "tinted"},
         {"primitives", Json::array({{{"attributes", {{"POSITION", aTriangle}, {"COLOR_0", aTint}}}}})}},
    });
    doc["materials"] = Json::array({{{"name", "Cloth"},
                                     {"pbrMetallicRoughness",
                                      {{"baseColorFactor", {0.5, 0.25, 1, 1}},
                                       {"metallicFactor", 0.1},
                                       {"roughnessFactor", 0.7},
                                       {"baseColorTexture", {{"index", 0}}}}},
                                     {"emissiveFactor", {0.1, 0.2, 0.3}},
                                     {"alphaMode", "MASK"},
                                     {"alphaCutoff", 0.4},
                                     {"doubleSided", true}}});
    doc["textures"] = Json::array({{{"source", 0}}});
    doc["images"] =
        Json::array({{{"name", "ClothColour"}, {"bufferView", pngView}, {"mimeType", "image/png"}}});
    return b.glb(doc);
}

Vec3 position(const Model& m, std::size_t vertex) {
    return {m.vertices[vertex].position[0], m.vertices[vertex].position[1], m.vertices[vertex].position[2]};
}

} // namespace

int main(int argc, char** argv) try {
    // Affine transforms compose and invert.
    const Affine a = Affine::translation({1, 2, 3}) * Affine::rotation(prkos::math::rotZ(0.7)) *
                     Affine::scaling({2, 2, 2});
    require(near(inverse(a).point(a.point({0.3, -1, 4})), {0.3, -1, 4}, 1e-12),
            "an inverse undoes its transform");
    require(near((a * inverse(a)).point({5, 6, 7}), {5, 6, 7}, 1e-12),
            "a transform times its inverse is identity");
    require(std::abs(determinant(a) - 8) < 1e-12, "the determinant is the volume factor");

    const std::vector<std::uint8_t> file = testFile();
    const Model m = parseGlb(file, "strip");
    require(m.vertices.size() == 12 && m.triangleCount() == 6 && m.parts.size() == 3,
            "meshes, vertices and triangles are all read");
    require(m.joints.size() == 3 && m.joints[0].name == "lower" && m.joints[1].name == "upper" &&
                m.joints[2].name == "root",
            "the skin's joints come first, then root for what hangs from none");
    require(m.joints[1].parent == 0 && m.joints[0].parent == -1 && near(m.joints[1].bind.t, {0, 1, 0}),
            "joints know their parent and where they were modelled");
    require(m.findJoint("upper") == 1 && m.findJoint("elbow") == -1, "joints are found by name");
    require(m.joints[1].rotations.empty(), "loading a mesh alone skips animations");
    const auto turn = parseGlb(file, "strip", {"turn", .5, 1.5});
    const auto& upper = turn.joints[1];
    const auto aim = [&](double phase) { return prkos::math::rotate(upper.rotationAt(phase), {1, 0, 0}); };
    const double diagonal = std::sqrt(.5);
    require(near(aim(0), {diagonal, diagonal, 0}) && near(aim(.5), {0, 1, 0}) &&
                near(aim(1), {-diagonal, diagonal, 0}),
            "a range may start and end between rotation keys");
    for (const RotationRange& bad :
         {RotationRange{"missing", 0, 1}, RotationRange{"turn", 1, 1}, RotationRange{"turn", 1, 3}}) {
        bool refused = false;
        try {
            parseGlb(file, "strip", bad);
        } catch (const std::runtime_error&) {
            refused = true;
        }
        require(refused, "invalid clip or time range must be diagnosed");
    }
    require(std::abs(m.vertices[2].weights[0] - 128.0 / 255) < 1e-6 &&
                std::abs(m.vertices[2].weights[0] + m.vertices[2].weights[1] - 1) < 1e-6 &&
                m.vertices[2].joints[1] == 1,
            "weights are normalised");

    // The badge hangs from `upper`: placed by its node chain (0, 1, 0) + (0.5, 0.5, 0.1), following joint 1.
    require(near(position(m, 6), {0.5, 1.5, 0.1}) && m.vertices[6].joints[0] == 1 &&
                m.vertices[6].weights[0] == 1,
            "a mesh that is not skinned is placed by its node and follows the joint above it");
    // The mirrored one hangs from nothing: joint `root`, and its winding is turned back.
    require(near(position(m, 9), {5, 0, 0}) && near(position(m, 10), {4.8, 0, 0}) &&
                m.vertices[9].joints[0] == 2,
            "a mesh under no joint follows root");
    require(m.indices[m.parts[2].firstIndex + 1] == 11 && m.indices[m.parts[2].firstIndex + 2] == 10,
            "a mirrored placement keeps faces outward");
    const Vec3 n{m.vertices[9].normal[0], m.vertices[9].normal[1], m.vertices[9].normal[2]};
    require(near(n, {0, 0, 1}), "missing normals are computed, outward");

    // Tangents follow +U: the strip's U runs along +X.
    require(
        std::abs(m.vertices[0].tangent[0] - 1) < 1e-5 &&
            near(Vec3{m.vertices[0].normal[0], m.vertices[0].normal[1], m.vertices[0].normal[2]}, {0, 0, 1}),
        "tangents are computed from the texture coordinates");
    // V runs down the strip (+Y is v decreasing): the bitangent n x t = +Y is against +V, so the sign is -1.
    require(m.vertices[0].tangent[3] == -1, "the tangent's sign says which way V runs");

    const Material& cloth = m.materials.at(0);
    require(cloth.name == "Cloth" && cloth.baseColour[1] == 0.25f && cloth.metallic == 0.1f &&
                cloth.roughness == 0.7f && cloth.baseColourImage == 0 && cloth.normalImage == -1 &&
                cloth.emissive[2] == 0.3f && cloth.alphaMode == AlphaMode::Mask &&
                cloth.alphaCutoff == 0.4f && cloth.doubleSided,
            "materials are read");
    require(m.parts[0].material == 0 && m.parts[1].material == -1, "parts name their material");
    require(m.parts[2].material == 1 && std::abs(m.materials[1].baseColour[1] - 0.5f) < 1e-6 &&
                std::abs(m.materials[1].baseColour[2] - 0.25f) < 1e-6 &&
                m.materials[0].baseColour[1] == 0.25f,
            "vertex colours tint a copy of the material of their primitive");
    require(m.images.size() == 1 && m.images[0].width == 64 && m.images[0].height == 32 &&
                m.images[0].encoded.size() == 29,
            "images keep their bytes and size");
    require(near(m.lowest, {0, 0, 0}) && near(m.highest, {5, 2, 0.1}), "the bounds are measured");

    // Palettes: at rest nothing moves; turning the upper joint a quarter turn about Z swings the top.
    const Palette rest = restPalette(m);
    require(near(skinned(m, rest, 5), {1, 2, 0}) && near(skinned(m, rest, 6), {0.5, 1.5, 0.1}),
            "the rest palette leaves the model as modelled");
    std::vector<Affine> world{m.joints[0].bind,
                              m.joints[1].bind * Affine::rotation(prkos::math::rotZ(std::acos(-1.0) / 2)),
                              m.joints[2].bind};
    const Palette bent = paletteFor(m, world);
    require(near(skinned(m, bent, 0), {0, 0, 0}), "what the lower joint holds stays");
    require(near(skinned(m, bent, 5), {-1, 2, 0}),
            "what the upper joint holds turns about it"); // (1, 2) about (0, 1)
    require(near(skinned(m, bent, 6), {-0.5, 1.5, 0.1}),
            "what hangs from the upper joint turns with it"); // (0.5, 1.5)
    const Vec3 blended = skinned(m, bent, 3); // (1, 1): half stays at (1, 1), half turns to (0, 2)
    require(near(blended, Vec3{1, 1, 0} * (128.0 / 255) + Vec3{0, 2, 0} * (127.0 / 255)),
            "weights blend the joints");

    // What is not supported is refused with a reason.
    for (const char* broken : {"not a file", "glTF but far too short to be one"}) {
        bool refused = false;
        try {
            parseGlb({reinterpret_cast<const std::uint8_t*>(broken), std::strlen(broken)});
        } catch (const std::runtime_error&) {
            refused = true;
        }
        require(refused, "a broken file is refused");
    }

    // A character skin's file: what the engine's skins rely on.
    if (argc > 1) {
        const Model skin = loadGlb(argv[1]);
        for (const char* joint :
             {"pelvis",    "spine1", "spine2",  "spine3",  "neck",   "head",   "clavicle_R", "upperarm_R",
              "forearm_R", "hand_R", "thigh_R", "shank_R", "foot_R", "toes_R", "clavicle_L", "upperarm_L",
              "forearm_L", "hand_L", "thigh_L", "shank_L", "foot_L", "toes_L"}) {
            require(skin.findJoint(joint) >= 0, std::string("the skin has the joint ") + joint);
        }
        require(skin.joints[static_cast<std::size_t>(skin.findJoint("forearm_L"))].parent ==
                    skin.findJoint("upperarm_L"),
                "the skin's joints form the body's chains");
        require(skin.triangleCount() > 1000 && skin.triangleCount() <= 40000 && !skin.materials.empty(),
                "the skin has a mesh and materials");
        require(std::abs(skin.lowest.y) < 0.01 && skin.highest.y > 1.6 && skin.highest.y < 1.95,
                "the skin stands on the ground and is a person tall");
        const Vec3 hand = skin.joints[static_cast<std::size_t>(skin.findJoint("hand_R"))].bind.t;
        require(hand.x < -0.3 && hand.y > 0.8, "her right hand is at -X");
        for (const Vertex& v : skin.vertices) {
            require(std::abs(v.weights[0] + v.weights[1] + v.weights[2] + v.weights[3] - 1) < 1e-4,
                    "every vertex's weights add up to one");
        }
        for (const Image& image : skin.images) {
            require(image.width > 0 && image.height > 0, "every image is a PNG with a size");
        }
        std::printf("  %s: %zu vertices, %zu triangles, %zu joints, %zu materials, %zu images\n", argv[1],
                    skin.vertices.size(), skin.triangleCount(), skin.joints.size(), skin.materials.size(),
                    skin.images.size());
    }

    std::printf("engine.model.gltf: passed\n");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "engine.model.gltf FAILED: %s\n", error.what());
    return 1;
}
