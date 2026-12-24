#include "prkos/aether/gpuPlan.hpp"

#include "prkos/aether/transfer.hpp"

#include <algorithm>
#include <initializer_list>
#include <utility>

namespace prkos::aether {
namespace {
int groupsFor(int cells, int side) {
    return std::max(1, (cells + side - 1) / side);
}

struct Builder {
    GpuPlan plan;

    int texture(const std::string& name, GpuFormat format, GridSize size, bool history = false,
                bool borrowed = false) {
        GpuResource r;
        r.name = name;
        r.format = format;
        r.size = size;
        r.bytes = size.cells() * std::uint64_t(formatBytes(format)) * (history ? 2 : 1);
        r.history = history;
        r.borrowed = borrowed;
        plan.resources.push_back(r);
        return int(plan.resources.size()) - 1;
    }
    int buffer(const std::string& name, std::uint64_t bytes, bool history = false) {
        GpuResource r;
        r.name = name;
        r.format = GpuFormat::Buffer;
        r.bytes = bytes;
        r.history = history;
        plan.resources.push_back(r);
        return int(plan.resources.size()) - 1;
    }
    void pass(GpuPass p) {
        const int index = int(plan.passes.size());
        for (const int r : p.reads) {
            touch(r, index);
        }
        for (const int r : p.writes) {
            touch(r, index);
        }
        plan.passes.push_back(std::move(p));
    }
    void touch(int r, int index) {
        GpuResource& res = plan.resources[std::size_t(r)];
        res.firstPass = res.firstPass < 0 ? index : std::min(res.firstPass, index);
        res.lastPass = std::max(res.lastPass, index);
    }
    std::array<int, 3> over(GridSize size) const {
        return {groupsFor(size.width, groupSide), groupsFor(size.height, groupSide), 1};
    }

    /// Greedy aliasing: a transient resource takes the memory of an earlier transient one of the same
    /// format that is large enough and whose use ended before this one's began. History and borrowed
    /// resources keep their own.
    void alias() {
        std::vector<int> endOf(plan.resources.size(), -1); // last pass of everything living in a block
        for (std::size_t i = 0; i < plan.resources.size(); ++i) {
            GpuResource& r = plan.resources[i];
            if (r.history || r.borrowed || r.firstPass < 0) {
                continue;
            }
            for (std::size_t j = 0; j < i; ++j) {
                const GpuResource& o = plan.resources[j];
                // Live previews can reuse the previous light field across frames. Later colour
                // targets must not overwrite it, even when they happen to have its exact size.
                if (r.name == "light" || o.name == "light" || o.history || o.borrowed || o.aliasOf >= 0 ||
                    o.firstPass < 0 || o.format != r.format || o.bytes < r.bytes || endOf[j] >= r.firstPass) {
                    continue;
                }
                if (o.format != GpuFormat::Buffer && !(o.size == r.size)) {
                    continue; // textures share only at the same size
                }
                r.aliasOf = int(j);
                endOf[j] = r.lastPass;
                break;
            }
            if (r.aliasOf < 0) {
                endOf[i] = r.lastPass;
            }
        }
        for (const GpuResource& r : plan.resources) {
            if (r.borrowed) {
                continue;
            }
            plan.bytesWithoutAliasing += r.bytes;
            if (r.aliasOf < 0) {
                plan.bytes += r.bytes;
            }
        }
    }
};
} // namespace

int formatBytes(GpuFormat f) {
    switch (f) {
    case GpuFormat::Rgba16F:
        return 8;
    case GpuFormat::Rg16F:
        return 4;
    case GpuFormat::R16F:
        return 2;
    case GpuFormat::R8:
        return 1;
    case GpuFormat::Buffer:
        return 0;
    }
    return 0;
}

GpuPlan planGpu(const TargetPlan& plan, int gpuParticles, ShadowMethod method) {
    Builder b;
    const GridSize density = plan.density.map.size, velocity = plan.velocity.map.size;
    const GridSize transfer = plan.light.map.size, out = plan.composite.map.size;

    // The caller's masks, borrowed: Aether reads them and never frees them.
    const int lightMask = b.texture("light mask", GpuFormat::R8, {}, false, true);
    const int wallMask = b.texture("collision mask", GpuFormat::R8, {}, false, true);
    const int frontMask = b.texture("front mask", GpuFormat::R8, {}, false, true);

    const int push = b.texture("push", GpuFormat::Rg16F, velocity, true);
    // Kept: GPU particles follow the flow of the last step before this frame's velocity pass writes it.
    const int flow = b.texture("velocity", GpuFormat::Rg16F, velocity, true);
    const int dens = b.texture("density", GpuFormat::R16F, density, true);

    if (gpuParticles > 0) {
        // As particleStep.comp binds them. Position, velocity, age, lifetime, size, rotation, spin, params,
        // ordinal, seed: 48 bytes a particle. The free list (4 bytes a slot, after 16 bytes of counters)
        // and the two alive lists (4 bytes a slot each) take turns from step to step, so all are kept.
        const auto n = std::uint64_t(gpuParticles);
        const int particles = b.buffer("particles", n * 48, true);
        const int lists = b.buffer("free list and counters", n * 4 + 16, true);
        const int aliveA = b.buffer("alive list A", n * 4, true);
        const int aliveB = b.buffer("alive list B", n * 4, true);
        const int births = b.buffer("births", std::uint64_t(maxBirthBatches) * sizeof(GpuBirthBatch));
        const int params =
            b.buffer("emitter params", std::uint64_t(maxGpuEmitters) * sizeof(GpuEmitterParams));
        // Births: one workgroup per batch of the step; the dispatch uses the step's count, at most this.
        b.pass({.name = "births",
                .shader = "particleStep.comp",
                .groups = {maxBirthBatches, 1, 1},
                .reads = {births, params},
                .writes = {particles, lists, aliveB}});
        // Update: one thread a slot of the last step's alive list (A), the living appended to B.
        b.pass({.name = "particles",
                .shader = "particleStep.comp",
                .groups = {groupsFor(gpuParticles, groupLength), 1, 1},
                .reads = {flow, wallMask, params, aliveA},
                .writes = {particles, lists, aliveB}});
    }
    b.pass({.name = "velocity",
            .shader = "mediumStep.comp",
            .groups = b.over(velocity),
            .reads = {push, wallMask},
            .writes = {push, flow}});
    b.pass({.name = "density",
            .shader = "mediumStep.comp",
            .groups = b.over(density),
            .reads = {dens, flow, wallMask},
            .writes = {dens}});

    int light = -1;
    int coverage = -1;
    int instant = -1;
    if (plan.transferOn && transfer.cells() > 0) {
        const int emission = b.texture("emission", GpuFormat::Rgba16F, transfer);
        instant = b.texture("instant density", GpuFormat::R16F, transfer);
        const int occlusion = b.texture("occlusion", GpuFormat::R16F, transfer);
        const int through = b.texture("transmittance", GpuFormat::R16F, transfer);
        coverage = b.texture("coverage", GpuFormat::R8, transfer);
        light = b.texture("light", GpuFormat::Rgba16F, transfer);
        b.pass({.name = "splats",
                .shader = "splat.vert + splat.frag",
                .kind = GpuPassKind::Graphics,
                .reads = {},
                .writes = {emission, instant, occlusion}});
        b.pass({.name = "inputs",
                .shader = "transferInputs.comp",
                .groups = b.over(transfer),
                .reads = {dens, instant, occlusion, lightMask},
                .writes = {emission, through, coverage}});
        if (method == ShadowMethod::Local) {
            b.pass({.name = "local lights",
                    .shader = "localLight.comp",
                    .groups = b.over(transfer),
                    .reads = {through},
                    .writes = {light}});
        } else {
            // Both orientations share the records: the larger one sets the size.
            const TransferMemory x = transferMemory(transfer.width, transfer.height);
            const TransferMemory y = transferMemory(transfer.height, transfer.width);
            const int up = b.buffer("transfer up levels", std::max(x.upBytes, y.upBytes));
            const std::uint64_t leaves =
                std::max(std::uint64_t(x.mainLength) * 3 * std::uint64_t(x.crossLength),
                         std::uint64_t(y.mainLength) * 3 * std::uint64_t(y.crossLength));
            // The down pass alternates between two buffers: levels of length 1, 4, 16 ... in A (the leaves
            // are the largest level), 2, 8, 32 ... in B (the level of length 2 is the largest of those).
            const auto second = [](const TransferMemory& t) {
                return t.mainLength > 2 ? std::uint64_t(t.mainLength / 2) * 5 * std::uint64_t(t.crossLength)
                                        : 0;
            };
            const int downA = b.buffer("transfer down A", leaves * 28);
            const int downB = b.buffer("transfer down B", std::max(second(x), second(y)) * 28);
            for (const auto& [name, t] : {std::pair{"x", x}, std::pair{"y", y}}) {
                int levels = 0;
                for (int m = 1; m < t.mainLength; m *= 2) {
                    ++levels;
                }
                const int leafRecords = t.mainLength * 3 * t.crossLength;
                b.pass({.name = std::string("leaves ") + name,
                        .shader = "rhrcLeaves.comp",
                        .groups = {groupsFor(leafRecords, groupLength), 1, 1},
                        .reads = {emission, through},
                        .writes = {up}});
                b.pass({.name = std::string("up ") + name,
                        .shader = "rhrcUp.comp",
                        .groups = {groupsFor(int(t.largestLevel), groupLength), 1, 1},
                        .repeat = std::max(levels - 1, 0),
                        .reads = {up},
                        .writes = {up}});
                b.pass({.name = std::string("down ") + name,
                        .shader = "rhrcDown.comp",
                        .groups = {groupsFor(leafRecords, groupLength), 1, 1},
                        .repeat = levels,
                        .reads = {up, downA, downB},
                        .writes = {downA, downB}});
                b.pass({.name = std::string("resolve ") + name,
                        .shader = "rhrcResolve.comp",
                        .groups = b.over(transfer),
                        .reads = {downA},
                        .writes = {light}});
            }
        }
    }

    // The film first; then the output is built back to front on one target and its bloom share on a second
    // (composite.frag): each ordered group of soft elements drawn into `soft` and laid on, the film's halves
    // between the layers, sharp elements straight onto the output (into `sharp` first when the profile draws
    // them smaller than the output).
    const int sky = b.texture("sky availability", GpuFormat::R8, {}, false, true);
    const int sun = b.texture("parallel visibility", GpuFormat::R8, {}, false, true);
    std::vector<int> filmReads{dens, frontMask, sky, sun};
    if (light >= 0) {
        filmReads.insert(filmReads.end(), {instant, light, coverage, lightMask});
    }
    const int film = b.texture("film", GpuFormat::Rgba16F, out);
    b.pass({.name = "film",
            .shader = "aetherFullscreen.vert + fogFilm.frag",
            .kind = GpuPassKind::Graphics,
            .reads = filmReads,
            .writes = {film}});
    const int soft = b.texture("soft", GpuFormat::Rgba16F, plan.soft.map.size);
    const int softBloom = b.texture("soft bloom", GpuFormat::Rgba16F, plan.soft.map.size);
    const int composite = b.texture("composite", GpuFormat::Rgba16F, out);
    const int bloom = b.texture("bloom", GpuFormat::Rgba16F, out);
    std::vector<int> groupTargets{soft, softBloom};
    if (!(plan.sharp.map.size == out)) {
        groupTargets.push_back(b.texture("sharp", GpuFormat::Rgba16F, plan.sharp.map.size));
        groupTargets.push_back(b.texture("sharp bloom", GpuFormat::Rgba16F, plan.sharp.map.size));
    }
    std::vector<int> layerReads = groupTargets;
    layerReads.insert(layerReads.end(), {film, frontMask});
    std::vector<int> layerWrites = groupTargets;
    layerWrites.insert(layerWrites.end(), {composite, bloom});
    b.pass({.name = "layers",
            .shader = "sprite.vert + sprite.frag, aetherFullscreen.vert + composite.frag",
            .kind = GpuPassKind::Graphics,
            .reads = layerReads,
            .writes = layerWrites});
    b.alias();
    return b.plan;
}

bool gpuEligible(const EffectDefinition& effect, int emitter) {
    if (emitter < 0 || emitter >= int(effect.emitters.size())) {
        return false;
    }
    const EmitterDef& e = effect.emitters[std::size_t(emitter)];
    if (e.space != Space::World || e.render.kind != RenderKind::Sprite ||
        e.particle.collision == Collision::Stick) {
        return false;
    }
    // The CPU medium must get what particles put into it, so smoke-making particles stay on the CPU.
    if (!e.particle.densityOverLife.empty()) {
        return false;
    }
    // particleStep.comp births in the box, not on its outline.
    if (e.shape.kind == EmitterShapeKind::Box && e.shape.edgeOnly) {
        return false;
    }
    for (const EventDef& ev : e.events) {
        if (ev.on == Trigger::Death || ev.on == Trigger::Contact) {
            return false; // the CPU would have to know when each particle dies or touches
        }
    }
    for (const LightDef& l : effect.lights) {
        if (l.followEmitter == emitter) {
            return false;
        }
    }
    return true;
}
} // namespace prkos::aether
