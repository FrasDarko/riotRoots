#include "organization.hpp"
#include "enclosure.hpp"
#include <charconv>
#include <chrono>
#include <ranges>
#include <set>

namespace prkos::architecture {
namespace {
using Clock = std::chrono::steady_clock;
double elapsed(Clock::time_point t) {
    return std::chrono::duration<double, std::milli>(Clock::now() - t).count();
}
constexpr double tolerance = .025;
double area(Bounds b) {
    return (b.right - b.left) * (b.bottom - b.top);
}
bool contains(Bounds a, Bounds b, double e = tolerance) {
    return a.left <= b.left + e && a.right >= b.right - e && a.top <= b.top + e && a.bottom >= b.bottom - e;
}
bool overlaps(Bounds a, Bounds b, double e = 0) {
    return std::min(a.right, b.right) - std::max(a.left, b.left) > e &&
           std::min(a.bottom, b.bottom) - std::max(a.top, b.top) > e;
}
bool within(double x, double a, double b) {
    return x >= a && x <= b;
}
bool occupied(Bounds b, const Ring& points) {
    for (size_t i = 1; i < points.size(); ++i) {
        const auto a = points[i - 1], z = points[i];
        const double l = std::max(b.left, a.x), r = std::min(b.right, z.x);
        if (l >= r) {
            continue;
        }
        const auto y = [&](double x) { return a.y + (x - a.x) * (z.y - a.y) / (z.x - a.x); };
        if (std::min(y(l), y(r)) < b.bottom && std::max(y(l), y(r)) >= b.top) {
            return true;
        }
    }
    return false;
}
Bounds fitted(Bounds b, const Site& site) {
    Bounds fit{INFINITY, INFINITY, INFINITY, INFINITY};
    // Each edge snaps within half a metre only to segments overlapping its perpendicular extent.
    auto offer = [](double& value, double original, double candidate) {
        auto d = std::abs(candidate - original), old = std::abs(value - original);
        if (d <= .5 && (d < old || (d == old && candidate < value))) {
            value = candidate;
        }
    };
    for (const auto& path : site.fitSurfaces) {
        for (size_t i = 1; i < path.points.size(); ++i) {
            auto a = path.points[i - 1], z = path.points[i];
            if (std::min(a.y, z.y) <= b.bottom && std::max(a.y, z.y) >= b.top) {
                for (double x : {a.x, z.x}) {
                    offer(fit.left, b.left, x);
                    offer(fit.right, b.right, x);
                }
            }
            if (a.x <= b.right && z.x >= b.left) {
                double y =
                    a.y + (z.y - a.y) * (std::clamp((b.left + b.right) / 2, a.x, z.x) - a.x) / (z.x - a.x);
                offer(fit.top, b.top, y);
                offer(fit.bottom, b.bottom, y);
            }
        }
    }
    if (!std::isfinite(fit.left)) {
        fit.left = b.left;
    }
    if (!std::isfinite(fit.right)) {
        fit.right = b.right;
    }
    if (!std::isfinite(fit.top)) {
        fit.top = b.top;
    }
    if (!std::isfinite(fit.bottom)) {
        fit.bottom = b.bottom;
    }
    if (fit.right - fit.left < .25) {
        fit.left = b.left;
        fit.right = b.right;
    }
    if (fit.bottom - fit.top < .25) {
        fit.top = b.top;
        fit.bottom = b.bottom;
    }
    return fit;
}
std::string profile(const Region& r) {
    if (r.openness == "open") {
        return "open";
    }
    if (r.openness == "covered") {
        return "covered";
    }
    if (r.openness == "semi-enclosed") {
        return "works";
    }
    if (r.openness == "enclosed" &&
        (r.purpose == "atrium" || r.purpose == "passage" || r.purpose == "service" ||
         r.purpose == "exterior" || r.purpose == "auto")) {
        return "workshop";
    }
    if (r.purpose == "room") {
        return "workshop";
    }
    if (r.purpose == "service") {
        return "works";
    }
    if (r.purpose == "passage") {
        return "covered";
    }
    if (r.purpose == "exterior" || r.purpose == "auto") {
        return "open";
    }
    return r.purpose;
}
Ring roofLine(Bounds b, double l, double r, const std::string& use, double noise) {
    const bool arch = use == "hall" || use == "atrium", peak = use == "tower" || use == "wing";
    const int count = arch ? 20 : peak ? 2 : 1;
    const double rise = std::min((r - l) * .16, 3.8);
    Ring roof;
    for (int i = 0; i <= count; ++i) {
        double t = peak && i == 1 ? .34 + .32 * noise : double(i) / count, y = b.top;
        if (arch) {
            y += rise * (1 - std::sin(t * std::acos(-1.)));
        } else if (peak) {
            y += i == 1 ? 0 : rise * (i == 0 ? .7 : 1.);
        } else if (use == "works" || use == "covered") {
            y += rise * (noise > .5 ? t : 1 - t);
        }
        roof.push_back({l + t * (r - l), y});
    }
    return roof;
}
std::shared_ptr<const organic::Structure> roofFrame(const organic::Input& input, const Assembly* previous,
                                                    Assembly& out, Timings& times) {
    if (previous) {
        for (const auto& entry : previous->roofs) {
            const auto& a = entry.input;
            if (a.seed == input.seed && a.paths == input.paths && a.anchors == input.anchors &&
                a.reservations == input.reservations) {
                out.roofs.push_back(entry);
                ++times.framesReused;
                return entry.frame;
            }
        }
    }
    auto started = Clock::now();
    auto world = std::make_shared<organic::Structure>(organic::generate(input));
    times.frameMs += elapsed(started);
    ++times.framesBuilt;
    out.roofs.push_back({input, world});
    return world;
}
struct Barrier {
    organic::Reservation space;
    std::string layer;
    bool sky{}, explicitConstraint{};
};
std::vector<Room> classify(const Site& site, Plan& plan, std::vector<Barrier>& barriers) {
    std::vector<Region> sorted = site.regions;
    for (auto& r : sorted) {
        if (r.snap) {
            r.bounds = fitted(r.bounds, site);
        }
    }
    std::sort(sorted.begin(), sorted.end(), [](const Region& a, const Region& b) {
        return area(a.bounds) != area(b.bounds) ? area(a.bounds) > area(b.bounds) : a.id < b.id;
    });
    std::vector<Room> rooms;
    std::vector<Region> ancestors;
    for (auto r : sorted) {
        // Resolve inheritance from the smallest strictly enclosing authored region before depth-specific
        // organization.
        int enclosing = -1;
        for (size_t j = 0; j < ancestors.size(); ++j) {
            if (area(ancestors[j].bounds) > area(r.bounds) && contains(ancestors[j].bounds, r.bounds, 0)) {
                enclosing = int(j);
            }
        }
        if (r.layer.empty()) {
            r.layer = enclosing < 0 ? "gameplay" : ancestors[enclosing].layer;
        }
        if (r.purpose == "inherit") {
            r.purpose = enclosing < 0 ? "exterior" : ancestors[enclosing].purpose;
        }
        if (r.openness == "auto" && enclosing >= 0) {
            r.openness = ancestors[enclosing].openness;
        }
        constexpr std::string_view constraints[] = {"keep-open", "keep-empty",    "route",
                                                    "mechanism", "no-decoration", "no-vegetation"};
        if (std::find(std::begin(constraints), std::end(constraints), r.purpose) != std::end(constraints)) {
            r.reservationOnly = true;
            if (r.constraints.empty()) {
                r.constraints.push_back(r.purpose);
            }
        }
        auto has = [&](std::string_view key) {
            return std::find(r.constraints.begin(), r.constraints.end(), key) != r.constraints.end();
        };
        if (r.layer != "foreground" &&
            (has("keep-open") || has("keep-empty") ||
             (r.layer.starts_with("background") && (has("route") || has("mechanism"))))) {
            barriers.push_back({{r.id, r.bounds}, r.layer, has("keep-open"), true});
        }
        if ((has("route") || has("mechanism")) && r.layer == "gameplay") {
            plan.decisions.push_back({r.id, "gameplay-clearance", r.bounds});
        }
        if (r.reservationOnly) {
            continue;
        }
        ancestors.push_back(r);
        const auto b = r.bounds;
        auto issue = [&](std::string code) { plan.decisions.push_back({r.id, std::move(code), b}); };
        if (r.layer == "foreground") {
            issue("foreground-intent");
            continue;
        }
        if (b.right - b.left < 2 || b.bottom - b.top < 2) {
            issue("small-region");
            continue;
        }
        if (std::max({std::abs(b.left), std::abs(b.right), std::abs(b.top), std::abs(b.bottom)}) >= 1e6) {
            issue("room-range");
            continue;
        }
        const auto use = profile(r);
        if (std::any_of(r.constraints.begin(), r.constraints.end(), [&](const auto& c) {
                return std::find(std::begin(constraints), std::end(constraints), c) == std::end(constraints);
            })) {
            issue("unsupported-intent");
            continue;
        }
        constexpr std::string_view profiles[] = {"open",  "covered", "works",  "workshop", "storage",
                                                 "tower", "wing",    "atrium", "hall"};
        constexpr std::string_view openings[] = {"auto", "open", "covered", "semi-enclosed", "enclosed"};
        if (std::find(std::begin(profiles), std::end(profiles), use) == std::end(profiles) ||
            std::find(std::begin(openings), std::end(openings), r.openness) == std::end(openings) ||
            (r.layer != "background" && r.layer != "background-architecture" && r.layer != "gameplay")) {
            issue("unsupported-intent");
            continue;
        }
        Room room{r,     profile(r),
                  -1,    r.layer == "background" ? 2 : r.layer == "background-architecture" ? 1 : 0,
                  false, {}};
        for (size_t j = 0; j < rooms.size(); ++j) {
            auto& peer = rooms[j];
            if (peer.depth != room.depth || !overlaps(peer.mark.bounds, b, tolerance)) {
                continue;
            }
            if (contains(peer.mark.bounds, b) && !contains(b, peer.mark.bounds)) {
                room.parent = int(j);
                continue;
            }
            room.blocked = peer.blocked = true;
            plan.decisions.push_back({r.id, "overlap", b, peer.mark.id});
            plan.decisions.push_back({peer.mark.id, "overlap", peer.mark.bounds, r.id});
        }
        for (const auto& path : site.routes) {
            if (occupied(b, path.path.points)) {
                room.routes.push_back(&path);
            }
        }
        rooms.push_back(std::move(room));
    }
    return rooms;
}
bool joinable(const std::string& use) {
    return use == "workshop" || use == "storage" || use == "hall";
}
std::vector<Volume> volumesFor(std::vector<Room>& rooms, Plan& plan, std::vector<Barrier>& barriers) {
    std::vector<Volume> volumes;
    for (size_t i = 0; i < rooms.size(); ++i) {
        auto& r = rooms[i];
        auto b = r.mark.bounds;
        if (r.parent >= 0 && rooms[r.parent].blocked) {
            r.blocked = true;
        }
        if (r.profile == "open") {
            plan.decisions.push_back({r.mark.id, "open-sky", b});
            if (r.mark.purpose == "exterior" || r.mark.openness == "open") {
                barriers.push_back({{r.mark.id, b}, r.mark.layer, true});
            }
        }
        if (r.blocked || r.profile == "open") {
            continue;
        }
        if (r.profile == "atrium") {
            auto sky = b;
            double inset = (b.right - b.left) * .29;
            sky.left += inset;
            sky.right -= inset;
            barriers.push_back({{r.mark.id, sky}, r.mark.layer, true});
            plan.decisions.push_back({r.mark.id, "atrium-sky", sky});
        }
        if (r.parent >= 0 && rooms[r.parent].profile != "open") {
            auto& parent = rooms[r.parent];
            if (r.profile == "covered" ||
                (r.profile == parent.profile && r.mark.openness == parent.mark.openness)) {
                plan.decisions.push_back({r.mark.id, "common-volume", b, parent.mark.id});
            }
            continue;
        }
        Volume v{{i}, {}, i, b};
        // Touching side faces can share one roof only at matching floor and eave height.
        for (auto it = volumes.begin(); it != volumes.end();) {
            auto q = it->bounds;
            if (joinable(r.profile) && joinable(rooms[it->owner].profile) &&
                rooms[it->owner].depth == r.depth && std::abs(q.top - b.top) < tolerance &&
                std::abs(q.bottom - b.bottom) < tolerance &&
                (std::abs(q.right - b.left) < tolerance || std::abs(q.left - b.right) < tolerance)) {
                v.members.insert(v.members.end(), it->members.begin(), it->members.end());
                v.bounds.left = std::min(v.bounds.left, q.left);
                v.bounds.right = std::max(v.bounds.right, q.right);
                it = volumes.erase(it);
            } else {
                ++it;
            }
        }
        std::sort(v.members.begin(), v.members.end(),
                  [&](auto a, auto z) { return rooms[a].mark.bounds.left < rooms[z].mark.bounds.left; });
        v.owner = v.members.front();
        for (auto m : v.members) {
            if (rooms[m].profile == "hall") {
                v.owner = m;
                break;
            }
        }
        volumes.push_back(std::move(v));
    }
    for (size_t i = 0; i < rooms.size(); ++i) {
        const auto& r = rooms[i];
        if (r.parent < 0 || r.blocked || r.profile == "covered" || r.profile == "open" ||
            r.profile == "atrium") {
            continue;
        }
        if (r.profile == rooms[r.parent].profile && r.mark.openness == rooms[r.parent].mark.openness) {
            continue;
        }
        for (int p = r.parent; p >= 0; p = rooms[p].parent) {
            auto host = std::find_if(volumes.begin(), volumes.end(), [&](const Volume& v) {
                return std::find(v.members.begin(), v.members.end(), size_t(p)) != v.members.end();
            });
            if (host != volumes.end()) {
                host->children.push_back(i);
                break;
            }
        }
    }
    return volumes;
}
Id deckSeat(const Id& owner, const Id& route, double x) {
    char buffer[64];
    // The coordinate is part of a persisted JS JSON key. Use its decimal/exponent transition
    // and normalize negative zero and zero-padded C++ exponents.
    const bool scientific = x != 0 && std::abs(x) < 1e-6;
    auto [end, error] = std::to_chars(buffer, buffer + sizeof(buffer), x == 0 ? 0. : x,
                                      scientific ? std::chars_format::scientific : std::chars_format::fixed);
    if (error != std::errc{}) {
        throw std::runtime_error("Invalid deck seat coordinate");
    }
    auto id = compositeId({owner, route});
    id.pop_back();
    id += u',';
    std::string coordinate(buffer, end);
    if (scientific) {
        const auto digits = coordinate.find('e') + 2;
        while (coordinate[digits] == '0' && digits + 1 < coordinate.size()) {
            coordinate.erase(digits, 1);
        }
    }
    id.append(coordinate.begin(), coordinate.end());
    return id + u']';
}
void assemble(const Volume& v, const std::vector<Room>& rooms, const Site& site,
              const std::vector<Barrier>& barriers, Plan& plan, Assembly& out, const Assembly* previous,
              Timings& times) {

    const auto& owner = rooms[v.owner];
    const auto b = v.bounds;
    const auto id = owner.mark.id;
    auto why = [&](std::string reason, Bounds bounds, Id source = {}) {
        plan.decisions.push_back({id, std::move(reason), bounds, std::move(source)});
    };
    std::vector<Mount> mounts;
    for (auto a : site.mounts) {
        if (within(a.position.x, b.left, b.right) && within(a.position.y, b.top + 1, b.bottom + .4)) {
            mounts.push_back(a);
        }
    }
    std::map<Id, Id> receivers;
    if (mounts.empty()) {
        for (const auto& route : site.routes) {
            const auto& p = route.path;
            double l = std::max(b.left, p.points.front().x), r = std::min(b.right, p.points.back().x);
            if (r - l < 1) {
                continue;
            }
            for (double x : {l + .35, r - .35}) {
                double y = heightAt(p.points, x);
                if (std::abs(y - b.bottom) < .8) {
                    auto seat = deckSeat(id, p.id, x);
                    mounts.push_back({seat, {x, y}});
                    receivers[seat] = p.id;
                }
            }
        }
    }
    std::vector<std::pair<double, double>> spans{{b.left, b.right}};
    if (owner.profile == "atrium") {
        double e = (b.right - b.left) * .29;
        spans = {{b.left, b.left + e}, {b.right - e, b.right}};
    }
    if (owner.profile == "tower" || owner.profile == "wing") {
        const Route* crown = nullptr;
        double high = INFINITY;
        for (auto* route : owner.routes) {
            double y = INFINITY;
            for (auto p : route->path.points) {
                y = std::min(y, p.y);
            }
            if (y < high || (y == high && crown && route->path.id < crown->path.id)) {
                crown = route;
                high = y;
            }
        }
        if (!crown) {
            why("no-occupied-span", b);
            return;
        }
        double l = std::max(b.left, crown->path.points.front().x - .45),
               r = std::min(b.right, crown->path.points.back().x + .45);
        spans = {{l, r}};
        if (l - b.left > .05) {
            why("cantilever-open", {b.left, l, b.top, b.bottom});
        }
        if (b.right - r > .05) {
            why("cantilever-open", {r, b.right, b.top, b.bottom});
        }
    }
    const double firstSpan = spans.front().first;
    std::vector<organic::Reservation> cuts;
    std::map<Id, size_t> cutIndices;
    auto addCut = [&](organic::Reservation cut) {
        // Authored regions can extend beyond the structural solver's domain. Intersect their
        // reservation with that domain before handing it to the versioned roof generator.
        const double limit = std::nextafter(1e6, 0.);
        cut.bounds.left = std::max(cut.bounds.left, -limit);
        cut.bounds.right = std::min(cut.bounds.right, limit);
        cut.bounds.top = std::max(cut.bounds.top, -limit);
        cut.bounds.bottom = std::min(cut.bounds.bottom, limit);
        auto [entry, inserted] = cutIndices.try_emplace(cut.id, cuts.size());
        if (inserted) {
            cuts.push_back(std::move(cut));
        } else {
            cuts[entry->second] = std::move(cut);
        }
    };
    // One region may both request open sky and explicitly reserve the route. The explicit
    // reservation replaces the implicit one at its original ordered position, as in the source Map.
    for (bool explicitConstraint : {false, true}) {
        for (const auto& barrier : barriers) {
            if (barrier.explicitConstraint != explicitConstraint) {
                continue;
            }
            if (barrier.sky && barrier.layer != "gameplay" && barrier.layer != owner.mark.layer) {
                continue;
            }
            if (!barrier.explicitConstraint && std::any_of(v.members.begin(), v.members.end(), [&](auto m) {
                    return rooms[m].mark.id == barrier.space.id ||
                           (barrier.sky && rooms[m].mark.openness == "enclosed" &&
                            contains(barrier.space.bounds, rooms[m].mark.bounds));
                })) {
                continue;
            }
            auto cut = barrier.space;
            if (barrier.sky) {
                cut.bounds.top = -999999.999;
            }
            addCut(std::move(cut));
        }
    }
    for (const auto& cut : site.barriers) {
        addCut(cut);
    }
    std::erase_if(cuts, [&](const auto& cut) { return !overlaps(b, cut.bounds); });
    if (cuts.size() > 80) {
        why("organic-budget", b);
        return;
    }
    for (const auto& cut : cuts) {
        std::vector<std::pair<double, double>> next;
        for (auto [l, r] : spans) {
            if (std::min(r, cut.bounds.left - 1.5) - l >= 2) {
                next.emplace_back(l, std::min(r, cut.bounds.left - 1.5));
            }
            if (r - std::max(l, cut.bounds.right + 1.5) >= 2) {
                next.emplace_back(std::max(l, cut.bounds.right + 1.5), r);
            }
        }
        spans.swap(next);
        why("reservation", cut.bounds, cut.id);
    }
    // Split long roof runs at midpoints of actual bearing stations, leaving room for casting returns.
    std::vector<std::pair<double, double>> sections;
    for (auto [l, r] : spans) {
        std::set<double> xs;
        for (const auto& m : mounts) {
            if (within(m.position.x, l, r)) {
                xs.insert(m.position.x);
            }
        }
        while (r - l > 100) {
            double seam = l;
            for (auto it = xs.begin(); it != xs.end() && std::next(it) != xs.end(); ++it) {
                double x = (*it + *std::next(it)) / 2;
                if (x > l + 2 && x <= l + 96) {
                    seam = x;
                }
            }
            if (seam == l) {
                break;
            }
            sections.emplace_back(l, seam);
            l = seam;
        }
        sections.emplace_back(l, r);
    }
    std::set<Id> deckRoots;
    for (auto m : v.members) {
        for (auto* p : rooms[m].routes) {
            deckRoots.insert(p->roots.begin(), p->roots.end());
        }
    }
    for (const auto& sectionBounds : sections) {
        const double l = sectionBounds.first, r = sectionBounds.second;
        std::vector<Mount> local, shared;
        for (const auto& a : mounts) {
            if (within(a.position.x, l, r)) {
                local.push_back(a);
                if (deckRoots.contains(a.id)) {
                    shared.push_back(a);
                }
            }
        }
        if (local.empty() || r - l > 100) {
            why(local.empty() ? "no-anchor" : "span", b);
            continue;
        }
        Id section = u"0";
        auto cut = std::find_if(cuts.begin(), cuts.end(),
                                [&](auto& c) { return std::abs(c.bounds.right + 1.5 - l) < .001; });
        if (cut != cuts.end()) {
            section = compositeId({u"nakon", cut->id});
        } else if (owner.profile == "atrium" && l > (b.left + b.right) / 2) {
            section = u"\"istočno krilo\"";
        } else if (l > firstSpan + .001) {
            section =
                compositeId({u"raspon", std::min_element(local.begin(), local.end(), [](auto& a, auto& z) {
                                            return a.position.x < z.position.x;
                                        })->id});
        }
        auto buildingId = compositeId({id});
        buildingId.pop_back();
        buildingId += u"," + section + u"]";
        auto roof = roofLine(b, l, r, owner.profile, variation(site.seed, id, u"roof"));
        if (local.size() > 80 || r - l < .025 ||
            std::adjacent_find(
                roof.begin(), roof.end(), [](auto a, auto z) { return z.x - a.x < .025; }) != roof.end()) {
            why("span", b);
            continue;
        }
        organic::Input input{site.seed, {{u"Krov " + buildingId, roof}}, local, cuts};
        std::shared_ptr<const organic::Structure> frame;
        if (!shared.empty() && shared.size() < local.size()) {
            input.anchors = shared;
            frame = roofFrame(input, previous, out, times);
        }
        if (!frame || frame->built.empty()) {
            input.anchors = local;
            frame = roofFrame(input, previous, out, times);
        }
        if (frame->built.empty()) {
            why(frame->decisions.front().rejection, b);
            continue;
        }
        Building h;
        h.id = buildingId;
        h.owner = id;
        h.roof = roof;
        h.frame = frame;
        const auto& used = frame->decisions.front().anchors;
        for (auto a : local) {
            if (std::find(used.begin(), used.end(), a.id) != used.end()) {
                if (receivers.contains(a.id)) {
                    h.deckReceivers.emplace(a.id, receivers.at(a.id));
                }
                h.roots.push_back(a);
            }
        }
        std::sort(h.roots.begin(), h.roots.end(),
                  [](auto& a, auto& z) { return a.position.x < z.position.x; });
        h.floor = {{l, h.roots.front().position.y}};
        for (auto& a : h.roots) {
            if (a.position.x > l && a.position.x < r) {
                h.floor.push_back(a.position);
            }
        }
        h.floor.push_back({r, h.roots.back().position.y});
        double low = -INFINITY, high = INFINITY;
        for (auto& a : h.roots) {
            low = std::max(low, a.position.y);
            high = std::min(high, a.position.y);
        }
        h.bounds = {l - 1.2, r + 1.2, b.top - .55, low + .45};
        for (auto& part : frame->parts) {
            for (auto p : part.outline) {
                h.bounds.left = std::min(h.bounds.left, p.x - .32);
                h.bounds.right = std::max(h.bounds.right, p.x + .32);
                h.bounds.top = std::min(h.bounds.top, p.y - .32);
                h.bounds.bottom = std::max(h.bounds.bottom, p.y + .32);
            }
        }
        auto conflict =
            std::find_if(cuts.begin(), cuts.end(), [&](auto& c) { return overlaps(h.bounds, c.bounds); });
        if (conflict != cuts.end()) {
            why("reserved-envelope", h.bounds, conflict->id);
            continue;
        }
        h.eye = {(l + r) / 2, high - .6};
        // As deep as a room; a building nested in another's region stands behind it, a layer further back.
        h.frameDepth = 1.25 + owner.depth * 5;
        h.wallDepth = roomDepthM + owner.depth * 5;
        auto fillStart = Clock::now();
        populate(h, v, rooms, site, plan.decisions);
        times.infillMs += elapsed(fillStart);
        plan.buildings.push_back(std::move(h));
        why("built", b);
    }
}
} // namespace
WorldPoint projectBehind(WorldPoint p, WorldPoint eye, double depth) {
    const auto scale = 27 / (27 + depth);
    return {eye.x + (p.x - eye.x) * scale, eye.y + (p.y - eye.y) * scale};
}
Assembly organize(Site site, const Assembly* previous, Timings& times) {
    Assembly out;
    auto plan = std::make_shared<Plan>();
    auto started = Clock::now();
    std::vector<Barrier> barriers;
    // Historical region records retain their locked generator. New rooms contribute complete
    // occupied volumes after legacy mounting and sightline decisions have been resolved.
    std::vector<Region> envelopes;
    for (const auto& region : site.regions) {
        if (region.envelope) {
            envelopes.push_back(region);
        }
    }
    // A framed region on the gameplay plane owns the space of a room only by enclosing it. One drawn
    // over part of a room, or inside it, would take the room's space away: the room keeps it, and the
    // framed region is not built.
    auto gameplay = [](const Region& r) { return r.layer.empty() || r.layer == "gameplay"; };
    auto displaces = [&](const Region& framed) {
        constexpr std::string_view reservations[] = {"keep-open", "keep-empty",    "route",
                                                     "mechanism", "no-decoration", "no-vegetation"};
        if (!gameplay(framed) || std::ranges::find(reservations, framed.purpose) != std::end(reservations)) {
            return false;
        }
        const auto room = std::ranges::find_if(envelopes, [&](const Region& r) {
            return gameplay(r) && !r.reservationOnly && r.purpose != "exterior" &&
                   overlaps(framed.bounds, r.bounds, tolerance) && !contains(framed.bounds, r.bounds);
        });
        if (room != envelopes.end()) {
            plan->decisions.push_back({framed.id, "room-owns-space", framed.bounds, room->id});
        }
        return room != envelopes.end();
    };
    std::erase_if(site.regions, [&](const Region& r) { return !r.envelope && displaces(r); });
    auto originalRegions = std::move(site.regions);
    for (const auto& region : originalRegions) {
        if (!region.envelope) {
            site.regions.push_back(region);
        }
    }
    auto rooms = classify(site, *plan, barriers);
    times.spatialMs += elapsed(started);
    started = Clock::now();
    auto volumes = volumesFor(rooms, *plan, barriers);
    for (const auto& room : rooms) {
        Space space{room.mark.id,     room.parent < 0 ? Id{} : rooms[room.parent].mark.id,
                    room.mark.bounds, room.profile,
                    room.mark.layer,  {},
                    room.blocked};
        for (const auto* route : room.routes) {
            space.routes.push_back(route->path.id);
        }
        plan->spaces.push_back(std::move(space));
        if (!room.blocked && room.profile != "open") {
            for (auto route : room.routes) {
                plan->occupiedRoutes.push_back(route->path.id);
            }
        }
    }
    times.organizationMs += elapsed(started);
    for (const auto& v : volumes) {
        const double frame = times.frameMs, fill = times.infillMs;
        started = Clock::now();
        assemble(v, rooms, site, barriers, *plan, out, previous, times);
        times.attachmentMs += elapsed(started) - (times.frameMs - frame) - (times.infillMs - fill);
    }
    started = Clock::now();
    // A real built plane behind a window can provide borrowed light. Camera position is irrelevant.
    std::sort(plan->buildings.begin(), plan->buildings.end(), [](const auto& a, const auto& b) {
        return a.frameDepth != b.frameDepth ? a.frameDepth > b.frameDepth : a.id < b.id;
    });
    for (auto& h : plan->buildings) {
        for (auto& p : h.panels) {
            if (p.target != u"exterior" || p.rim.empty()) {
                continue;
            }
            double x = (p.rim.back().x + p.rim[p.rim.size() - 2].x) / 2,
                   y = (std::min_element(p.rim.begin(), p.rim.end(), [](auto a, auto z) { return a.y < z.y; })
                            ->y +
                        p.rim.back().y) /
                       2;
            for (auto it = plan->buildings.rbegin(); it != plan->buildings.rend(); ++it) {
                if (it->frameDepth <= p.depth || !within(x, it->roof.front().x, it->roof.back().x) ||
                    !within(y, heightAt(it->roof, x), heightAt(it->floor, x))) {
                    continue;
                }
                p.target = it->owner;
                for (const auto& f : it->panels) {
                    if (within(x, f.outline.front().x, f.outline[f.outline.size() / 2 - 1].x)) {
                        p.target = f.room;
                        break;
                    }
                }
                if (p.reason == "daylight") {
                    p.reason = "adjacent-light";
                    for (auto& d : plan->decisions) {
                        if (d.field == p.id) {
                            d.reason = p.reason;
                        }
                    }
                }
                break;
            }
        }
    }
    for (const auto& v : volumes) {
        bool built = std::any_of(plan->buildings.begin(), plan->buildings.end(),
                                 [&](auto& h) { return h.owner == rooms[v.owner].mark.id; });
        for (auto m : v.members) {
            if (m != v.owner) {
                std::string reason = "common-volume";
                if (!built) {
                    reason = "no-infill";
                    for (auto& d : plan->decisions) {
                        if (d.owner == rooms[v.owner].mark.id &&
                            (d.reason == "no-anchor" || d.reason == "span" ||
                             d.reason == "reserved-envelope" || d.reason == "organic-budget")) {
                            reason = d.reason;
                            break;
                        }
                    }
                }
                plan->decisions.push_back(
                    {rooms[m].mark.id, reason, rooms[m].mark.bounds, rooms[v.owner].mark.id});
            }
        }
        for (auto m : v.children) {
            if (std::none_of(plan->decisions.begin(), plan->decisions.end(), [&](auto& d) {
                    return d.owner == rooms[m].mark.id && d.reason == "mounted-partition";
                })) {
                plan->decisions.push_back({rooms[m].mark.id, "no-partition-seat", rooms[m].mark.bounds,
                                           rooms[rooms[m].parent].mark.id});
            }
        }
    }
    for (const auto& correction : site.fields) {
        const bool open = correction.second == "open" &&
                          std::any_of(plan->decisions.begin(), plan->decisions.end(), [&](const auto& d) {
                              return d.field == correction.first && d.reason == "covered-sides";
                          });
        if (!open && std::none_of(plan->buildings.begin(), plan->buildings.end(), [&](auto& h) {
                return std::any_of(h.panels.begin(), h.panels.end(), [&](auto& p) {
                    return p.id == correction.first && p.role == correction.second;
                });
            })) {
            plan->decisions.push_back({correction.first, "unresolved", {}});
        }
    }
    for (const auto& record : site.choices) {
        const auto& field = record.first;
        const auto& choice = record.second;
        const bool applied = std::any_of(plan->decisions.begin(), plan->decisions.end(), [&](const auto& d) {
            if (d.field != field || d.alternatives.empty()) {
                return false;
            }
            if (choice.suppressOpening) {
                return d.reason == "suppressed-opening";
            }
            if (!choice.lockedRole.empty()) {
                return d.reason == "locked-role" ||
                       (choice.lockedRole == "open" && d.reason == "covered-sides");
            }
            return d.reason != "no-infill";
        });
        if (!applied) {
            plan->decisions.push_back({field, "unresolved", {}});
        }
    }
    connectBuildings(*plan, site);
    site.regions = std::move(originalRegions);
    planEnclosures(site, envelopes, *plan);
    times.boundaryMs += elapsed(started);
    // The Full HD two-plane benchmark measured two facade uploads on a one-field edit. Retain the
    // render identity of untouched envelopes even when a shared boundary or sightline groups their plans.
    for (auto& b : plan->buildings) {
        if (!b.shell.empty()) {
            const Building* old = nullptr;
            if (previous) {
                auto found = std::ranges::find(previous->plan->buildings, b.id, &Building::id);
                if (found != previous->plan->buildings.end() && !found->shell.empty() &&
                    found->bounds == b.bounds) {
                    old = &*found;
                }
            }
            // A window edit changes only the rear mesh; a depth edit changes both, as the faces running
            // back from the front pieces follow it. Compare just the ordered pieces each plane draws.
            auto unchanged = [&](bool physical) {
                auto plane = std::views::filter(
                    [physical](const auto& p) { return p.properties.physical == physical; });
                return old && std::ranges::equal(b.shell | plane, old->shell | plane);
            };
            b.meshIdentity = unchanged(true) ? old->meshIdentity : std::make_shared<const int>(0);
            // The rear sheet of a dug room is opaque, so digging in or out redraws it. The rear plane
            // also draws the doorways.
            b.rearIdentity = unchanged(false) && b.wallDepth == old->wallDepth &&
                                     b.doorways == old->doorways && b.seamPitchM == old->seamPitchM &&
                                     b.excavation.has_value() == old->excavation.has_value()
                                 ? old->rearIdentity
                                 : std::make_shared<const int>(0);
            continue;
        }
        if (previous) {
            const auto& old = previous->plan->buildings;
            auto match = std::find_if(old.begin(), old.end(), [&](const auto& prior) {
                return prior.id == b.id && prior.frame == b.frame && prior.panels == b.panels &&
                       prior.dividers == b.dividers && prior.entrances == b.entrances &&
                       prior.frameDepth == b.frameDepth && prior.wallDepth == b.wallDepth &&
                       prior.eye == b.eye && prior.shell == b.shell && prior.bounds == b.bounds;
            });
            if (match != old.end()) {
                b.meshIdentity = match->meshIdentity;
            }
        }
        if (!b.meshIdentity) {
            b.meshIdentity = std::make_shared<const int>(0);
        }
    }
    out.input = std::move(site);
    out.plan = std::move(plan);
    return out;
}
} // namespace prkos::architecture
