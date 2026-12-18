// The figures of the animation prototype generated as skinned models (prkos/procgen/figures): every model is
// well formed (indices in range, weights that add up to 1, unit normals), within its budgets of triangles and
// joints, made the same twice, and stands as the skin contract says - on Y = 0, the batter as tall as her
// body with a joint for every bone, her fingers and her crest, longer legs making her taller, the bat as long
// as its attachment, the Crawler with a joint for everything its pose moves.
//
//     figures_tests batter|bat|crawler|seed
#include "prkos/procgen/figures/batter.hpp"
#include "prkos/procgen/figures/crawler.hpp"
#include "prkos/procgen/figures/seed.hpp"

#include "prkos/motion/biped/body.hpp"
#include "prkos/motion/crawler/pose.hpp"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>

namespace {
using namespace prkos;
using math::Vec3;

// The most joints the renderer's model pass takes (prkos::paint::maxModelJoints).
constexpr std::size_t maxJoints = 85;

void require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

Vec3 position(const model::Vertex& v) {
    return {v.position[0], v.position[1], v.position[2]};
}

// Indices, parts, weights, normals and joints as a renderer takes them.
void wellFormed(const model::Model& m, const std::string& what) {
    require(!m.vertices.empty() && !m.indices.empty() && m.indices.size() % 3 == 0, what + ": has triangles");
    for (const std::uint32_t i : m.indices) {
        require(i < m.vertices.size(), what + ": every index is a vertex");
    }
    std::size_t covered = 0;
    for (const model::Part& p : m.parts) {
        require(p.firstIndex + p.indexCount <= m.indices.size() && p.indexCount % 3 == 0,
                what + ": the part " + p.name + " lies in the indices");
        require(p.material >= 0 && static_cast<std::size_t>(p.material) < m.materials.size(),
                what + ": the part " + p.name + " has a material");
        covered += p.indexCount;
    }
    require(covered == m.indices.size(), what + ": the parts cover every triangle");
    for (std::size_t j = 0; j < m.joints.size(); ++j) {
        require(m.joints[j].parent < static_cast<int>(j), what + ": a joint's parent comes before it");
    }
    require(m.joints.size() <= maxJoints,
            what + ": no more joints than the renderer takes (" + std::to_string(m.joints.size()) + ")");
    for (const model::Vertex& v : m.vertices) {
        double sum = 0;
        for (std::size_t k = 0; k < 4; ++k) {
            require(v.weights[k] >= 0 && v.joints[k] < m.joints.size(), what + ": weights are of joints");
            sum += v.weights[k];
        }
        require(std::abs(sum - 1) < 1e-5, what + ": a vertex's weights add up to 1");
        const double n =
            std::sqrt(v.normal[0] * v.normal[0] + v.normal[1] * v.normal[1] + v.normal[2] * v.normal[2]);
        require(std::abs(n - 1) < 1e-4, what + ": normals are of unit length");
    }
}

bool same(const model::Model& a, const model::Model& b) {
    return a.vertices.size() == b.vertices.size() && a.indices == b.indices &&
           a.joints.size() == b.joints.size() &&
           std::memcmp(a.vertices.data(), b.vertices.data(), a.vertices.size() * sizeof(model::Vertex)) == 0;
}

// The top of the figure, crest left out.
double crown(const model::Model& m) {
    double top = -1e9;
    for (const model::Part& p : m.parts) {
        if (p.name == "mohawk") {
            continue;
        }
        for (std::uint32_t i = p.firstIndex; i < p.firstIndex + p.indexCount; ++i) {
            top = std::max(top, position(m.vertices[m.indices[i]]).y);
        }
    }
    return top;
}

void batter() {
    const biped::Body body(biped::defaultBodySpec());
    const model::Model m = figures::batterModel(body);
    wellFormed(m, "batter");
    for (int b = 0; b < body.skeleton().boneCount(); ++b) {
        require(m.findJoint(body.skeleton().bone(b).id) >= 0,
                "batter: a joint for " + body.skeleton().bone(b).id);
    }
    for (const char* finger : {"thumb", "index", "middle", "ring", "pinky"}) {
        for (int k = 1; k <= 3; ++k) {
            for (const char* side : {"_R", "_L"}) {
                const std::string name = finger + std::to_string(k) + side;
                require(m.findJoint(name) >= 0, "batter: a joint for " + name);
            }
        }
    }
    require(m.findJoint("crest1") >= 0 &&
                m.findJoint("crest" + std::to_string(body.spec().crest->spikes)) >= 0,
            "batter: a joint for each spike of the crest");
    require(std::abs(m.lowest.y) < 1e-4, "batter: her soles on Y = 0 (" + std::to_string(m.lowest.y) + ")");
    const double top = crown(m);
    require(std::abs(top * 100 - body.spec().statureCm) < 2,
            "batter: as tall as her body (" + std::to_string(top * 100) + " cm)");
    require(m.triangleCount() <= 12000,
            "batter: within 12 000 triangles (" + std::to_string(m.triangleCount()) + ")");
    require(same(m, figures::batterModel(body)), "batter: the same model twice");

    // Another body, another figure: longer shanks make her taller by as much.
    biped::BodySpec longer = biped::defaultBodySpec();
    double added = 0;
    for (rig::BoneSpec& bone : longer.skeleton.bones) {
        if (bone.name == "shank") {
            added = 0.15 * math::length(bone.to);
            bone.to = bone.to * 1.15;
        } else if (bone.name == "foot") {
            bone.at = bone.at * 1.15;
        }
    }
    const model::Model tall = figures::batterModel(biped::Body(longer));
    wellFormed(tall, "batter with longer legs");
    require(std::abs((crown(tall) - top) * 100 - added) < 1,
            "batter: longer legs make her taller by as much (" + std::to_string((crown(tall) - top) * 100) +
                " cm for " + std::to_string(added) + ")");
    std::printf("  batter: %zu triangles, %zu vertices, %zu joints, %zu parts, %.1f cm tall\n",
                m.triangleCount(), m.vertices.size(), m.joints.size(), m.parts.size(), top * 100);
}

void bat() {
    const biped::Body body(biped::defaultBodySpec());
    const model::Model m = figures::batModel(body);
    wellFormed(m, "bat");
    const auto& attachment =
        body.skeleton().attachments()[static_cast<std::size_t>(body.attachment("bat"))].spec;
    require(m.joints.size() == 1 && m.joints[0].name == "root", "bat: one joint, at its knob");
    require(std::abs(m.lowest.y) < 1e-6 && std::abs(m.highest.y * 100 - attachment.lengthCm) < 1e-3,
            "bat: along +Y from its knob, as long as the attachment");
    require(m.triangleCount() <= 2000, "bat: within 2 000 triangles");
    require(same(m, figures::batModel(body)), "bat: the same model twice");
    std::printf("  bat: %zu triangles, %.1f cm long\n", m.triangleCount(), m.highest.y * 100);
}

void seed() {
    for (const double lengthCm : {6.0, 12.0, 16.0}) {
        const model::Model m = figures::seedModel(lengthCm);
        wellFormed(m, "seed");
        require(m.joints.size() == 1 && m.joints[0].name == "root", "seed: one joint");
        // The husk is as long as asked (the stem reaches beyond it), two thirds as wide, centred.
        const double length = (m.highest.x - m.lowest.x) * 100;
        require(length >= lengthCm * 1.05 && length <= lengthCm * 1.4,
                "seed: the husk is " + std::to_string(lengthCm) + " cm long and its stem a little more (" +
                    std::to_string(length) + ")");
        require(std::abs(m.lowest.x * 100 + lengthCm / 2) < 0.05, "seed: the husk starts at -length / 2");
        require(std::abs(m.lowest.y * 100 + lengthCm * 0.33) < lengthCm * 0.01 &&
                    std::abs(m.lowest.z * 100 + lengthCm * 0.33) < lengthCm * 0.01,
                "seed: two thirds as wide as long");
        require(m.triangleCount() <= 600, "seed: within 600 triangles");
        require(same(m, figures::seedModel(lengthCm)), "seed: the same model twice");
        std::printf("  seed %.0f cm: %zu triangles\n", lengthCm, m.triangleCount());
    }
    bool refused = false;
    try {
        figures::seedModel(0);
    } catch (const std::invalid_argument&) {
        refused = true;
    }
    require(refused, "seed: a pod without length is refused");
}

void crawlerFigure() {
    const crawler::Rig rig = crawler::build({});
    const model::Model m = figures::crawlerModel(rig);
    wellFormed(m, "crawler");
    std::vector<std::string> names{"body", "heart", "lidFront", "lidRear"};
    for (const figures::Spinner& s : figures::crawlerSpinners(rig)) {
        names.push_back(s.joint);
        require(std::abs(math::length(s.axis) - 1) < 1e-12, "crawler: a spinner's axis is a unit vector");
    }
    for (std::size_t i = 0; i < crawler::legCount; ++i) {
        for (const char* part : {"hip_", "femur_", "tibia_", "foot_", "clawFore_", "clawAft_", "clawMid_"}) {
            names.push_back(part + std::string(crawler::legName(i)));
        }
    }
    for (const std::string& name : names) {
        require(m.findJoint(name) >= 0, "crawler: a joint for " + name);
    }
    require(std::abs(m.lowest.y) < 1e-6,
            "crawler: the claws' tips on Y = 0 (" + std::to_string(m.lowest.y) + ")");
    const Vec3 body = m.joints[static_cast<std::size_t>(m.findJoint("body"))].bind.t;
    require(math::length(body - Vec3{0, rig.rideHeightCm / 100, 0}) < 1e-9,
            "crawler: the body's centre over the origin");
    // The neutral stance's feet on their joints: the foot joint at its contact, as the pose puts it.
    const crawler::Pose rest = crawler::neutralPose(rig);
    for (std::size_t i = 0; i < crawler::legCount; ++i) {
        // (the world's units of 4 cm, y down, z away, in the model's axes: +x end toward +Z, up +Y)
        const Vec3 f = rest.legs[i].foot;
        const Vec3 expected = Vec3{f.z, -f.y, f.x} * (1.0 / 25) + body;
        const std::string name = "foot_" + std::string(crawler::legName(i));
        const Vec3 at = m.joints[static_cast<std::size_t>(m.findJoint(name))].bind.t;
        require(math::length(at - expected) < 1e-9 && std::abs(at.y) < 1e-9,
                "crawler: the joint " + name + " on the neutral contact, on the ground");
    }
    require(m.triangleCount() <= 10500,
            "crawler: about 10 000 triangles at most (" + std::to_string(m.triangleCount()) + ")");
    require(same(m, figures::crawlerModel(rig)), "crawler: the same model twice");

    // Another rig, another figure: a bigger machine makes a bigger model.
    const crawler::Rig big = crawler::build({.size = 1.3});
    const model::Model large = figures::crawlerModel(big);
    wellFormed(large, "bigger crawler");
    require(std::abs(large.highest.y / m.highest.y - 1.3) < 1e-6 && std::abs(large.lowest.y) < 1e-6,
            "crawler: a machine 1.3 times the size makes a model 1.3 times as tall");
    std::printf("  crawler: %zu triangles, %zu vertices, %zu joints, %zu parts, %.0f x %.0f x %.0f cm\n",
                m.triangleCount(), m.vertices.size(), m.joints.size(), m.parts.size(),
                (m.highest.z - m.lowest.z) * 100, (m.highest.y - m.lowest.y) * 100,
                (m.highest.x - m.lowest.x) * 100);
}

} // namespace

int main(int argc, char** argv) try {
    const std::string group = argc > 1 ? argv[1] : "";
    if (group == "batter") {
        batter();
    } else if (group == "bat") {
        bat();
    } else if (group == "crawler") {
        crawlerFigure();
    } else if (group == "seed") {
        seed();
    } else {
        std::fprintf(stderr, "usage: figures_tests batter|bat|crawler|seed\n");
        return 2;
    }
    std::printf("engine.figures.%s: passed\n", group.c_str());
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "engine.figures FAILED: %s\n", error.what());
    return 1;
}
