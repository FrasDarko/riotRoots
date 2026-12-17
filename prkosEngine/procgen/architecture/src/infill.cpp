#include "organization.hpp"
#include <numbers>
#include <set>

namespace prkos::architecture {
namespace {
struct Axis {
    double x;
    Id root;
    double top{}, bottom{};
};

void opening(Panel& panel, double left, double right, double top, double bottom, const std::string& purpose,
             double noise) {
    // The outer rim and inset seat share their sampling. Their paired points form a continuous reveal.
    const double width = right - left, height = bottom - top, cx = (left + right) / 2,
                 cy = (top + bottom) / 2;
    const bool arched = purpose == "hall" || purpose == "atrium" || purpose == "wing";
    if (arched) {
        const double rise = std::min(width * .46, height * .38),
                     skew = purpose == "wing" ? .24 * width * (noise - .5) : 0;
        for (int i = 0; i <= 24; ++i) {
            const auto angle = i * std::numbers::pi / 24;
            panel.rim.push_back({cx - width * .5 * std::cos(angle) + skew * std::sin(angle),
                                 top + rise - rise * std::sin(angle)});
        }
    } else {
        panel.rim = {{left, top}, {right, top}};
    }
    panel.rim.push_back({right, bottom});
    panel.rim.push_back({left, bottom});
    const double inset = std::min({.23, width * .07, height * .07});
    for (auto p : panel.rim) {
        panel.seat.push_back(
            {cx + (p.x - cx) * (1 - 2 * inset / width), cy + (p.y - cy) * (1 - 2 * inset / height)});
    }
    panel.recess = .48 + .6 * noise;
}

void selectField(Building& building, const Volume& volume, const Room& room, const Site& site,
                 const Axis& left, const Axis& right, const Id& mount, const Id& target,
                 const std::vector<Id>& roots, bool partition, double apron,
                 std::vector<Decision>& decisions) {
    const double gap = right.x - left.x, mid = (left.x + right.x) / 2;
    std::vector<double> xs{left.x};
    for (auto p : building.roof) {
        if (p.x > left.x && p.x < right.x) {
            xs.push_back(p.x);
        }
    }
    xs.push_back(right.x);
    Panel panel;
    double top = -INFINITY, base = INFINITY;
    Bounds bounds{left.x, right.x, INFINITY, -INFINITY};
    for (auto x : xs) {
        double y = partition ? room.mark.bounds.top : heightAt(building.roof, x);
        panel.outline.push_back({x, y});
        top = std::max(top, y);
        bounds.top = std::min(bounds.top, y);
    }
    for (auto it = xs.rbegin(); it != xs.rend(); ++it) {
        double y = partition ? room.mark.bounds.bottom : std::min(heightAt(building.floor, *it), apron);
        panel.outline.push_back({*it, y});
        base = std::min(base, y);
        bounds.bottom = std::max(bounds.bottom, y);
    }
    double height = base - top;
    if (height <= .3 || gap < .4) {
        return;
    }
    // Field identity uses room, roof section and the actual bounding axes. Browser-era key strings are
    // part of the serialized correction format, including its nested JSON array.
    Id roomSection = compositeId({room.mark.id});
    roomSection.pop_back();
    roomSection += building.id.substr(compositeId({building.owner}).size() - 1);
    panel.id = compositeId({roomSection, left.root, right.root});
    const auto correction = site.fields.find(panel.id);
    const auto local = site.choices.find(panel.id);
    const FieldChoice automatic{};
    const auto& choice = local == site.choices.end() ? automatic : local->second;
    std::string requested = correction == site.fields.end() ? "" : correction->second;
    if (!choice.lockedRole.empty()) {
        requested = choice.lockedRole;
    }
    if (choice.suppressOpening) {
        requested = "solid";
    }
    const auto entrances = partition ? room.mark.bounds : volume.bounds;
    const Route* crossing = nullptr;
    for (const auto* route : room.routes) {
        const auto& points = route->path.points;
        for (double x : {entrances.left, entrances.right}) {
            if (x >= left.x && x <= right.x && points.front().x < x && points.back().x > x) {
                double y = heightAt(points, x);
                if (y > top + 2.15 && y <= base) {
                    crossing = route;
                    break;
                }
            }
        }
        if (crossing) {
            break;
        }
    }
    const bool light = gap >= 2.1 && height >= 3.2, covered = room.profile == "covered";
    panel.daylightEligible = light;
    panel.crossing = crossing != nullptr;
    int best = -1;
    Decision evidence{room.mark.id, {}, bounds, mount, panel.id};
    evidence.optionalOpening = !covered && light && !crossing;
    const bool forced = !requested.empty();
    auto offer = [&](std::string_view role, std::string_view reason, bool eligible, bool automaticRole,
                     int score) {
        if (!eligible) {
            return;
        }
        evidence.alternatives.emplace_back(role);
        if ((forced ? requested == role : automaticRole) && score > best) {
            panel.role = role;
            panel.reason = reason;
            best = score;
        }
    };
    // Preserve the automatic score ordering. A crossing with a usable threshold must remain open;
    // an explicit correction can never wall it off. Covered sides carry no wall or glass.
    const bool mandatoryPortal = light && crossing && !covered;
    offer("open", "covered-sides", covered, true, 10);
    offer("solid", partition ? "interior-divider" : "weather-wall", !covered && !mandatoryPortal, true,
          room.profile == "storage" ? 9 : 3);
    offer("glass", partition ? "borrowed-light" : "daylight", !covered && light && !mandatoryPortal, true,
          room.profile == "storage" ? 2 : 8);
    offer("portal", partition ? "interior-access" : "route-access", !covered && light, crossing, 10);
    offer("niche", "author-field", !covered && light && !mandatoryPortal, false, 10);
    if (choice.suppressOpening && !evidence.optionalOpening) {
        best = -1;
    }
    if (choice.variation && (panel.role == "solid" || panel.role == "open") && best >= 0) {
        decisions.push_back({room.mark.id, "variation-inactive", bounds, mount, panel.id});
    }
    if (best < 0 || panel.role == "open") {
        evidence.reason = best >= 0         ? "covered-sides"
                          : covered         ? "protected-open-side"
                          : mandatoryPortal ? "protected-crossing"
                                            : "no-infill";
        decisions.push_back(std::move(evidence));
        return;
    }
    panel.room = room.mark.id;
    panel.mount = mount;
    panel.roots = roots;
    panel.target = panel.role == "niche" ? room.mark.id : target;
    panel.depth = partition ? building.frameDepth + .65 : building.wallDepth;
    if (forced) {
        panel.reason = choice.suppressOpening       ? "suppressed-opening"
                       : !choice.lockedRole.empty() ? "locked-role"
                                                    : "author-field";
    }
    if (panel.role != "solid") {
        const bool portal = panel.role == "portal";
        const double inset = std::min(.72, gap * .16);
        const double width = portal ? std::min(3.2, gap - 2 * inset) : gap - 2 * inset;
        double center = mid;
        if (crossing && portal) {
            center = mid < (room.mark.bounds.left + room.mark.bounds.right) / 2 ? left.x + inset + width / 2
                                                                                : right.x - inset - width / 2;
        }
        double threshold = crossing ? heightAt(crossing->path.points, center) : base - .2;
        double sill = portal                    ? std::min(base, std::max(top + 2, threshold))
                      : room.profile == "tower" ? base - .55
                                                : top + height * (room.profile == "hall" ? .79 : .73);
        double head = portal ? std::max(top + .28, sill - 2.55) : top + std::min(1.05, height * .15);
        opening(panel, center - width / 2, center + width / 2, head, sill, room.profile,
                variation(choice.variation.value_or(site.seed), building.owner, panel.id));
    }
    evidence.reason = panel.reason;
    decisions.push_back(std::move(evidence));
    building.panels.push_back(std::move(panel));
}
} // namespace

void populate(Building& building, const Volume& volume, const std::vector<Room>& rooms, const Site& site,
              std::vector<Decision>& decisions) {
    const auto left = building.roof.front().x, right = building.roof.back().x;
    const auto& roofId = building.frame->built.front();
    std::vector<Id> roots;
    for (const auto& a : building.roots) {
        auto receiver = building.deckReceivers.find(a.id);
        roots.push_back(receiver == building.deckReceivers.end() ? a.id : receiver->second);
    }
    std::vector<Axis> trunks;
    for (const auto& part : building.frame->parts) {
        if (part.kind != "trunk" || part.guide.empty()) {
            continue;
        }
        double x = part.guide.front().x;
        auto root = std::find_if(building.roots.begin(), building.roots.end(),
                                 [&](const auto& a) { return std::abs(x - a.position.x) < .001; });
        if (root == building.roots.end()) {
            continue;
        }
        auto [top, bottom] = std::minmax_element(part.guide.begin(), part.guide.end(),
                                                 [](auto a, auto b) { return a.y < b.y; });
        trunks.push_back({x, root->id, top->y, bottom->y});
    }
    std::sort(trunks.begin(), trunks.end(), [](const auto& a, const auto& b) { return a.x < b.x; });
    std::set<Id> mounted;
    for (auto index : volume.members) {
        const auto& room = rooms[index];
        mounted.insert(room.mark.id);
        double l = std::max(left, room.mark.bounds.left), r = std::min(right, room.mark.bounds.right);
        if (r - l < 1) {
            continue;
        }
        std::vector<Axis> axes{{l, u"lijevi rub"}};
        for (auto& axis : trunks) {
            if (axis.x > l + 1.5 && axis.x < r - 1.5) {
                axes.push_back(axis);
            }
        }
        if (room.profile == "works" && axes.size() == 1) {
            axes.push_back({(l + r) / 2, u"granica radnog boka"});
        }
        axes.push_back({r, u"desni rub"});
        size_t count = 0;
        for (const auto* route : room.routes) {
            count += route->path.points.size();
        }
        double centroid = 0;
        for (const auto* route : room.routes) {
            for (auto p : route->path.points) {
                centroid += p.x / count;
            }
        }
        const bool closedLeft = room.routes.empty() || centroid <= (l + r) / 2;
        // Tall halls span intermediate columns. Service spaces expose the side away from their landings.
        for (size_t i = 0; i + 1 < axes.size();) {
            size_t j = std::min(axes.size() - 1,
                                i + ((room.profile == "hall" || room.profile == "storage") ? 2 : 1));
            auto& a = axes[i];
            auto& z = axes[j];
            double mid = (a.x + z.x) / 2;
            if (room.profile == "works" && (closedLeft ? mid > (l + r) / 2 : mid < (l + r) / 2)) {
                auto bounds = room.mark.bounds;
                bounds.left = a.x;
                bounds.right = z.x;
                decisions.push_back({room.mark.id, "service-front", bounds});
            } else {
                std::vector<double> landings;
                for (auto* route : room.routes) {
                    if (mid >= route->path.points.front().x && mid <= route->path.points.back().x) {
                        landings.push_back(heightAt(route->path.points, mid));
                    }
                }
                std::sort(landings.begin(), landings.end());
                double apron = INFINITY;
                if (!landings.empty() && (room.profile == "tower" || room.profile == "wing")) {
                    apron = landings[room.profile == "tower" ? std::min<size_t>(1, landings.size() - 1) : 0] +
                            .72;
                }
                selectField(building, volume, room, site, a, z, roofId, u"exterior", roots, false, apron,
                            decisions);
                if (std::isfinite(apron)) {
                    double floor = heightAt(building.floor, mid);
                    decisions.push_back(
                        {room.mark.id, "cantilever-open", {a.x, z.x, std::min(apron, floor), floor}});
                }
            }
            i = j;
        }
    }
    // A shared boundary hangs once. Its bottom stops 2.1 m above the highest crossing landing.
    for (size_t i = 1; i < volume.members.size(); ++i) {
        auto& prev = rooms[volume.members[i - 1]].mark;
        auto& room = rooms[volume.members[i]].mark;
        double x = room.bounds.left;
        if (x <= left || x >= right) {
            continue;
        }
        double top = heightAt(building.roof, x), floor = heightAt(building.floor, x), bottom = floor;
        for (auto& route : site.routes) {
            if (route.path.points.front().x < x && route.path.points.back().x > x) {
                double y = heightAt(route.path.points, x);
                if (y >= top && y <= floor) {
                    bottom = std::min(bottom, y - 2.1);
                }
            }
        }
        decisions.push_back({prev.id, "shared-boundary", {x, x, top, floor}, room.id});
        decisions.push_back({room.id, "shared-boundary", {x, x, top, floor}, prev.id});
        if (bottom > top + .2) {
            building.dividers.push_back(
                {compositeId({prev.id, room.id, u"granica"}), {roofId}, {x, top}, {x, bottom}});
        }
    }
    for (auto index : volume.children) {
        const auto& room = rooms[index];
        int parent = room.parent;
        while (parent >= 0 && !mounted.contains(rooms[parent].mark.id) &&
               std::any_of(decisions.begin(), decisions.end(), [&](auto& d) {
                   return d.owner == rooms[parent].mark.id && d.reason == "common-volume";
               })) {
            parent = rooms[parent].parent;
        }
        if (parent < 0 || !mounted.contains(rooms[parent].mark.id)) {
            continue;
        }
        const auto b = room.mark.bounds;
        std::vector<Axis> ends;
        for (auto& t : trunks) {
            if (t.x >= b.left && t.x <= b.right && t.top <= b.top && t.bottom >= b.bottom - .1) {
                ends.push_back(t);
            }
        }
        if (ends.size() < 2) {
            continue;
        }
        const auto& a = ends.front();
        const auto& z = ends.back();
        Id mount = compositeId({u"prečka", room.mark.id, a.root, z.root});
        building.dividers.push_back({mount, {a.root, z.root}, {a.x, b.top}, {z.x, b.top}});
        selectField(building, volume, room, site, a, z, mount, rooms[room.parent].mark.id, {a.root, z.root},
                    true, INFINITY, decisions);
        mounted.insert(room.mark.id);
        decisions.push_back(
            {room.mark.id, "mounted-partition", {a.x, z.x, b.top, b.bottom}, rooms[room.parent].mark.id});
    }
}

const char* explanation(std::string_view reason) {
    static constexpr std::pair<std::string_view, const char*> explanations[] = {
        {"room-rear-clearance", "A protected rear volume keeps the optical wall clear."},
        {"room-rock-conflict", "The room overlaps solid ground that could not be dug out."},
        {"room-excavation", "The room is dug into the ground. The rock under its floor carries it."},
        {"room-shape-limited",
         "The ground beside or above the room keeps its shell closer to the drawn space."},
        {"room-no-entrance", "Neither this room nor a room it opens into has a side a doorway could open "
                             "from. Clear one side, or give it an opening."},
        {"room-plane", "A physical room requires the gameplay plane. Adjust rear optical depth separately."},
        {"room-existing-enclosure", "A built historical enclosure owns the same gameplay space. Move this "
                                    "room or place the historical region on a rear layer."},
        {"room-owns-space", "A room already owns this gameplay space. A framed region only takes a room's "
                            "space by enclosing all of it: move it off the room, or draw a room instead."},
        {"room-profile-conflict",
         "The boundary coordinates do not meet at a usable enclosure. Adjust the shape or release its lock."},
        {"room-floor-reuse",
         "This confirmed authored surface supplies the floor at its exact walking coordinates."},
        {"room-roof-reuse",
         "The existing upper platform is the roof. Its authored walking line remains continuous."},
        {"room-no-bearing", "The proposed room needs clear headroom and confirmed bearings under its floor."},
        {"room-opening-unavailable",
         "The fitted boundary has no eligible interval for the requested aperture."},
        {"room-absent-side", "The selected frontage has no physical wall along this side."},
        {"room-cast-limited",
         "A neighbouring solid, opening or protected approach limits relief on this wall."},
        {"room-cast-wall",
         "The remaining bearing interval carries a cast return or a confirmed platform heel."},
        {"room-bearing", "The continuous floor transfers the room load to this confirmed receiver."},
        {"room-clearance", "This common boundary leaves a measured opening to the named room or route."},
        {"gameplay-clearance",
         "Access is reserved on the gameplay plane. Supported architecture on deeper planes is permitted."},
        {"open-sky", "No enclosing function occupies this span. It stays exposed to the sky."},
        {"atrium-sky", "The middle of the atrium is reserved for open sky."},
        {"built", "The secondary roof has a verified load path to the listed physical bearings."},
        {"overlap", "Same-depth regions overlap without a unique enclosing owner."},
        {"common-volume", "The enclosing or adjacent room already supplies this roof."},
        {"mounted-partition", "Two full-height bearing columns support this internal partition."},
        {"no-partition-seat", "Two suitable columns were unavailable for the nested partition."},
        {"shared-boundary", "The adjoining rooms share one hanging boundary with crossing headroom."},
        {"covered-sides", "Only a roof is needed to shelter this passage."},
        {"cantilever-open", "The upper landing bounds the occupied crown. The remaining span stays open."},
        {"no-occupied-span", "No occupied upper landing defines a supported crown."},
        {"service-front", "The service side away from the occupied landings stays open."},
        {"daylight", "A supported field has sufficient width and height for external daylight."},
        {"adjacent-light", "The opening faces another built architectural plane."},
        {"borrowed-light", "The internal partition admits light from the enclosing room."},
        {"interior-access", "A crossing landing meets this partition entrance."},
        {"route-access", "A crossing gameplay landing supplies the entrance threshold."},
        {"weather-wall", "An enclosed field needs a supported weather wall."},
        {"interior-divider", "The interior function requires a solid field."},
        {"author-field", "An authored field correction selected an eligible supported treatment."},
        {"reservation", "The authored reservation excludes the overlapping roof span."},
        {"reserved-envelope", "The supported casting envelope would intrude into a reservation."},
        {"reserved-support", "The load path or its casting clearance intersects a reserved volume."},
        {"reserved-deck", "A reserved volume crosses the requested roof profile."},
        {"shallow", "The vertical distance to the physical bearing is too small for this section."},
        {"no-anchor", "No confirmed physical bearing is available in this span."},
        {"span", "The available span cannot accommodate the approved structural section."},
        {"no-infill", "No eligible treatment satisfies the field dimensions and requested correction."},
        {"organic-budget", "The request exceeds the supported local structural generation budget."},
        {"protected-open-side", "Covered passage sides must stay open."},
        {"protected-crossing", "The crossing route requires an open portal at this threshold."},
        {"suppressed-opening", "The optional opening is suppressed. Its supported wall remains."},
        {"locked-role",
         "The saved role still satisfies the field constraints. Its outline follows its bearings."},
        {"variation-inactive", "The current treatment has no aperture to vary. Its local seed is retained."},
        {"unresolved", "The saved field correction has no eligible matching field."},
        {"small-region", "The authored region is smaller than the two-metre architectural minimum."},
        {"foreground-intent", "Foreground intent is preserved without adding a foreground enclosure."},
        {"room-range", "The region exceeds the supported metric coordinate range."},
        {"unsupported-intent", "This version cannot interpret the saved functional intent."}};
    for (auto& [code, text] : explanations) {
        if (reason == code) {
            return text;
        }
    }
    return "The structural planner rejected the roof. Its recorded reason code is shown.";
}
} // namespace prkos::architecture
