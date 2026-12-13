#include "riot/procgen/legacyTerrain/terrain.hpp"
#include "riot/geometry/walkContact.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <set>
namespace {
using namespace riot;
using namespace riot::legacyTerrain;
void check(bool value, const char* message) {
    if (!value) {
        throw std::runtime_error(message);
    }
}
double area(const Strip& s) {
    // Integrate a vertical strip as a trapezoid in its local frame to avoid far-world cancellation.
    return (s.b.x - s.a.x) * ((s.d.y - s.a.y) + (s.c.y - s.b.y)) * .5;
}
bool contains(const Strip& strip, WorldPoint p) {
    if (strip.layer != Layer::Rock || p.x < strip.a.x || p.x > strip.b.x || strip.b.x <= strip.a.x) {
        return false;
    }
    const double t = (p.x - strip.a.x) / (strip.b.x - strip.a.x);
    return p.y >= std::lerp(strip.a.y, strip.b.y, t) - 1e-9 &&
           p.y <= std::lerp(strip.d.y, strip.c.y, t) + 1e-9;
}
bool onRock(const Land& land, const organic::Id& id, WorldPoint p) {
    for (const auto& [key, mesh] : land.sections()) {
        if (key.first == id &&
            std::any_of(mesh->strips.begin(), mesh->strips.end(), [&](auto s) { return contains(s, p); })) {
            return true;
        }
    }
    return false;
}
bool same(const Land& a, const Land& b) {
    if (a.sections().size() != b.sections().size() || a.supports().size() != b.supports().size()) {
        return false;
    }
    for (const auto& [key, mesh] : a.sections()) {
        if (mesh->strips != b.sections().at(key)->strips || mesh->surface != b.sections().at(key)->surface) {
            return false;
        }
    }
    for (const auto& [key, mesh] : a.supports()) {
        if (mesh->strips != b.supports().at(key)->strips) {
            return false;
        }
    }
    if (a.branches().size() != b.branches().size() || a.decisions().size() != b.decisions().size()) {
        return false;
    }
    for (const auto& [key, mesh] : a.branches()) {
        if (mesh->strips != b.branches().at(key)->strips) {
            return false;
        }
    }
    for (const auto& [id, d] : a.decisions()) {
        const auto& other = b.decisions().at(id);
        if (d.bearings != other.bearings || d.root != other.root || d.reason != other.reason) {
            return false;
        }
    }
    return true;
}
void fixture(const Document& doc) {
    check(doc.routes.size() == 10 && doc.reservations.empty(), "Expected unmodified walking-only input");
    for (auto seed : {7u, 37u, 144u}) {
        std::array<double, 5> areas{};
        for (size_t i = 0; i < 5; ++i) {
            Land land, repeat;
            const auto style = static_cast<Style>(i);
            land.update(doc, style, seed);
            repeat.update(doc, style, seed);
            check(same(land, repeat), "Fresh generation diverged");
            auto warm = land.update(doc, style, seed);
            check(!warm.built && !warm.supportBuilt, "Warm cache rebuilt geometry");
            check(land.supports().size() == 7, "Missing grounded fixture platform");
            size_t breaks = 0;
            double recess = 0, through = 0;
            for (const auto& route : doc.routes) {
                const auto& d = land.decisions().at(route.id);
                check(d.reason.empty() && !d.root.empty() && land.decisions().at(d.root).parent == d.root,
                      "Unproven root");
                check(land.collision().at(route.id).grounded &&
                          land.collision().at(route.id).vertices == route.points,
                      "Gameplay coordinates changed");
                if (d.parent != route.id) {
                    check(onRock(land, d.parent, d.foot) && onRock(land, route.id, d.crown),
                          "Support lacks a rock contact");
                }
                for (auto p : route.points) {
                    const bool exact =
                        std::any_of(land.sections().begin(), land.sections().end(), [&](const auto& part) {
                            if (part.first.first != route.id) {
                                return false;
                            }
                            return std::any_of(part.second->strips.begin(), part.second->strips.end(),
                                               [&](const auto& strip) {
                                                   return strip.layer == Layer::Rock &&
                                                          (strip.a == p || strip.b == p);
                                               });
                        });
                    check(exact, "Rock roof lost an exact authored vertex");
                }
            }
            for (const auto& [key, mesh] : land.sections()) {
                const auto& owner = key.first;
                const auto& route = *std::find_if(doc.routes.begin(), doc.routes.end(),
                                                  [&](const auto& r) { return r.id == owner; });
                for (const auto& strip : mesh->strips) {
                    check(strip.a.x >= route.points.front().x && strip.b.x <= route.points.back().x,
                          "Gap filled by generated mass");
                    check(area(strip) >= 0, "Inverted section");
                    if (strip.layer == Layer::Rock) {
                        areas[i] += area(strip);
                    }
                    if (strip.layer == Layer::Recess) {
                        recess += area(strip);
                    }
                    if (strip.layer == Layer::Through) {
                        through += area(strip);
                    }
                }
                // Every shared station must have identical front-rock intervals from both chunks.
                const auto next = land.sections().find({key.first, key.second + 1});
                if (next != land.sections().end()) {
                    std::vector<std::pair<double, double>> left, right;
                    for (const auto& s : mesh->strips) {
                        if (s.b.x == mesh->bounds.right && s.layer == Layer::Rock && s.c.y > s.b.y) {
                            left.emplace_back(s.b.y, s.c.y);
                        }
                    }
                    for (const auto& s : next->second->strips) {
                        if (s.a.x == next->second->bounds.left && s.layer == Layer::Rock && s.d.y > s.a.y) {
                            right.emplace_back(s.a.y, s.d.y);
                        }
                    }
                    check(left == right, "Section boundary mismatch");
                    ++breaks;
                }
            }
            check(breaks > 0, "No seams exercised");
            if (style == Style::NaturalBridges) {
                check(through > 8, "Missing arch space");
            }
            if (style == Style::Cavernous) {
                check(recess > 0 && through > 0, "Cavities lost depth distinction");
            }
        }
        std::set<double> unique(areas.begin(), areas.end());
        check(unique.size() == 5 && areas[0] > areas[1] * 1.4, "Interpretations too similar");
    }
}
void slopingContact() {
    const Document doc{{{u"bed", Role::Ground, {{0, 2}, {3, 1}, {5, 1.8}, {9, 4}}},
                        {u"ledge", Role::Elevated, {{1, -5}, {4, -4.8}, {8, -4}}}},
                       {}};
    Land land;
    land.update(doc, Style::Compact, 37);
    const auto& mesh = *land.supports().at(u"ledge");
    double width = 0;
    for (const auto& s : mesh.strips) {
        auto height = [&](double x) { return *sampleSurface(doc.routes.front().points, x) + .018; };
        if (std::abs(s.c.y - height(s.c.x)) < 1e-9 && std::abs(s.d.y - height(s.d.x)) < 1e-9) {
            const double x = (s.c.x + s.d.x) * .5;
            check(std::abs((s.c.y + s.d.y) * .5 - height(x)) < 1e-9, "Foot chord missed a receiving corner");
            width += s.c.x - s.d.x;
        }
    }
    check(width > .8, "Only the centre of the buttress touches sloped ground");
    auto changed = doc;
    changed.routes[0].points[1].y += .16;
    land.editHeight(u"bed", 1, changed.routes[0].points[1].y);
    std::reverse(changed.routes.begin(), changed.routes.end());
    Land fresh;
    fresh.update(changed, Style::Compact, 37);
    check(same(land, fresh), "Changed bearing or input order altered reconstruction");
}
void locality() {
    Document doc;
    Route longBank{u"long", Role::Ground, {}};
    for (int i = 0; i <= 200; ++i) {
        longBank.points.push_back({double(i), std::sin(i * .12)});
    }
    doc.routes = {longBank, {u"remote", Role::Ground, {{1e6, 2}, {1e6 + 4, 1}}}};
    Land land;
    land.update(doc, Style::Mixed, 72);
    auto first = land.sections().begin()->second;
    auto last = land.sections().rbegin()->second;
    doc.routes[0].points[102].y += .25;
    const auto edit = land.editHeight(u"long", 102, doc.routes[0].points[102].y);
    check(edit.built > 0 && edit.built <= 4 && edit.reused > 20 && land.sections().begin()->second == first &&
              land.sections().rbegin()->second == last,
          "Edit escaped profile halo");
    Land fresh;
    fresh.update(doc, Style::Mixed, 72);
    check(same(land, fresh), "Incremental differs from independent rebuild");
    land.update(doc, Style::Mixed, 73);
    check(!same(land, fresh), "Seed had no effect");
    auto old = land.sections().begin()->second;
    doc.routes.push_back(doc.routes.back());
    bool rejected = false;
    try {
        land.update(doc, Style::Mixed, 72);
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    check(rejected && land.sections().begin()->second == old, "Invalid input replaced old scene");
}
void irregular(const Document& source) {
    auto doc = source;
    Land land;
    land.update(doc, Style::Branched, 37);
    check(!land.decisions().at(u"no bearing").reason.empty() && !land.collision().at(u"no bearing").grounded,
          "Floating route accepted");
    check(land.decisions().at(u"tilted ledge").root == u"west bank" &&
              land.decisions().at(u"high ledge").root == u"west bank",
          "Irregular shelf ungrounded");
    const auto b = doc.reservations.front().bounds;
    for (const auto& [key, mesh] : land.sections()) {
        for (const auto& s : mesh->strips) {
            if (s.b.x > b.left && s.a.x < b.right) {
                check(std::max(s.c.y, s.d.y) <= b.top + 1e-9 || std::min(s.a.y, s.b.y) >= b.bottom,
                      "Rock obstructs protected passage");
            }
        }
    }
    doc.routes = {{u"reverse", Role::Ground, {{3, 1}, {.009, -1}, {0, 0}}},
                  {u"vertical", Role::Elevated, {{.2, 0}, {.2, -3}}}};
    doc.reservations.clear();
    land.update(doc, Style::Compact, 37);
    check(land.collision().at(u"reverse").vertices == doc.routes.front().points &&
              land.collision().at(u"reverse").grounded && !land.collision().at(u"vertical").grounded,
          "Industrial restriction or fabricated vertical mass");
    doc.reservations = {{u"cut", {-1, 4, -2, 2}}};
    land.update(doc, Style::Compact, 37);
    check(land.sections().empty(), "Protected walking conflict generated mass");
    doc.routes = {{u"floor", Role::Ground, {{0, 0}, {8, 0}}}, {u"ledge", Role::Elevated, {{1, -6}, {7, -6}}}};
    doc.routes.back().points = {{1, -.60}, {7, -.60}};
    doc.reservations.clear();
    land.update(doc, Style::Compact, 37);
    check(land.collision().at(u"ledge").grounded, "Shallow ledge missing");
    for (const auto& [key, mesh] : land.sections()) {
        if (key.first == u"ledge") {
            for (const auto& s : mesh->strips) {
                check(s.c.y <= -.42 + 1e-9 && s.d.y <= -.42 + 1e-9,
                      "Foreground filled a tight stacked route");
            }
        }
    }
    doc.routes.back().points = {{1, -6}, {7, -6}};
    doc.reservations = {{u"passage", {.9, 7.1, -4, -1}}};
    land.update(doc, Style::Mixed, 7);
    check(land.supports().empty() && !land.collision().at(u"ledge").grounded, "Blocked support accepted");
}
bool supportContains(const Mesh& mesh, WorldPoint point) {
    return std::any_of(mesh.strips.begin(), mesh.strips.end(), [&](const auto& s) {
        return insidePolygon(point, std::array{s.a, s.b, s.c, s.d});
    });
}
void testAdaptive(const Document& doc, Style style, std::uint32_t seed,
                  Variation study = Variation::Adaptive) {
    Land land, repeat;
    land.update(doc, style, seed, study);
    auto reordered = doc;
    std::reverse(reordered.routes.begin(), reordered.routes.end());
    repeat.update(reordered, style, seed, study);
    check(same(land, repeat), "Advanced seed depends on owner ordering");
    const auto metrics = land.update(doc, style, seed, study);
    check(metrics.bearingPlansReused == land.supports().size(),
          "Warm valid contacts were unnecessarily ranked");
    check(!metrics.built && !metrics.supportBuilt, "Identical advanced update rebuilt meshes");
    for (const auto& route : doc.routes) {
        const auto& d = land.decisions().at(route.id);
        check(land.collision().at(route.id).vertices == route.points,
              "New walkable geometry or changed vertices");
        check(land.collision().at(route.id).grounded == !d.root.empty(), "Collision grounding diverged");
        for (size_t i = 0; i < d.bearings.size(); ++i) {
            const auto& b = d.bearings[i];
            const auto& own = i ? land.branches().at({route.id, 1}) : land.supports().at(route.id);
            check(onRock(land, route.id, b.crown) && supportContains(*own, b.crown) &&
                      supportContains(*own, b.foot),
                  "Contact witness detached from the supported rock or its buttress");
            check(b.junction ? supportContains(*land.supports().at(b.receiver), b.foot)
                             : onRock(land, b.receiver, b.foot),
                  "Contact misses receiving material");
            check(land.decisions().at(b.root).parent == b.root, "No grounded root for bearing");
        }
        if (!d.root.empty()) {
            for (auto p : route.points) {
                check(onRock(land, route.id, p), "Generated roof lost an authored vertex");
            }
        }
    }
    // Any front-rock subdivision on one side must produce the same occupied intervals at its neighbour.
    auto side = [](const Mesh& mesh, bool right) {
        std::vector<std::pair<double, double>> spans;
        for (const auto& s : mesh.strips) {
            const auto a = right ? s.b : s.a, b = right ? s.c : s.d;
            if (s.layer == Layer::Rock && a.x == (right ? mesh.bounds.right : mesh.bounds.left) &&
                b.y > a.y) {
                if (!spans.empty() && spans.back().second == a.y) {
                    spans.back().second = b.y;
                } else {
                    spans.emplace_back(a.y, b.y);
                }
            }
        }
        return spans;
    };
    for (const auto& [key, mesh] : land.sections()) {
        if (study >= Variation::Refined) {
            for (auto station : mesh->surface) {
                const auto contact = walkContact(land.collision().at(key.first).vertices, station.contact.x);
                check(contact && std::abs(contact->point.y - station.contact.y) < 1e-9 &&
                          contact->normal.y < 0 && station.rearM >= 0 && station.frontM >= 0,
                      "Invalid depth or contact frame");
                for (const auto& r : doc.reservations) {
                    auto box = r.bounds;
                    if (station.contact.x > box.left && station.contact.x < box.right) {
                        check(station.contact.y - station.rearM >= box.bottom - 1e-9 ||
                                  station.contact.y + station.frontM <= box.top + 1e-9,
                              "Depth entered protected space");
                    }
                }
            }
        }
        auto next = land.sections().find({key.first, key.second + 1});
        if (next != land.sections().end()) {
            if (study >= Variation::Refined) {
                check(mesh->surface.back() == next->second->surface.front(),
                      "Depth envelope split at boundary");
            }
            check(side(*mesh, true) == side(*next->second, false),
                  "Advanced rock intervals split at chunk boundary");
        }
    }
    const auto& edited = doc.routes.front();
    const auto index = edited.points.size() / 2;
    const double height = edited.points[index].y + .19;
    land.editHeight(edited.id, index, height);
    auto changed = doc;
    changed.routes.front().points[index].y = height;
    Land fresh;
    fresh.update(changed, style, seed, study);
    check(same(land, fresh), "Edited advanced support graph differs from full reconstruction");
}
void geologicalStudies(const Document& original, const Document& rift, const Document& needles) {
    // An isolated 8 m section can use very distant authored endpoints without materializing the
    // intervening world. The geological bay index in this case exceeds a signed 32-bit integer.
    Metrics distantStats;
    const auto distant = geology::buildSection({{{0, 0}, {8, 0}},
                                                {},
                                                {},
                                                0,
                                                8,
                                                -9e10,
                                                9e10,
                                                0,
                                                false,
                                                Style::NaturalBridges,
                                                37,
                                                Variation::Adaptive},
                                               distantStats);
    check(!distant.strips.empty() && std::isfinite(distant.bounds.bottom),
          "Far geological bay lost precision");
    for (auto seed : {7u, 37u, 144u}) {
        for (auto style :
             {Style::Compact, Style::NaturalBridges, Style::Branched, Style::Cavernous, Style::Mixed}) {
            testAdaptive(original, style, seed);
            testAdaptive(original, style, seed, Variation::Refined);
        }
    }
    // Preserve the control: increasing main-land depth cannot change the elevated mesh or its bearings.
    for (const auto style :
         {Style::Compact, Style::NaturalBridges, Style::Branched, Style::Cavernous, Style::Mixed}) {
        Land baseline;
        baseline.update(original, style, 37);
        for (const auto trial : {Variation::DoubleDepth, Variation::Deep}) {
            Land land, rebuilt;
            land.update(original, style, 37, trial);
            rebuilt.update(original, style, 37, trial);
            check(same(land, rebuilt), "Controlled geology is not reproducible");
            for (const auto& route : original.routes) {
                check(land.collision().at(route.id).vertices == route.points,
                      "A controlled study altered a walk");
                if (route.role == Role::Elevated) {
                    check(land.supports().at(route.id)->strips == baseline.supports().at(route.id)->strips,
                          "Control study changed shelf bearings");
                    for (const auto& [key, m] : land.sections()) {
                        if (key.first == route.id) {
                            check(m->strips == baseline.sections().at(key)->strips,
                                  "Control study modified a shelf");
                        }
                    }
                }
            }
        }
        for (unsigned seed = 0; seed < 64; ++seed) {
            Land land;
            land.update(original, style, seed, Variation::Adaptive);
            for (const auto& [id, d] : land.decisions()) {
                check(!d.root.empty(), "Original fixture lost a root in the adaptive 64-seed sweep");
            }
        }
    }
    testAdaptive(rift, Style::NaturalBridges, 37, Variation::Refined);
    testAdaptive(needles, Style::Branched, 37, Variation::Refined);
    Document reserved{{{u"slope", Role::Ground, {{24., .3}, {12., 0.}, {0., .2}}}},
                      {{u"overhead", {6., 17., -1., -.08}}}};
    testAdaptive(reserved, Style::Mixed, 37, Variation::Refined);
    for (auto study :
         {Variation::OpenBeds, Variation::WindCut, Variation::RockNetwork, Variation::WindCarved}) {
        for (unsigned seed : {7u, 37u, 144u}) {
            testAdaptive(original, Style::Mixed, seed, study);
            testAdaptive(rift, Style::NaturalBridges, seed, study);
            testAdaptive(needles, Style::Branched, seed, study);
        }
        testAdaptive(reserved, Style::Mixed, 37, study);
    }
    // Sweep the selected grammar across all interpretations. A small neck must still
    // contain both triangle interiors and the continuous route-to-root contact chain.
    for (const auto style :
         {Style::Compact, Style::NaturalBridges, Style::Branched, Style::Cavernous, Style::Mixed}) {
        for (unsigned seed = 0; seed < 64; ++seed) {
            Land sample;
            sample.update(original, style, seed, Variation::WindCarved);
            for (const auto& [id, decision] : sample.decisions()) {
                check(!decision.root.empty(), "A wind-carved fixture route lost its grounded receiver");
            }
            auto validateStems = [&](const auto& stems) {
                for (const auto& [key, mesh] : stems) {
                    for (const auto& s : mesh->strips) {
                        auto twiceArea = [](auto a, auto b, auto c) {
                            return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
                        };
                        check(twiceArea(s.a, s.b, s.c) > 0 && twiceArea(s.a, s.c, s.d) > 0,
                              "A slender stem has a folded or empty triangle");
                    }
                }
            };
            validateStems(sample.supports());
            validateStems(sample.branches());
        }
    }
    Land eroded;
    eroded.update(original, Style::Mixed, 37, Variation::WindCarved);
    for (const auto& route : original.routes) {
        check(eroded.collision().at(route.id).grounded,
              "Wind erosion disconnected an authored fixture route");
    }
    for (const auto& [key, body] : eroded.sections()) {
        for (const auto& band : body->strips) {
            check(std::isfinite(area(band)) && area(band) > 0. && band.d.y >= band.a.y &&
                      band.c.y >= band.b.y,
                  "Erosion produced an inverted or empty rock interval");
        }
    }
    // The authored rift is the visual regression that exposed a flat underside. Probe
    // the body alone, so the supporting stems cannot hide a missing arch shoulder.
    eroded.update(rift, Style::NaturalBridges, 37, Variation::WindCarved);
    const organic::Id crossingId = u"authored crossing";
    const auto& springs = eroded.decisions().at(crossingId).bearings;
    check(springs.size() == 2 && springs.front().root != springs.back().root,
          "Wind-carved crossing lost one of its two root banks");
    for (const auto& bearing : springs) {
        check(onRock(eroded, crossingId, {bearing.crown.x, bearing.crown.y + 2.}),
              "Bridge shoulder ends at the deck before reaching its spring");
    }
    const WorldPoint belowCenter{std::lerp(springs.front().crown.x, springs.back().crown.x, .5),
                                 std::lerp(springs.front().crown.y, springs.back().crown.y, .5) + 2.};
    check(!onRock(eroded, crossingId, belowCenter), "Bridge arch filled the opening between its springs");
    testAdaptive(rift, Style::NaturalBridges, 37);
    testAdaptive(needles, Style::Branched, 37);
    Land land;
    land.update(rift, Style::NaturalBridges, 37, Variation::Adaptive);
    const auto& span = land.decisions().at(u"authored crossing").bearings;
    check(span.size() == 2 && span[0].root != span[1].root,
          "Long ravine span requires two distinct grounded banks");
    check(!land.decisions().at(u"unseated intent").reason.empty(), "Unseated intent lacks an explanation");
    for (const auto& zone : rift.reservations) {
        for (double x = zone.bounds.left + .01; x < zone.bounds.right; x += .37) {
            for (double y = zone.bounds.top + .01; y < zone.bounds.bottom; y += .41) {
                for (const auto& [id, d] : land.decisions()) {
                    check(!onRock(land, id, {x, y}), "Rock entered reserved ravine");
                }
                for (const auto& [id, m] : land.supports()) {
                    check(!supportContains(*m, {x, y}), "Primary support blocks ravine");
                }
                for (const auto& [id, m] : land.branches()) {
                    check(!supportContains(*m, {x, y}), "Additional support blocks ravine");
                }
            }
        }
    }
    land.update(needles, Style::Branched, 37, Variation::Adaptive);
    size_t junctions = 0;
    for (const auto& [id, d] : land.decisions()) {
        check(!d.root.empty(), "Offset formation lost grounding");
        for (const auto& b : d.bearings) {
            junctions += b.junction;
        }
    }
    check(junctions >= 2, "Shared trunk fixture did not form two verified rock junctions");
    Document longBank{{{u"continuous bank", Role::Ground, {}}}, {}};
    for (int i = 0; i <= 75; ++i) {
        longBank.routes.front().points.push_back({double(i) * 2., .12 * std::sin(double(i))});
    }
    for (int i = 0; i < 25; ++i) {
        for (int level = 0; level < 2; ++level) {
            const double x = 2. + 5.5 * i, y = -3. - 2.8 * level;
            longBank.routes.push_back({std::u16string(u"ledge") + char16_t(65 + i) + char16_t(65 + level),
                                       Role::Elevated,
                                       {{x, y}, {x + 3., y}}});
        }
    }
    land.update(longBank, Style::Branched, 37, Variation::Adaptive);
    longBank.routes.front().points[18].y += .35;
    const auto local = land.editHeight(u"continuous bank", 18, longBank.routes.front().points[18].y);
    Land rebuilt;
    rebuilt.update(longBank, Style::Branched, 37, Variation::Adaptive);
    check(local.bearingPlansReused >= 25 && same(land, rebuilt),
          "Local bearing reuse diverged on a connected bank");
    // Adding an obstacle can make the former best foot ineligible without moving either walking line.
    longBank.reservations.push_back({u"new passage", {30, 38, -2.5, -1.}});
    land.update(longBank, Style::Branched, 37, Variation::Adaptive);
    Land obstructed;
    obstructed.update(longBank, Style::Branched, 37, Variation::Adaptive);
    check(same(land, obstructed), "A new reservation failed to invalidate a cached bearing");
    Document blocked{
        {{u"root", Role::Ground, {{0, 5}, {8, 5}}}, {u"shelf", Role::Elevated, {{1, -2}, {7, -2}}}},
        {{u"sealed lane", {-10, 20, 0, 2}}}};
    land.update(blocked, Style::Branched, 37, Variation::Adaptive);
    check(land.decisions().at(u"shelf").reason.find("sealed lane") != std::string::npos &&
              land.supports().empty(),
          "No named explanation for a reservation that blocks every bearing");
    Document flat{{{u"plateau", Role::Ground, {{0, 0}, {24, 0}}}}, {}};
    auto depth = [&](Variation study) {
        land.update(flat, Style::Compact, 37, study);
        return land.sections().at({u"plateau", 1})->bounds.bottom;
    };
    // A closed bank at the same station has room for deeper surface deposits than a bridge deck.
    auto envelope = [&](Style style) {
        land.update(flat, style, 37, Variation::Refined);
        const auto& section = land.sections().at({u"plateau", 1})->surface;
        return section.at(section.size() / 2);
    };
    const auto bank = envelope(Style::Compact), bridge = envelope(Style::NaturalBridges);
    check(bank.contact == bridge.contact && bank.rearM > bridge.rearM && bank.frontM > bridge.frontM &&
              treatedDepth(bank, Depth::Minimal).rearM < treatedDepth(bank, Depth::Moderate).rearM &&
              treatedDepth(bank, Depth::None).frontM == 0.,
          "Surface width lost the local geological dependency");
    land.update(rift, Style::NaturalBridges, 37, Variation::Refined);
    const auto& crossing = land.decisions().at(u"authored crossing").bearings;
    check(crossing.size() == 2 && crossing.front().root != crossing.back().root,
          "Refined span lost a rooted contact");
    const double baseline = depth(Variation::Baseline);
    check(std::abs(depth(Variation::DoubleDepth) - 2 * baseline) < 1e-10, "Thickness control B diverged");
    check(depth(Variation::Deep) > 2 * baseline, "Deep plateau remained shallow");
    land.update(flat, Style::NaturalBridges, 37, Variation::Adaptive);
    check(onRock(land, u"plateau", {12, .1}) && !onRock(land, u"plateau", {12, 4}) &&
              !onRock(land, u"plateau", {12, 12}) && onRock(land, u"plateau", {2, 7}) &&
              onRock(land, u"plateau", {22, 7}),
          "Bridge must have a clear underside and two substantial abutments");
    land.update(flat, Style::Cavernous, 37, Variation::Adaptive);
    check(onRock(land, u"plateau", {12, .1}) && !onRock(land, u"plateau", {12, 5}) &&
              onRock(land, u"plateau", {12, 13}),
          "Cavern lacks a roof, open chamber or independent lower bed");

    flat.routes.push_back({u"other", Role::Ground, {{2000, 0}, {2024, 0}}});
    flat.routes.push_back({u"fold", Role::Elevated, {{1, 0}, {1, 2}, {0, 2}}});
    land.update(flat, Style::Mixed, 144, Variation::Adaptive);
    auto isolated = land.sections().at({u"other", 250});
    land.editHeight(u"plateau", 0, .25);
    check(land.sections().at({u"other", 250}) == isolated, "Unrelated adaptive body was replaced");
    check(!land.decisions().at(u"fold").reason.empty(), "Folded profile was reinterpreted");
}
} // namespace
int main(int argc, char** argv) {
    try {
        if (argc == 5 && std::string_view(argv[1]) == "--geology") {
            geologicalStudies(Document::load(argv[2]), Document::load(argv[3]), Document::load(argv[4]));
            std::cout
                << "Advanced geology, multiple roots, shared junctions and local reconstruction passed.\n";
            return 0;
        }
        check(argc == 3, "Provide land and ravine inputs");
        fixture(Document::load(argv[1]));
        locality();
        slopingContact();
        irregular(Document::load(argv[2]));
        std::cout
            << "Five interpretations, three seeds, exact walking routes, two gaps, seven grounded supports, "
               "contacts, protected spaces, mixed depth, seams and incremental equivalence passed.\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
