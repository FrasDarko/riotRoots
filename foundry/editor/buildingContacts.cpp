// What the buildings leave on the rock and on themselves where they meet it (prkos/procgen/terrainContact):
// kept in step with the published level on a worker thread, and the development view of the joints.
#include "levelEditor.hpp"

#include "view/canvasDrawing.hpp"

#include <cmath>

namespace foundry {
namespace {
using prkos::PixelPoint;
using prkos::WorldPoint;
/// By prkos::terrainContact::Joint.
constexpr SDL_Color jointColours[prkos::terrainContact::jointKinds] = {
    {255, 92, 92, 255},   {255, 220, 70, 255}, {96, 210, 120, 255}, {90, 170, 255, 255},
    {200, 130, 255, 255}, {255, 150, 60, 255}, {160, 160, 160, 255}};
} // namespace

void LevelEditor::showContacts(ContactView view) {
    contactView = view;
    contactRevision.reset();
    dirtyCanvas = true;
}

void LevelEditor::updateContacts() {
    const auto& terrain = session.terrain();
    if (contactView == ContactView::Off || !terrainLayer || !terrain ||
        terrain->detail != prkos::TerrainDetail::Full || session.buildings().empty()) {
        traces.reset();
        contactRevision.reset();
        return;
    }
    if (contactRevision != session.currentRevision() || requestedTerrain != terrain.get()) {
        contactRevision = session.currentRevision();
        requestedTerrain = terrain.get();
        const auto& doc = session.document();
        contacts.request(
            {terrain, session.buildings(), session.builtGround().walks, doc.buildingStyle, doc.perspective});
    }
    auto done = contacts.take();
    if (!done) {
        return;
    }
    buildingVertices = nullptr; // to be made again with these
    traces = std::make_shared<const ContactWorker::Done>(std::move(*done));
    dirtyCanvas = true;
    const auto* contact = traces->contact.get();
    if (!contact) {
        SDL_Log("Contacts: %s; the rock and the buildings stay without traces", traces->error.c_str());
        return;
    }
    const auto& s = contact->stats;
    SDL_Log("Contacts: %.1f ms, %zu of %zu blocks made, %.1f m of joints, %zu fragments, %zu hollows, "
            "%zu heaps, %zu stones, %zu triangles, %.1f MiB of maps, %zu triangles more on the buildings",
            s.milliseconds, s.made, contact->kept.size(), s.jointM, s.fragments, s.hollows, s.heaps, s.stones,
            s.triangles, double(s.mapBytes) / (1 << 20),
            (traces->shell.size() - traces->mesh.vertices.size()) / 3);
    for (const auto& reason : contact->skipped) {
        SDL_Log("Contacts: %s", reason.c_str());
    }
    if (contactView == ContactView::Joints) {
        const auto refused = [&](prkos::terrainContact::Rejection r) { return s.rejected[size_t(r)]; };
        using enum prkos::terrainContact::Rejection;
        SDL_Log("Contacts not made: kind %zu, thin %zu, walk %zu, passage %zu, anchor %zu, unsupported %zu, "
                "overlap %zu",
                refused(Kind), refused(Thin), refused(Walk), refused(Passage), refused(Anchor),
                refused(Unsupported), refused(Overlap));
    }
}

void LevelEditor::drawContactGuides(SDL_Renderer* renderer, const prkos::Camera& camera,
                                    const prkos::Viewport& view) {
    if (contactView != ContactView::Joints || !traces || !traces->contact) {
        return;
    }
    const auto& contact = *traces->contact;
    const double rise = session.document().perspective.rise;
    // Where a point of the level at a depth is drawn.
    const auto at = [&](WorldPoint p, double depthM) {
        return camera.project({p.x, p.y + prkos::walkFrontM - rise * depthM}, view);
    };
    const auto line = [&](PixelPoint a, PixelPoint b) {
        checkSdl(SDL_RenderLine(renderer, float(a.x), float(a.y), float(b.x), float(b.y)), "Draw a joint");
    };
    SDL_BlendMode previous{};
    SDL_GetRenderDrawBlendMode(renderer, &previous);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    // Around what is guarded, at the depth of the buildings' front.
    for (const auto& g : contact.guarded) {
        color(renderer, {255, 60, 60, 150});
        const double dx = g.b.x - g.a.x, dy = g.b.y - g.a.y, l = std::hypot(dx, dy);
        if (l <= 0) {
            continue;
        }
        const WorldPoint n{-dy / l * g.marginM, dx / l * g.marginM};
        for (const double side : {-1., 1.}) {
            line(at({g.a.x + n.x * side, g.a.y + n.y * side}, 0),
                 at({g.b.x + n.x * side, g.b.y + n.y * side}, 0));
        }
    }
    // The joints by kind; the normal of every fifth piece, fading with the distance up to the reach of a
    // trace; how far the rock is broken to pieces (amber) and how far the pieces are gone (white).
    for (size_t k = 0; k < contact.pieces.size(); ++k) {
        const auto& p = contact.pieces[k];
        SDL_Color c = jointColours[size_t(p.joint)];
        const WorldPoint middle{(p.a.x + p.b.x) / 2, (p.a.y + p.b.y) / 2};
        const auto off = [&](double d) {
            return at({middle.x + p.outward.x * d, middle.y + p.outward.y * d}, p.depthM);
        };
        if (k % 5 == 0) {
            constexpr int steps = 8;
            for (int s = 0; s < steps; ++s) {
                const double d = prkos::terrainContact::reachM * s / steps;
                c.a = Uint8(170 * prkos::terrainContact::band(d, prkos::terrainContact::reachM));
                color(renderer, c);
                line(off(d), off(d + prkos::terrainContact::reachM / steps));
            }
        }
        c.a = 255;
        color(renderer, c);
        line(at(p.a, p.depthM), at(p.b, p.depthM));
        const auto beside = [&](double d, SDL_Color as) {
            if (p.breakM > 0 && d > 0) {
                color(renderer, as);
                line(at({p.a.x + p.outward.x * d, p.a.y + p.outward.y * d}, p.depthM),
                     at({p.b.x + p.outward.x * d, p.b.y + p.outward.y * d}, p.depthM));
            }
        };
        beside(p.zoneM, {255, 176, 60, 200});
        beside(p.retreatM, {255, 255, 255, 220});
    }
    SDL_SetRenderDrawBlendMode(renderer, previous);
}
} // namespace foundry
