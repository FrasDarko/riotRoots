// GEO: what is built is recognised as it is, before anything grows.
#include "atlas/rhizome/tests/common.hpp"
#include <cstdio>

namespace atlas::rhizome {
namespace {
/// Places all over a patch, inside its edges.
template <class Visit> void overPatch(const rz::Shape& shape, std::uint32_t p, int across, Visit&& visit) {
    const auto& patch = shape.patches[p];
    if (patch.kind == PatchKind::Mesh) {
        const auto& mesh = shape.meshes[patch.data];
        const auto stride = std::max<std::uint32_t>(1, mesh.triangles / std::uint32_t(across * across));
        for (std::uint32_t k = 0; k < mesh.triangles; k += stride) {
            visit(k, Vec2{1. / 3, 1. / 3});
        }
        return;
    }
    Vec2 low{}, high{};
    if (patch.kind == PatchKind::Plane) {
        low = {1e30, 1e30}, high = {-1e30, -1e30};
        for (auto b = patch.border; b < patch.border + patch.borders; ++b) {
            for (const auto& end : {shape.borders[b].a, shape.borders[b].b}) {
                low = {std::min<double>(low.x, end[0]), std::min<double>(low.y, end[1])};
                high = {std::max<double>(high.x, end[0]), std::max<double>(high.y, end[1])};
            }
        }
    } else {
        const auto& sweep = shape.sweeps[patch.data];
        high = {double(sweep.steps()), double(sweep.lanes())};
    }
    for (int i = 0; i < across; ++i) {
        for (int j = 0; j < across; ++j) {
            const Vec2 uv{low.x + (high.x - low.x) * (i + .5) / across,
                          low.y + (high.y - low.y) * (j + .5) / across};
            if (contains(shape, p, uv)) {
                visit(0u, uv);
            }
        }
    }
}
bool within(const rz::Patch& patch, Vec3 at, double reach) {
    return at.x > patch.low.x - reach && at.x < patch.high.x + reach && at.y > patch.low.y - reach &&
           at.y < patch.high.y + reach && at.z > patch.low.z - reach && at.z < patch.high.z + reach;
}
void sound(Probe& t, const rz::Shape& shape) {
    t.is("nothing is wrong with the shape", shape.report.problems.empty(),
         shape.report.problems.empty() ? "" : shape.report.problems.front());
}

void covered(Probe& t) {
    auto& scene = t.scene(t.variant());
    std::uint64_t places = 0;
    for (const auto& thing : scene.things) {
        const auto& shape = scene.surfaces.shape(thing.instance);
        const auto& where = scene.surfaces.placement(thing.instance);
        sound(t, shape);
        for (std::uint32_t p = 0; p < shape.patches.size(); ++p) {
            t.breathe();
            std::uint64_t here = 0;
            overPatch(shape, p, shape.patches[p].kind == PatchKind::Plane ? 24 : 6,
                      [&](std::uint32_t cursor, Vec2 uv) {
                          const auto at = evaluate(shape, p, cursor, uv);
                          ++here;
                          t.look(where.toLevel(at.at), where.turned(at.normal));
                          if (!t.is("every place inside a patch is a surface", at.valid)) {
                              return;
                          }
                          t.near("normals have length 1", math::length(at.normal), 1, 1e-6, "");
                          const auto again = project(shape, p, at.at, at.normal);
                          t.is("and is found again", again.found);
                          t.atMost("as near as it was", again.distanceM, tolerance("formula"), "m");
                          for (std::uint32_t q = 0; q < shape.patches.size(); ++q) {
                              if (q == p || !within(shape.patches[q], at.at, .003)) {
                                  continue;
                              }
                              const auto other = project(shape, q, at.at, at.normal);
                              // Beside a border both patches are near, and long so where a cove runs into a
                              // wall; anywhere else a second one lies on the first.
                              t.is("no second layer lies on the first",
                                   !other.found || other.distanceM > .003 ||
                                       std::min(fromBorder(shape, p, at.at), fromBorder(shape, q, at.at)) <
                                           .06);
                          }
                      });
            t.is("every patch has places on it", here > 0, thing.name);
            places += here;
        }
    }
    t.metric("places looked at", double(places), "");
    if (t.variant() != "S1") {
        return;
    }
    // And the other way: what is cast is described.
    const auto cast = t.library().reference(Library::mainRoom);
    if (!cast) {
        t.unavailable("the cast of this level: only S1 has it");
        return;
    }
    const auto it = scene.find(Library::mainRoom);
    const auto& shape = scene.surfaces.shape(it);
    double all = 0, known = 0;
    std::vector<std::pair<double, Vec3>> holes;
    for (std::size_t k = 0; k < cast->triangles(); k += std::max<std::size_t>(1, cast->triangles() / 3000)) {
        const auto f = cast->triangle(k);
        const auto on = projectAny(shape, f.at, .03, f.normal);
        all += f.areaM2;
        if (on.found) {
            known += f.areaM2;
        } else {
            holes.emplace_back(f.areaM2, f.at);
        }
    }
    std::ranges::sort(holes, std::greater{}, [](const auto& hole) { return hole.first; });
    for (std::size_t k = 0; k < std::min<std::size_t>(holes.size(), 5); ++k) {
        char text[120];
        std::snprintf(text, sizeof text, "not described: %.3f m2 at %.2f %.2f %.2f", holes[k].first,
                      holes[k].second.x, holes[k].second.y, holes[k].second.z);
        t.event(text);
    }
    t.metric("of the cast that is described", 100 * known / all, "%");
    // The jambs at the back of doorways are left out and closed (prkos/rhizome/buildingShape.hpp).
    t.atLeast("share of the cast that is described", known / all, .9, "");
}

void glass(Probe& t) {
    auto& scene = t.scene("S1");
    std::shared_ptr<const Reference> cast = t.library().reference(Library::mainRoom);
    auto it = scene.find(Library::mainRoom);
    if (t.variant().starts_with("glazed")) { // the same window with panes in it
        auto again = t.library().recast(0, true);
        cast = again.reference;
        it = scene.add(std::move(again.shape), {{200, 0, 0}, 0});
    }
    if (!cast) {
        throw CannotRun("only the cast of S1 is known in every detail");
    }
    const auto& shape = scene.surfaces.shape(it);
    const auto& where = scene.surfaces.placement(it);
    sound(t, shape);
    t.atLeast("openings of the window", double(cast->openings().size()), 3, "");
    std::uint64_t places = 0;
    for (const auto& opening : cast->openings()) {
        t.breathe();
        const double middle = (opening.faceM + opening.backM) / 2;
        Vec2 low{1e30, 1e30}, high{-1e30, -1e30};
        for (const auto p : opening.ring) {
            low = {std::min(low.x, p.x), std::min(low.y, p.y)};
            high = {std::max(high.x, p.x), std::max(high.y, p.y)};
        }
        if (t.variant().ends_with("outline")) {
            for (std::size_t k = 0; k < opening.ring.size(); ++k) {
                const auto a = opening.ring[k], b = opening.ring[(k + 1) % opening.ring.size()];
                const Vec3 at{(a.x + b.x) / 2, (a.y + b.y) / 2, middle};
                t.look(where.toLevel(at));
                const auto on = projectAny(shape, at, .1);
                if (t.is("its edge is a surface", on.found)) {
                    t.atMost("off the edge of the opening", on.distanceM, tolerance("outline"), "m");
                }
                ++places;
            }
            continue;
        }
        for (double x = low.x + .05; x < high.x; x += .23) {
            for (double y = low.y + .05; y < high.y; y += .23) {
                const Vec3 at{x, y, middle};
                const double in = cast->inOpeningM(at);
                if (in < .03) {
                    continue;
                }
                ++places;
                t.look(where.toLevel(at));
                if (t.variant().ends_with("empty")) {
                    t.is("nothing can be grown on in it", !projectAny(shape, at, .02).found);
                    continue;
                }
                // Click on it, as in the game.
                Vec3 from{}, way{};
                rz::pointerRay(scene.drawn(where.toLevel(at)), scene.rise, scene.frontM, from, way);
                const auto pick = rz::pick(scene.surfaces, from, way);
                if (opening.glazed) {
                    t.is("a click on glass ends on the glass", pick.glass && !pick.hit);
                } else if (pick.hit) {
                    const auto here = scene.inLevel(pick.ref).at;
                    t.is("a click through an opening does not land in it",
                         cast->inOpeningM(where.toLocal(here)) < .005);
                }
            }
        }
    }
    t.atLeast("places looked at", double(places), 50, "");
}

void ribs(Probe& t) {
    auto& scene = t.scene("S1");
    int count = 0;
    double thinnest = 1e30, worstRound = 0;
    for (const auto& thing : scene.things) {
        const auto& shape = scene.surfaces.shape(thing.instance);
        const auto& where = scene.surfaces.placement(thing.instance);
        for (std::uint32_t p = 0; p < shape.patches.size(); ++p) {
            if (shape.patches[p].role != Role::Rib || shape.patches[p].kind != PatchKind::Sweep) {
                continue;
            }
            ++count;
            t.breathe();
            const auto& sweep = shape.sweeps[shape.patches[p].data];
            const double steps = sweep.steps(), lanes = sweep.lanes();
            t.is("the section of a rib closes", sweep.tube);
            for (double u = 0; u <= steps; u += t.variant() == "sections" ? .5 : 2) {
                const double along = std::clamp(u, .02, steps - .02);
                const auto first = evaluate(shape, p, 0, {along, 0}),
                           last = evaluate(shape, p, 0, {along, lanes});
                t.look(where.toLevel(first.at), where.turned(first.normal));
                t.is("it is a surface at its seam", first.valid && last.valid);
                t.atMost("crack along the seam", math::length(first.at - last.at), tolerance("seam"), "m");
                t.atMost("turn of the normal at the seam",
                         std::acos(std::clamp(math::dot(first.normal, last.normal), -1., 1.)) * degrees, .5,
                         "deg");
                if (t.variant() == "sections") {
                    Vec3 centre{}, before = first.at, normal = first.normal;
                    constexpr int around = 48;
                    for (int k = 0; k < around; ++k) {
                        centre =
                            centre + evaluate(shape, p, 0, {along, lanes * k / around}).at * (1. / around);
                    }
                    double girth = 0;
                    for (int k = 1; k <= around; ++k) {
                        const auto here = evaluate(shape, p, 0, {along, lanes * k / around});
                        t.look(where.toLevel(here.at), where.turned(here.normal));
                        t.is("every place of the section is a surface", here.valid);
                        t.is("its normal points out", math::dot(here.normal, here.at - centre) > 0);
                        t.atMost("jump of the normal between neighbours",
                                 std::acos(std::clamp(math::dot(here.normal, normal), -1., 1.)) * degrees, 60,
                                 "deg");
                        girth += math::length(here.at - before);
                        thinnest = std::min(thinnest, math::length(here.at - centre) * 2);
                        before = here.at;
                        normal = here.normal;
                    }
                    t.is("the section has a girth", girth > .02);
                    continue;
                }
                // Walk right round: one comes back to where one began.
                const rz::SurfaceRef from{thing.instance, p, 0, {along, .3 * lanes}};
                const auto start = evaluate(shape, p, 0, from.uv);
                const auto axis = math::normalized(math::cross(start.normal, start.dv));
                double girth = 0;
                auto before = evaluate(shape, p, 0, {along, 0}).at;
                for (int k = 1; k <= 96; ++k) {
                    const auto here = evaluate(shape, p, 0, {along, lanes * k / 96}).at;
                    girth += math::length(here - before);
                    before = here;
                }
                rz::Trace way;
                trace(scene.surfaces, from, start.dv, girth, rz::WalkLimits{}, way);
                if (way.end == TraceEnd::Success && way.at.patch == p) {
                    const auto back = evaluate(shape, p, 0, way.at.uv).at - start.at;
                    // A geodesic on a rib that swells drifts along it; it must be right round, though.
                    const auto across = back - axis * math::dot(back, axis);
                    worstRound = std::max(worstRound, math::length(across));
                    t.atMost("off after once round, across the rib", math::length(across), .03 * girth, "m");
                }
            }
        }
    }
    t.atLeast("ribs", count, 5, "");
    if (t.variant() == "sections") {
        t.metric("thinnest place", thinnest * 1000, "mm");
    } else {
        t.metric("furthest off after once round", worstRound * 1000, "mm");
    }
}

void joints(Probe& t) {
    auto& scene = t.scene("S1");
    const auto middle = forkOf(scene);
    t.is("the window has a middle joint with three ribs", middle.joint != none);
    int count = 0, forks = 0;
    for (const auto& thing : scene.things) {
        const auto& shape = scene.surfaces.shape(thing.instance);
        const auto& where = scene.surfaces.placement(thing.instance);
        for (std::uint32_t p = 0; p < shape.patches.size(); ++p) {
            const bool own = thing.name == Library::mainRoom && p == middle.joint;
            if (shape.patches[p].role != Role::Joint || (t.variant() == "middle" && !own)) {
                continue;
            }
            t.breathe();
            ++count;
            const auto arms = neighbours(shape, p);
            forks += arms.size() == 3;
            if (own) {
                t.near("ribs that meet in the middle joint", double(arms.size()), 3, 0, "");
            }
            t.atLeast("ways out of a joint", double(arms.size()), 2, "");
            for (const auto arm : arms) {
                // Every ring closes round its rib: the lengths of its borders add up to its girth.
                double ring = 0;
                std::uint32_t example = none;
                const auto& patch = shape.patches[p];
                for (auto b = patch.border; b < patch.border + patch.borders; ++b) {
                    const auto& border = shape.borders[b];
                    if (border.twin == none || shape.borders[border.twin].patch != arm) {
                        continue;
                    }
                    ring += math::length(cornerOf(shape, border, true) - cornerOf(shape, border, false));
                    example = b;
                }
                t.is("a rib's end has a length", ring > .02);
                // Over it and back again, to the place one came from.
                std::uint32_t cursor{};
                Vec2 uv{};
                const auto twin = shape.borders[example].twin;
                placeOn(shape, twin, .5, cursor, uv);
                const auto edge = evaluate(shape, arm, cursor, uv);
                const auto along = math::normalized(cornerOf(shape, shape.borders[twin], true) -
                                                    cornerOf(shape, shape.borders[twin], false));
                const auto in = math::cross(edge.normal, along); // the patch lies on the left of its border
                rz::Trace there, back;
                trace(scene.surfaces, {thing.instance, arm, cursor, uv}, in, .004, rz::WalkLimits{},
                      there); // some ribs are 14 mm long
                t.look(where.toLevel(edge.at), where.turned(edge.normal));
                t.is("one can step from the ring onto the rib",
                     there.end == TraceEnd::Success && there.at.patch == arm);
                trace(scene.surfaces, there.at, there.tangent * -1., .008, rz::WalkLimits{}, back);
                t.is("and back over it into the joint", back.end == TraceEnd::Success && back.at.patch == p);
                trace(scene.surfaces, back.at, back.tangent * -1., .008, rz::WalkLimits{}, there);
                t.is("and out again onto the same rib", there.at.patch == arm);
            }
        }
    }
    t.metric("joints", count, "");
    t.metric("with three ways", forks, "");
    t.atLeast("joints looked at", count, 1, "");
}

void roundings(Probe& t) {
    auto& scene = t.scene(t.variant());
    double worst = 0;
    for (const auto& thing : scene.things) {
        t.breathe();
        worst = std::max(worst, soundBorders(t, scene, thing.instance));
    }
    t.metric("widest crack", worst * 1000, "mm");
}

void contacts(Probe& t) {
    auto& scene = t.scene("S1");
    const auto it = scene.find(Library::mainRoom);
    if (!scene.surfaces.valid(it)) {
        throw CannotRun("this level has no " + std::string(Library::mainRoom));
    }
    const auto& shape = scene.surfaces.shape(it);
    const auto& where = scene.surfaces.placement(it);
    const auto cast = t.library().reference(Library::mainRoom);
    if (t.variant() == "inside") {
        if (!cast) {
            throw CannotRun("only the cast of S1 is known in every detail");
        }
        double deepest = 0;
        std::uint64_t all = 0, deep = 0;
        for (std::uint32_t p = 0; p < shape.patches.size(); ++p) {
            t.breathe();
            const auto role = shape.patches[p].role;
            overPatch(shape, p, 14, [&](std::uint32_t cursor, Vec2 uv) {
                const auto at = evaluate(shape, p, cursor, uv);
                const auto found = cast->nearest(at.at, at.normal);
                if (at.valid && found.covered) {
                    ++all;
                    if (-found.outM > offCast(role)) {
                        ++deep;
                        if (-found.outM > deepest) {
                            t.look(where.toLevel(at.at), where.turned(at.normal));
                        }
                    }
                    deepest = std::max(deepest, -found.outM);
                }
            });
        }
        // Behind the upper corners of doorways, where the jambs are left out, a wall's cove folds over
        // itself. The view never shows it. It must stay as little as that.
        t.atMost("share of places that lie in the ceramic",
                 double(deep) / double(std::max<std::uint64_t>(all, 1)), .005, "");
        t.metric("deepest", deepest * 1000, "mm");
        return;
    }
    const auto side = [&](Role from, Role to) {
        // From every patch of one kind to the next of the other, over a rounding of its own at most.
        for (std::uint32_t p = 0; p < shape.patches.size(); ++p) {
            // What spans the room: not the bits of a floor or a ceiling in its doorways.
            if (shape.patches[p].role != from || shape.patches[p].high.x - shape.patches[p].low.x < 2) {
                continue;
            }
            int met = 0;
            std::set<std::uint32_t> seen;
            for (const auto q : neighbours(shape, p)) {
                if (shape.patches[q].role == to && seen.insert(q).second) {
                    ++met;
                    continue;
                }
                for (const auto r : neighbours(shape, q)) {
                    met += r != p && shape.patches[r].role == to && seen.insert(r).second;
                }
            }
            const auto middle = (shape.patches[p].low.wide() + shape.patches[p].high.wide()) * .5;
            t.look(where.toLevel(middle));
            const std::string name = "a " + std::string(nameOf(from)) + " meets " +
                                     (to == Role::Wall ? "both walls" : "the rear wall");
            t.atLeast(name, met, to == Role::Wall ? 2 : 1, "");
        }
    };
    if (t.variant() == "floor") {
        side(Role::Floor, Role::Wall);
        side(Role::Floor, Role::Rear);
    } else if (t.variant() == "ceiling") {
        side(Role::Ceiling, Role::Wall);
        side(Role::Ceiling, Role::Rear);
    } else { // over: up one wall, over the ceiling and down the other
        const auto& wall = t.anchor(scene, "P6");
        rz::Trace way;
        auto at = wall.at;
        auto towards = wall.towards;
        std::vector<Role> met;
        double length = 0;
        while (length < 20) {
            trace(scene.surfaces, at, towards, .02, rz::WalkLimits{}, way);
            t.look(scene, way.at);
            if (!t.is("nothing ends on the way over the room",
                      way.end == TraceEnd::Success || way.end == TraceEnd::Deferred)) {
                break;
            }
            at = way.at;
            towards = way.tangent;
            length += way.lengthM;
            const auto role = shape.patches[at.patch].role;
            if (met.empty() || met.back() != role) {
                met.push_back(role);
            }
        }
        t.is("up one wall, over the ceiling and down the other",
             met == std::vector{Role::Wall, Role::Ceiling, Role::Wall});
        t.metric("over the room", length, "m");
    }
}

/// Patches of all things that hang together, over borders, contacts and what is open.
int reachable(const Scene& scene, const rz::SurfaceRef& from,
              std::set<std::pair<std::uint32_t, std::uint32_t>>& in) {
    std::vector<std::pair<std::uint32_t, std::uint32_t>> open{{from.instance.index, from.patch}};
    in.clear();
    in.insert(open.front());
    const auto all = scene.surfaces.instances();
    const auto instance = [&](std::uint32_t index) {
        return *std::ranges::find(all, index, &rz::Instance::index);
    };
    const auto go = [&](std::uint32_t thing, std::uint32_t patch) {
        if (in.emplace(thing, patch).second) {
            open.emplace_back(thing, patch);
        }
    };
    while (!open.empty()) {
        const auto [thing, patch] = open.back();
        open.pop_back();
        const auto it = instance(thing);
        const auto& shape = scene.surfaces.shape(it);
        const auto& own = shape.patches[patch];
        for (auto b = own.border; b < own.border + own.borders; ++b) {
            const auto& border = shape.borders[b];
            if (border.twin != none && scene.surfaces.isOpen(it, border.portal)) {
                go(thing, shape.borders[border.twin].patch);
            }
        }
        for (const auto& contact : scene.surfaces.contacts()) {
            if (!contact.touching) {
                continue;
            }
            for (const bool other : {false, true}) {
                const auto &here = other ? contact.b : contact.a, &there = other ? contact.a : contact.b;
                const auto mine = other ? contact.borderB : contact.borderA,
                           theirs = other ? contact.borderA : contact.borderB;
                if (here == it && shape.borders[mine].patch == patch) {
                    go(there.index, scene.surfaces.shape(there).borders[theirs].patch);
                }
            }
        }
    }
    return int(in.size());
}
int touching(const Scene& scene) {
    return int(std::ranges::count_if(scene.surfaces.contacts(), &rz::Contact::touching));
}

void door(Probe& t) {
    auto& scene = t.scene("S2");
    const auto house = scene.find("house"), flap = scene.find("flap");
    t.is("frame and flap are things of their own", !(house == flap));
    const auto shape = scene.surfaces.shared(house);
    const auto hanging = touching(scene);
    t.atLeast("the flap hangs from the lintel", hanging, 1, "");
    const auto was = scene.surfaces.placement(flap);
    for (const double turn : {30., 90.}) {
        scene.surfaces.move(flap, {was.at, turn / degrees});
        t.metric("contacts at " + std::to_string(int(turn)) + " deg", touching(scene), "");
        t.is("the frame is the same thing as before",
             scene.surfaces.valid(house) && scene.surfaces.shared(house) == shape);
        for (const auto& contact : scene.surfaces.contacts()) {
            if (contact.touching) { // nothing but its hinge
                const auto it = contact.a == house ? contact.borderA : contact.borderB;
                const auto at = cornerOf(*shape, shape->borders[it], false);
                t.look(at);
                t.near("what still touches hangs at the lintel", at.y, -2.15, .02, "m");
            }
        }
    }
    scene.surfaces.move(flap, was);
    t.near("contacts when it hangs again", touching(scene), hanging, 0, "");
    std::set<std::uint64_t> keys;
    for (const auto thing : {house, flap}) {
        for (const auto& patch : scene.surfaces.shape(thing).patches) {
            t.is("every patch has a name of its own", keys.insert(patch.key).second);
        }
    }
}

void passages(Probe& t) {
    std::set<std::pair<std::uint32_t, std::uint32_t>> in;
    const auto reaches = [&](const Anchor& to) { return in.contains({to.at.instance.index, to.at.patch}); };
    if (t.variant() == "over and round") {
        auto& scene = t.scene("S2");
        reachable(scene, t.anchor(scene, "west").at, in);
        t.is("from one room into the other", reaches(t.anchor(scene, "east")));
        t.is("over the lintel too", reaches(t.anchor(scene, "lintel")));
        t.is("but not into the house next door", !reaches(t.anchor(scene, "cast west")));
        t.metric("patches that hang together", double(in.size()), "");
    } else if (t.variant() == "narrow") {
        auto& scene = t.scene("S2-narrow");
        const auto &west = t.anchor(scene, "west"), &east = t.anchor(scene, "east");
        reachable(scene, west.at, in);
        t.is("over the hinge into the other room", reaches(east));
        // Shut every way over the hinge.
        const auto house = scene.find("house");
        const auto& shape = scene.surfaces.shape(house);
        for (std::uint32_t p = 0; p < shape.portals.size(); ++p) {
            const auto& portal = shape.portals[p];
            if (shape.patches[portal.patch[0]].role == Role::Panel &&
                shape.patches[portal.patch[1]].role == Role::Panel) {
                scene.surfaces.setOpen(house, p, false);
            }
        }
        const auto flap = scene.find("flap");
        const auto was = scene.surfaces.placement(flap);
        reachable(scene, west.at, in);
        t.is("round the lower edge of the flap when the strip is shut", reaches(east));
        scene.surfaces.move(flap, {was.at + Vec3{0, 5, 0}, 0});
        reachable(scene, west.at, in);
        t.is("and no way without the flap", !reaches(east));
    } else {
        auto& scene = t.scene("S2");
        reachable(scene, t.anchor(scene, "cast west").at, in);
        t.is("through the opening the generator cast", reaches(t.anchor(scene, "cast east")));
        t.metric("patches that hang together", double(in.size()), "");
    }
}

void layers(Probe& t) {
    auto& scene = t.scene("S4");
    const auto &before = t.anchor(scene, "near"), &behind = t.anchor(scene, "behind");
    t.near("they touch nowhere", touching(scene), 0, 0, "");
    std::set<std::pair<std::uint32_t, std::uint32_t>> in;
    reachable(scene, before.at, in);
    t.is("no way from one to the other", !in.contains({behind.at.instance.index, behind.at.patch}));
    // Go off in every direction: it ends at an edge and not on the other panel.
    rz::Trace way;
    for (int k = 0; k < 64; ++k) {
        const double a = 2 * std::numbers::pi * k / 64;
        trace(scene.surfaces, before.at, {std::cos(a), std::sin(a), 0}, 20, rz::WalkLimits{}, way);
        t.look(scene, way.at);
        t.is("a way ends at the edge of its panel", way.end == TraceEnd::Boundary);
        t.is("on the panel it began on", way.at.instance == before.at.instance);
    }
    rz::Route route;
    route.find(scene.surfaces, behind.at);
    t.is("and no plan leads there", !route.from(scene.surfaces, before.at).reachable);
    // A click lands on the one in front.
    const auto here = scene.inLevel(before.at).at;
    Vec3 from{}, along{};
    rz::pointerRay(scene.drawn(here), scene.rise, scene.frontM, from, along);
    const auto pick = rz::pick(scene.surfaces, from, along);
    t.is("a click takes the one in front", pick.hit && pick.ref.instance == before.at.instance);
}

void architectures(Probe& t) {
    const auto k = std::uint32_t(std::stoul(t.variant().substr(5)));
    auto& scene = t.scene("S1");
    auto again = t.library().recast(k);
    const auto it = scene.add(std::move(again.shape), {{200, 0, 0}, 0});
    const auto& shape = scene.surfaces.shape(it);
    sound(t, shape);
    const double worst = soundBorders(t, scene, it);
    std::array<int, rz::roleCount> count{};
    for (const auto& patch : shape.patches) {
        ++count[std::size_t(patch.role)];
    }
    std::string there, missing;
    for (std::size_t r = 0; r < rz::roleCount; ++r) {
        const auto name = std::string(nameOf(Role(r)));
        if (count[r]) {
            there += (there.empty() ? "" : ", ") + std::to_string(count[r]) + " " + name;
        } else {
            missing += (missing.empty() ? "" : ", ") + name;
        }
    }
    t.event("there: " + there);
    t.event("not there: " + (missing.empty() ? "nothing is missing" : missing));
    for (const auto role : {Role::Floor, Role::Wall, Role::Ceiling, Role::Rear, Role::Front}) {
        t.atLeast("the room has a " + std::string(nameOf(role)), count[std::size_t(role)], 1, "");
    }
    const auto part = parts(shape);
    const auto pieces = part.empty() ? 0 : *std::ranges::max_element(part) + 1;
    t.metric("patches", double(shape.patches.size()), "");
    t.metric("parts that hang together", pieces, "");
    t.metric("widest crack", worst * 1000, "mm");
}
} // namespace

void addGeometry(std::vector<TestSpec>& all) {
    all.push_back({.id = "GEO-01",
                   .group = "GEO",
                   .title = "Surfaces are covered once",
                   .expects = "A valid surface everywhere, no false holes, no second layer",
                   .scene = "S0",
                   .variants = {"S0", "S1"},
                   .run = covered});
    all.push_back(
        {.id = "GEO-02",
         .group = "GEO",
         .title = "Window, frame and glass",
         .expects = "Glass can not be reached and a marker does not jump behind it",
         .scene = "S1",
         .covers = "T07",
         .variants = {"outline", "empty", "click", "glazed outline", "glazed empty", "glazed click"},
         .run = glass});
    all.push_back({.id = "GEO-03",
                   .group = "GEO",
                   .title = "Sections of the ribs",
                   .expects = "A closed profile, normals that point out, a sound seam",
                   .scene = "S1",
                   .covers = "T04",
                   .variants = {"sections", "round"},
                   .run = ribs});
    all.push_back({.id = "GEO-04",
                   .group = "GEO",
                   .title = "The three rings of a joint",
                   .expects = "Three ways in and out, joined in both directions",
                   .scene = "S1",
                   .covers = "T06",
                   .variants = {"middle", "all"},
                   .run = joints});
    all.push_back({.id = "GEO-05",
                   .group = "GEO",
                   .title = "Both sides of a rounding",
                   .expects = "No crack wider than the tolerance",
                   .scene = "S0",
                   .variants = {"S0", "S1"},
                   .run = roundings});
    all.push_back({.id = "GEO-06",
                   .group = "GEO",
                   .title = "Floor, wall and ceiling",
                   .expects = "Every contact there should be, and nothing inside the ceramic",
                   .scene = "S1",
                   .covers = "T02",
                   .variants = {"floor", "ceiling", "over", "inside"},
                   .run = contacts});
    all.push_back({.id = "GEO-07",
                   .group = "GEO",
                   .title = "The door open and shut",
                   .expects = "The frame stays itself; the flap belongs to somebody else",
                   .scene = "S2",
                   .covers = "T08",
                   .run = door});
    all.push_back({.id = "GEO-08",
                   .group = "GEO",
                   .title = "Ways that are really there",
                   .expects = "Only what can be reached hangs together",
                   .scene = "S2",
                   .covers = "T09",
                   .variants = {"over and round", "narrow", "cast"},
                   .run = passages});
    all.push_back({.id = "GEO-09",
                   .group = "GEO",
                   .title = "Two surfaces behind each other",
                   .expects = "Being near, or over each other in the picture, joins nothing",
                   .scene = "S4",
                   .covers = "T10",
                   .run = layers});
    TestSpec many{.id = "GEO-10",
                  .group = "GEO",
                  .title = "Other seeds of the architecture",
                  .expects = "Every contact holds; what is there and what is not is listed",
                  .scene = "S1",
                  .run = architectures};
    for (int k = 1; k <= 12; ++k) {
        many.variants.push_back("arch-" + std::to_string(k));
    }
    all.push_back(std::move(many));
}
} // namespace atlas::rhizome
