#include "riot/terrain.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <set>
namespace {
using namespace riot;
using namespace riot::terrain;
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
        if (mesh->strips != b.sections().at(key)->strips) {
            return false;
        }
    }
    for (const auto& [key, mesh] : a.supports()) {
        if (mesh->strips != b.supports().at(key)->strips) {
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
} // namespace
int main(int argc, char** argv) {
    try {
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
