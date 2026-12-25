#include "prkos/aether/definition.hpp"

#include <algorithm>

namespace prkos::aether {
int EffectDefinition::parameterIndex(std::string_view parameterName) const {
    for (std::size_t i = 0; i < parameters.size(); i++) {
        if (parameters[i].name == parameterName) {
            return int(i);
        }
    }
    return -1;
}

int EffectDefinition::emitterIndex(std::string_view emitterId) const {
    for (std::size_t i = 0; i < emitters.size(); i++) {
        if (emitters[i].id == emitterId) {
            return int(i);
        }
    }
    return -1;
}

double EffectDefinition::ownSeconds() const {
    constexpr double forever = std::numeric_limits<double>::infinity();
    double end = 0;
    for (const EmitterDef& e : emitters) {
        if (e.spawnedOnly) {
            continue; // lives as long as what triggers it
        }
        if (e.timing.duration <= 0 || e.timing.loop) {
            return forever;
        }
        end = std::max(end, e.timing.start + e.timing.duration);
    }
    for (const LightDef& l : lights) {
        if (l.duration <= 0) {
            return forever;
        }
        end = std::max(end, l.start + l.duration);
    }
    for (const MediumEventDef& m : medium) {
        const bool lasting =
            m.kind == MediumKind::Source || m.kind == MediumKind::Wind || m.kind == MediumKind::Vortex;
        if (lasting && m.duration <= 0) {
            return forever;
        }
        // A shockwave lasts until its front reaches the radius.
        const double length = m.kind == MediumKind::Shockwave ? m.radius / std::max(m.speed, 1e-6)
                              : lasting                       ? m.duration
                                                              : 0;
        end = std::max(end, m.at + length);
    }
    return end;
}

bool sameLayout(const EffectDefinition& previous, const EffectDefinition& next) {
    if (previous.parameters.size() != next.parameters.size() ||
        previous.emitters.size() != next.emitters.size() ||
        previous.textures.size() != next.textures.size() || previous.lights.size() != next.lights.size() ||
        previous.medium.size() != next.medium.size()) {
        return false;
    }
    for (std::size_t i = 0; i < previous.parameters.size(); i++) {
        if (previous.parameters[i].name != next.parameters[i].name) {
            return false;
        }
    }
    for (std::size_t i = 0; i < previous.emitters.size(); i++) {
        const EmitterDef& a = previous.emitters[i];
        const EmitterDef& b = next.emitters[i];
        // Kinds and trail lengths decide what state a particle carries; event lists decide queues.
        if (a.id != b.id || a.render.kind != b.render.kind || a.render.hasTrail() != b.render.hasTrail() ||
            a.render.trailPoints != b.render.trailPoints || a.events.size() != b.events.size() ||
            a.space != b.space) {
            return false;
        }
    }
    for (std::size_t i = 0; i < previous.textures.size(); i++) {
        const TextureDef& a = previous.textures[i];
        const TextureDef& b = next.textures[i];
        if (a.id != b.id || a.path != b.path || a.columns != b.columns || a.rows != b.rows) {
            return false;
        }
    }
    for (std::size_t i = 0; i < previous.lights.size(); i++) {
        if (previous.lights[i].id != next.lights[i].id) {
            return false;
        }
    }
    return true;
}
} // namespace prkos::aether
