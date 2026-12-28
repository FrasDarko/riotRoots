#include "windowShape.hpp"
#include "curve.hpp"
#include "prkos/procgen/buildings/shell.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <numbers>
#include <numeric>

namespace prkos::rhizome::detail {
using buildings::CastWindow;
using buildings::RibSurface;
using buildings::WindowFrame;
namespace {
/// Lanes from the edge of an opening to the middle of a rib, or to the mouth of a frame that has ribs.
constexpr int rows = 10;
/// How far a straight piece may lie from what it stands for: along a rib, and between a rib's own shape and
/// the surface that was cast.
constexpr double alongM = 4e-4, modelM = 1.2e-3;
/// How far apart the samples along the edge of an opening lie, and the columns of a joint.
constexpr double sampleM = .012, columnM = .04;
/// Two edges that are the same lie this close.
constexpr double weldM = 1e-4;
constexpr int frameLabel = -1;

double lerp(double a, double b, double t) {
    return a + (b - a) * t;
}
Label labelOf(const CastWindow& window, std::size_t frame, Role role, std::uint32_t number) {
    return {role, window.owner, std::uint32_t(window.index * 100 + frame), number};
}

/// A place along a frame: the edge of its opening, its mouth on the wall, and how deep the edge lies.
struct FramePoint {
    Vec2 pane, mouth;
    double rim;
};
/// The frame along a line of places, in the order of the opening's ring: from its back (or its glass, or a
/// vent's bottom) round the edge of the opening to its mouth.
std::uint32_t addStrip(ShapeBuilder& builder, const CastWindow& window, std::span<const FramePoint> points,
                       bool ring, int lanes, bool smooth, const Label& label) {
    SweepPlan plan;
    plan.ring = ring;
    plan.smooth = smooth;
    for (const auto& p : points) {
        const auto out = p.mouth - p.pane;
        const auto across = unit(out);
        plan.stations.push_back(
            {Point3::of({p.pane.x, p.pane.y, window.faceM}),
             Point3::of({across.x, across.y, 0}),
             {0, 0, 1},
             {float(math::length(out)), float(std::min(p.rim, window.thicknessM / 2 - .002)),
              float(window.thicknessM)},
             0});
    }
    const double step = std::numbers::pi / 2 / lanes;
    const auto quarter = [&](int row, bool back) {
        const double angle = std::numbers::pi / 2 - row * step, sine = std::sin(angle),
                     cosine = std::cos(angle);
        const double way = back ? -step : step;
        Knot knot;
        knot.a = {float(1 - sine), 0, 0};
        knot.b = {0, float(back ? cosine - 1 : 1 - cosine), back ? 1.f : 0.f};
        knot.da = {float(cosine * way), 0, 0};
        knot.db = {0, float(back ? sine * way : -sine * way), 0};
        plan.knots.push_back(knot);
    };
    if (window.blind || window.glazed) {
        // Straight to the foot of the front's rounding.
        const float back = window.blind ? 1.f : .5f;
        plan.knots.push_back({{0, 0, 0}, {0, 0, back}, {}, {}, true});
        plan.low = window.blind ? Closed::Unmodelled : Closed::Glass;
    } else {
        for (int row = lanes; row >= 0; --row) {
            quarter(row, true);
        }
        plan.knots.back().straight = true; // the edge of the opening, between its two roundings
        plan.low = Closed::Unmodelled;
    }
    for (int row = 0; row <= lanes; ++row) {
        quarter(row, false);
    }
    plan.first = plan.last = Closed::Invalid; // until something is joined to them
    return builder.sweep(plan, label);
}

/// How the lanes of a rib lie on its section, a superellipse from the edge of an opening and flat in the
/// middle: by shares of its reach and its depth.
struct RibRows {
    std::array<double, rows + 1> left{},
        deep{}; ///< How much of the reach is left, and of the depth is gained.
    std::array<double, rows + 1> dLeft{}, dDeep{}; ///< By one lane.

    RibRows() = default;
    /// @param half, reach, depth Of a rib to spread them well for.
    RibRows(double half, double reach, double depth) {
        constexpr int fine = 400;
        constexpr double power = 2 / RibSurface::ribPower;
        std::vector<Vec2> curve;
        std::vector<double> angles;
        for (int k = 0; k <= fine; ++k) {
            const double angle = std::numbers::pi / 2 * k / fine;
            angles.push_back(angle);
            curve.push_back({half - reach * (1 - std::pow(std::max(0., std::cos(angle)), power)),
                             depth * std::pow(std::sin(angle), power)});
        }
        curve.push_back({0, depth});
        const auto off = [&](std::size_t a, std::size_t b) {
            double most = 0;
            const auto e = curve[b] - curve[a];
            const double l = std::max(math::length(e), 1e-12);
            for (auto k = a + 1; k < b; ++k) {
                most = std::max(most, std::abs(math::cross(e, curve[k] - curve[a])) / l);
            }
            return most;
        };
        // Lanes as wide as an error allows; the smallest error that needs no more than there are.
        const auto spread = [&](double error) {
            std::vector<std::size_t> at{0};
            while (at.back() + 1 < curve.size()) {
                auto next = at.back() + 1;
                while (next + 1 < curve.size() && off(at.back(), next + 1) <= error) {
                    ++next;
                }
                at.push_back(next);
            }
            return at;
        };
        double low = 0, high = depth;
        for (int pass = 0; pass < 24; ++pass) {
            const double middle = (low + high) / 2;
            (spread(middle).size() > std::size_t(rows + 1) ? low : high) = middle;
        }
        auto at = spread(high);
        while (at.size() < std::size_t(rows + 1)) { // the widest lane in two
            std::size_t widest = 1;
            for (std::size_t k = 2; k < at.size(); ++k) {
                if (at[k] - at[k - 1] > at[widest] - at[widest - 1]) {
                    widest = k;
                }
            }
            at.insert(at.begin() + std::ptrdiff_t(widest), (at[widest] + at[widest - 1]) / 2);
        }
        const auto chord = [&](std::size_t r) { return math::length(curve[at[r]] - curve[at[r - 1]]); };
        for (std::size_t r = 0; r < std::size_t(rows); ++r) {
            const double angle = angles[std::min(at[r], angles.size() - 1)];
            const double c = std::cos(angle), s = std::sin(angle);
            left[r] = std::pow(std::max(0., c), power);
            deep[r] = std::pow(s, power);
            if (r == 0) {
                dDeep[r] = chord(1) / depth;
                continue;
            }
            const double t = -std::pow(std::max(c, 1e-6), power - 1) * s, d = std::pow(s, power - 1) * c;
            const double before = chord(r), after = chord(r + 1);
            const double width = std::min((before + after) / 2, 1.5 * std::min(before, after)) /
                                 std::hypot(reach * t, depth * d);
            dLeft[r] = t * width;
            dDeep[r] = d * width;
        }
        deep[rows] = 1;
    }
    /// How far a lane lies from the edge towards the middle, as a share of the way.
    double share(int row, double half, double reach) const {
        return row == rows ? 1 : reach * (1 - left[std::size_t(row)]) / half;
    }
};

/// The ribs of one frame: found from the edges of its openings alone, whatever they were laid out as.
class Network {
public:
    Network(ShapeBuilder& builder, const CastWindow& window, std::size_t frame)
        : builder_(builder), window_(window), frame_(window.frames[frame]), frameIndex_(frame),
          surface_(RibSurface::of(window, frame_)), mouth_(frame_.mouth), middle_(window.thicknessM / 2) {
        for (const auto& pane : frame_.panes) {
            panes_.emplace_back(pane.ring);
        }
    }
    /// @return Whether it could be made out.
    bool add(FrameShape& out) {
        for (std::size_t i = 0; i < panes_.size(); ++i) {
            sample(i);
        }
        if (!pair() || arms_.empty()) {
            return fail("its ribs could not be told apart");
        }
        for (auto& arm : arms_) {
            // As its middle asks for: thick ribs are flat for a stretch that thin ones do not have.
            const auto& middle = arm.points[arm.points.size() / 2];
            arm.lanes = RibRows(middle.half, middle.reach, middle.deep);
            trim(arm);
        }
        for (auto& strip : strips_) {
            trim(strip);
        }
        if (!sectors()) {
            return fail("the places where its ribs join could not be made out");
        }
        for (std::size_t k = 0; k < arms_.size(); ++k) {
            out.patches.push_back(addArm(arms_[k], std::uint32_t(k)));
        }
        for (std::size_t k = 0; k < strips_.size(); ++k) {
            const auto& strip = strips_[k];
            const auto points = sparse(strip);
            out.patches.push_back(addStrip(builder_, window_, points, false, rows, true,
                                           labelOf(window_, frameIndex_, Role::Frame, std::uint32_t(k))));
        }
        for (std::size_t k = 0; k < joints_.size(); ++k) {
            out.patches.push_back(addJoint(joints_[k], std::uint32_t(k)));
        }
        builder_.joinCoincident(weldM, out.patches);
        out.hole = hole();
        finish(out);
        return true;
    }

private:
    struct Sample {
        double s{};
        Vec2 p{}, c{}, q{};
        double t{};             ///< Where on the other ring `q` lies.
        int label = frameLabel; ///< The pane across, or the frame.
    };
    struct Run {
        int label{};
        std::size_t from{}, count{}; ///< Into the samples of its ring, on past the last to the first.
        int arm = -1, side{};        ///< Of an arm: its side 0 runs with it, side 1 against it.
        int strip = -1;
    };
    /// A place along a rib: the edges either side, the middle between them, and the section there.
    struct ArmPoint {
        Vec2 right, left, middle;
        double sRight, sLeft; ///< Where on the rings of the panes on its right and its left.
        double half, reach, deep;
    };
    struct Arm {
        std::size_t right{}, left{};
        std::vector<ArmPoint> points; ///< From where it begins to where it ends, before it is cut to length.
        std::size_t first{}, last{};
        RibRows lanes;
    };
    struct Strip {
        std::size_t pane{};
        std::vector<FramePoint> points;
        std::vector<double> s, m; ///< Where on the ring of the pane, and on the mouth.
        std::size_t first{}, last{};
    };
    /// One pane's side of a joint: from the end of what comes along its ring to the start of what follows.
    struct Sector {
        std::size_t pane{};
        int from{}, to{}; ///< Ends, numbered by endOf().
        double foot{};    ///< Where on the ring the one gives way to the other.
    };
    struct Joint {
        std::vector<Sector> sectors;
        Vec2 centre{};
        bool root{};
        double mouthAt{};
    };
    /// A place on the way from an end to the middle of its joint.
    struct Step {
        Vec2 at{};
        double z{};
        double foot[2]{}; ///< On the ring on its right, on its left; of a strip the first.
        bool mouth{};
    };

    bool fail(const char* why) {
        std::string owner;
        for (const char16_t c : window_.owner) {
            owner += c < 128 ? char(c) : '?';
        }
        builder_.report("window " + std::to_string(window_.index) + " of " + owner + ": " + why);
        return false;
    }

    /// What lies across the ceramic from every place along the edge of an opening: the ball that touches the
    /// edge there and grows until it touches another edge or its middle leaves the frame.
    void sample(std::size_t i) {
        const auto& ring = panes_[i];
        auto& samples = samples_.emplace_back();
        const auto count = std::max<std::size_t>(24, std::size_t(ring.length() / sampleM));
        for (std::size_t k = 0; k < count; ++k) {
            Sample one;
            one.s = ring.length() * double(k) / double(count);
            one.p = ring.at(one.s);
            const auto n = leftOf(ring.direction(one.s, .015));
            double r = .8;
            for (int pass = 0; pass < 30; ++pass) {
                const auto c = one.p + n * r;
                Curve::Near best;
                best.distance = r - 1e-7;
                int label = frameLabel;
                for (std::size_t j = 0; j < panes_.size(); ++j) {
                    if (j == i) {
                        continue;
                    }
                    const auto near = panes_[j].nearest(c, best.distance);
                    if (near.distance < best.distance) {
                        best = near;
                        label = int(j);
                    }
                }
                if (label == frameLabel) {
                    break;
                }
                const auto d = best.at - one.p;
                const double down = 2 * math::dot(n, d);
                if (!(down > 1e-12)) {
                    break;
                }
                one.label = label;
                one.t = best.s;
                one.q = best.at;
                const double smaller = math::dot(d, d) / down;
                if (smaller > r - 1e-6) {
                    break;
                }
                r = smaller;
            }
            one.c = one.p + n * r;
            if (one.label != frameLabel && !mouth_.holds(one.c)) {
                one.label = frameLabel;
            }
            if (one.label == frameLabel) {
                const auto near = mouth_.nearest(one.p);
                one.q = near.at;
                one.t = near.s;
            }
            samples.push_back(one);
        }
    }

    /// Runs of samples that see the same thing, and which two are the sides of one rib.
    bool pair() {
        for (auto& samples : samples_) {
            auto& runs = runs_.emplace_back();
            const auto n = samples.size();
            // Single samples that see something else than both their neighbours are noise at a corner.
            for (std::size_t k = 0; k < n; ++k) {
                const auto before = samples[(k + n - 1) % n].label, after = samples[(k + 1) % n].label;
                if (samples[k].label != before && before == after) {
                    samples[k] = {samples[k].s,           samples[k].p,           samples[(k + 1) % n].c,
                                  samples[(k + 1) % n].q, samples[(k + 1) % n].t, before};
                }
            }
            std::size_t start = 0;
            while (start < n && samples[start].label == samples[(start + n - 1) % n].label) {
                ++start;
            }
            if (start == n) {
                return false; // all round one thing: no rib ends here
            }
            for (std::size_t k = 0; k < n; ++k) {
                const auto at = (start + k) % n;
                if (runs.empty() || runs.back().label != samples[at].label) {
                    runs.push_back({samples[at].label, at, 0});
                }
                ++runs.back().count;
            }
        }
        for (std::size_t i = 0; i < runs_.size(); ++i) {
            for (std::size_t a = 0; a < runs_[i].size(); ++a) {
                auto& run = runs_[i][a];
                if (run.label == frameLabel) {
                    run.strip = int(strips_.size());
                    auto& strip = strips_.emplace_back();
                    strip.pane = i;
                    for (std::size_t k = 0; k < run.count; ++k) {
                        const auto& one = sampleOf(i, run, k);
                        strip.points.push_back(
                            {one.p, one.q, surface_.rim(surface_.at({one.p.x, one.p.y}).inside)});
                        strip.s.push_back(one.s);
                        strip.m.push_back(one.t);
                    }
                    continue;
                }
                if (run.arm >= 0) {
                    continue;
                }
                // The run across that holds where its middle touches.
                const auto j = std::size_t(run.label);
                const auto& middle = sampleOf(i, run, run.count / 2);
                Run* other = nullptr;
                double nearest = .1;
                for (auto& candidate : runs_[j]) {
                    if (candidate.label != int(i) || candidate.arm >= 0) {
                        continue;
                    }
                    for (std::size_t k = 0; k < candidate.count; ++k) {
                        const double off = math::length(sampleOf(j, candidate, k).p - middle.q);
                        if (off < nearest) {
                            nearest = off;
                            other = &candidate;
                        }
                    }
                }
                if (other == nullptr) {
                    return false;
                }
                run.arm = other->arm = int(arms_.size());
                run.side = 0;
                other->side = 1;
                auto& arm = arms_.emplace_back();
                arm.right = i;
                arm.left = j;
                double last = 0;
                for (std::size_t k = 0; k < run.count; ++k) {
                    const auto& one = sampleOf(i, run, k);
                    // The other edge is passed the other way; what would go back is left out.
                    if (!arm.points.empty()) {
                        const double on = panes_[j].from(one.t, last);
                        if (on > panes_[j].length() / 2 || on < 1e-4) {
                            continue;
                        }
                    }
                    last = one.t;
                    arm.points.push_back(pointOf(one.p, one.q, one.s, one.t));
                }
                if (arm.points.size() < 2) {
                    return false;
                }
            }
        }
        return true;
    }
    const Sample& sampleOf(std::size_t ring, const Run& run, std::size_t k) const {
        return samples_[ring][(run.from + k) % samples_[ring].size()];
    }
    ArmPoint pointOf(Vec2 right, Vec2 left, double sRight, double sLeft) const {
        ArmPoint out;
        out.right = right;
        out.left = left;
        out.middle = (right + left) * .5;
        out.sRight = sRight;
        out.sLeft = sLeft;
        out.half = math::length(right - left) / 2;
        const auto place = surface_.at({out.middle.x, out.middle.y});
        out.reach = std::min(RibSurface::ribReach(place.half), out.half);
        out.deep = std::max(middle_ - surface_.section(out.half, place.inside, place.half).depth, .01);
        return out;
    }
    /// How deep the front lies at a place on the way from the edge of an opening to the middle of the
    /// ceramic.
    double depthAt(Vec2 at, Vec2 foot, Vec2 centre, const Curve& pane) const {
        const double edge = pane.nearest(at).distance;
        // How thick it is there is known on a grid, and within a cell of the edge that is mixed with nothing.
        const double width = math::length(centre - foot), off = std::min(1.5 * surface_.grid().cell, width);
        const auto well = edge < off ? foot + unit(centre - foot) * off : at;
        return surface_.section(edge, surface_.at({at.x, at.y}).inside, surface_.at({well.x, well.y}).half)
            .depth;
    }
    /// How far a rib's own shape lies from the surface that was cast, at most, at one place.
    double errorOf(const Arm& arm, const ArmPoint& p) const {
        double most = std::abs(middle_ - surface_.rim(surface_.at({p.right.x, p.right.y}).inside));
        for (const bool left : {false, true}) {
            const auto foot = left ? p.left : p.right;
            for (int row = 1; row < rows; ++row) {
                const auto at = foot + (p.middle - foot) * arm.lanes.share(row, p.half, p.reach);
                const double z = middle_ - p.deep * arm.lanes.deep[std::size_t(row)];
                most = std::max(
                    most, std::abs(depthAt(at, foot, p.middle, panes_[left ? arm.left : arm.right]) - z) *
                              (row < 3 ? .3 : 1.)); // steep there: aside, not off the surface
            }
        }
        return most;
    }
    /// The longest stretch round its middle where it is what it is taken for.
    void trim(Arm& arm) {
        const auto n = arm.points.size();
        const auto middle = n / 2;
        std::size_t first = middle, last = middle;
        const auto fits = [&](std::size_t k, std::size_t end) {
            // Never right up to where it joins: the joint needs a place of its own.
            const double away = math::length(arm.points[k].middle - arm.points[end].middle);
            return away > .6 * arm.points[end].half && errorOf(arm, arm.points[k]) <= modelM;
        };
        while (first > 0 && fits(first - 1, 0)) {
            --first;
        }
        while (last + 1 < n && fits(last + 1, n - 1)) {
            ++last;
        }
        if (first == last) { // two joints with nothing between them but this
            (last + 1 < n ? last : first) += last + 1 < n ? 1 : std::size_t(-1);
        }
        arm.first = first;
        arm.last = last;
    }
    void trim(Strip& strip) {
        const auto n = strip.points.size();
        const auto fits = [&](std::size_t k) {
            const auto& p = strip.points[k];
            const auto inside = surface_.at({p.pane.x, p.pane.y}).inside;
            if (std::abs(inside) > .004 || std::abs(math::length(p.mouth - p.pane) - frame_.roundM) > .004) {
                return false;
            }
            const auto at = p.pane + (p.mouth - p.pane) * (1 - std::numbers::sqrt2 / 2);
            return std::abs(depthAt(at, p.pane, p.mouth, panes_[strip.pane]) -
                            p.rim * (1 - std::numbers::sqrt2 / 2)) <= 2 * modelM;
        };
        // The longest stretch that is nothing but a frame.
        std::size_t best = 0, length = 0;
        for (std::size_t k = 0; k < n;) {
            std::size_t end = k;
            while (end < n && fits(end)) {
                ++end;
            }
            if (end - k > length) {
                best = k;
                length = end - k;
            }
            k = end + 1;
        }
        if (length < 2) {
            best = n / 2;
            length = 1;
            if (n > 1) {
                best = std::min(best, n - 2);
                length = 2;
            }
        }
        strip.first = best;
        strip.last = best + length - 1;
    }

    /// As few of a frame's places as show where it bends.
    static std::vector<FramePoint> sparse(const Strip& strip) {
        std::vector<FramePoint> out{strip.points[strip.first]};
        const auto straight = [&](std::size_t from, std::size_t to) {
            const auto &a = strip.points[from], &b = strip.points[to];
            const auto e = b.pane - a.pane;
            const double l = math::length(e);
            for (auto k = from + 1; k < to && l <= .5; ++k) {
                const auto& p = strip.points[k];
                const double t = math::dot(p.pane - a.pane, e) / std::max(l * l, 1e-12);
                if (math::length(a.pane + e * t - p.pane) > alongM ||
                    math::length(a.mouth + (b.mouth - a.mouth) * t - p.mouth) > 2 * alongM) {
                    return false;
                }
            }
            return l <= .5;
        };
        for (auto at = strip.first; at < strip.last;) {
            auto next = at + 1;
            while (next < strip.last && straight(at, next + 1)) {
                ++next;
            }
            out.push_back(strip.points[next]);
            at = next;
        }
        return out;
    }

    // Ends: twice the number of an arm, or of a strip after all arms, and one more where it ends.
    int endOf(const Run& run, bool leaving) const {
        if (run.arm >= 0) {
            return 2 * run.arm + ((run.side == 0) == leaving ? 1 : 0);
        }
        return 2 * (int(arms_.size()) + run.strip) + (leaving ? 1 : 0);
    }
    bool isStrip(int end) const {
        return end / 2 >= int(arms_.size());
    }
    const Strip& stripOf(int end) const {
        return strips_[std::size_t(end / 2) - arms_.size()];
    }
    bool sectors() {
        std::vector<int> root(2 * (arms_.size() + strips_.size()));
        std::iota(root.begin(), root.end(), 0);
        const auto find = [&](int e) {
            while (root[std::size_t(e)] != e) {
                e = root[std::size_t(e)];
            }
            return e;
        };
        std::vector<Sector> all;
        for (std::size_t i = 0; i < runs_.size(); ++i) {
            for (std::size_t k = 0; k < runs_[i].size(); ++k) {
                const auto &a = runs_[i][k], &b = runs_[i][(k + 1) % runs_[i].size()];
                const double from = sampleOf(i, a, a.count - 1).s, to = sampleOf(i, b, 0).s;
                all.push_back({i, endOf(a, true), endOf(b, false),
                               panes_[i].wrap(from + panes_[i].from(from, to) / 2)});
                root[std::size_t(find(all.back().from))] = find(all.back().to);
            }
        }
        std::map<int, Joint> joints;
        for (const auto& sector : all) {
            joints[find(sector.from)].sectors.push_back(sector);
        }
        for (auto& [key, joint] : joints) {
            // Its middle: on the mouth where a rib comes out of the frame, else where the ribs meet.
            int strips = 0, arms = 0;
            Vec2 sum{};
            for (const auto& sector : joint.sectors) {
                for (const int end : {sector.from, sector.to}) {
                    if (isStrip(end)) {
                        ++strips;
                        continue;
                    }
                    const auto& points = arms_[std::size_t(end / 2)].points;
                    sum = sum + (end % 2 == 0 ? points.front() : points.back()).middle;
                    ++arms;
                }
            }
            if (arms == 0 || (strips != 0 && strips != 2)) {
                return false;
            }
            joint.centre = sum * (1. / arms);
            joint.root = strips > 0;
            if (joint.root) {
                const auto near = mouth_.nearest(joint.centre);
                joint.centre = near.at;
                joint.mouthAt = near.s;
            }
            joints_.push_back(std::move(joint));
        }
        return true;
    }

    std::uint32_t addArm(const Arm& arm, std::uint32_t number) {
        SweepPlan plan;
        plan.smooth = true;
        plan.tube = !window_.glazed && !window_.blind;
        plan.first = plan.last = Closed::Invalid; // until the joints are there
        plan.low = plan.high = window_.glazed ? Closed::Glass : Closed::Unmodelled;
        const auto stationOf = [&](const ArmPoint& p) {
            const auto across = unit(p.right - p.left);
            return Station{Point3::of({p.middle.x, p.middle.y, window_.faceM + middle_}),
                           Point3::of({across.x, across.y, 0}),
                           {0, 0, 1},
                           {float(p.half), float(p.reach), float(p.deep)},
                           0};
        };
        // As few stations as show where it bends and how thick it is.
        std::size_t at = arm.first;
        plan.stations.push_back(stationOf(arm.points[at]));
        while (at < arm.last) {
            auto next = at + 1;
            while (next < arm.last && straight(arm, at, next + 1)) {
                ++next;
            }
            plan.stations.push_back(stationOf(arm.points[next]));
            at = next;
        }
        // Round it from the edge on its right over the front to the left, and back behind.
        const int count = plan.tube ? 4 * rows : 2 * rows + 1;
        for (int k = 0; k < count; ++k) {
            const int quarter = k / rows, step = k % rows;
            const bool towards = quarter % 2 == 0; // the middle
            const auto row = std::size_t(towards ? step : rows - step);
            const float side = quarter == 0 || quarter == 3 ? 1.f : -1.f, depth = quarter < 2 ? -1.f : 1.f;
            Knot knot;
            if (row == std::size_t(rows)) { // the middle of the front or of the back
                const auto open = float(1 - arm.lanes.left[std::size_t(rows - 1)]);
                const float way = quarter == 1 ? -1.f : 1.f;
                knot.b = {0, 0, depth};
                knot.da = {way, -way * open, 0};
            } else {
                const float way = towards ? 1.f : -1.f;
                knot.a = {side, float(side * (arm.lanes.left[row] - 1)), 0};
                knot.b = {0, 0, float(depth * arm.lanes.deep[row])};
                knot.da = {0, float(side * way * arm.lanes.dLeft[row]), 0};
                knot.db = {0, 0, float(depth * way * arm.lanes.dDeep[row])};
                if (row == 0) { // over the edge from the back to the front, or from the front to the back
                    knot.a = {side, 0, 0};
                    knot.b = {0, 0, 0};
                    knot.db = {0, 0, float((side > 0 ? -1 : 1) * arm.lanes.dDeep[0])};
                }
            }
            plan.knots.push_back(knot);
        }
        return builder_.sweep(plan, labelOf(window_, frameIndex_, Role::Rib, number));
    }
    static bool straight(const Arm& arm, std::size_t from, std::size_t to) {
        const auto &a = arm.points[from], &b = arm.points[to];
        const auto e = b.middle - a.middle;
        const double l = math::length(e);
        if (l > .3) {
            return false;
        }
        for (auto k = from + 1; k < to; ++k) {
            const auto& p = arm.points[k];
            const double t = math::dot(p.middle - a.middle, e) / std::max(l * l, 1e-12);
            const auto off = [&](Vec2 u, Vec2 v, Vec2 w) { return math::length(u + (v - u) * t - w); };
            if (off(a.right, b.right, p.right) > alongM || off(a.left, b.left, p.left) > alongM ||
                std::abs(lerp(a.reach, b.reach, t) - p.reach) > alongM ||
                std::abs(lerp(a.deep, b.deep, t) - p.deep) > alongM) {
                return false;
            }
        }
        return true;
    }

    /// From an end to just before the middle of its joint.
    std::vector<Step> pathOf(int end, const Joint& joint, double footAtCentre) const {
        std::vector<Step> path;
        if (isStrip(end)) {
            const auto& strip = stripOf(end);
            const bool leaving = end % 2 == 1;
            const auto k = leaving ? strip.last : strip.first;
            const double from = strip.m[k], foot = strip.s[k];
            const double way = leaving ? mouth_.from(from, joint.mouthAt) : -mouth_.from(joint.mouthAt, from);
            const auto& ring = panes_[strip.pane];
            const double footWay = leaving ? ring.from(foot, footAtCentre) : -ring.from(footAtCentre, foot);
            const int count = std::max(1, int(std::ceil(std::abs(way) / columnM)));
            for (int c = 0; c < count; ++c) {
                const double t = double(c) / count;
                path.push_back({c == 0 ? strip.points[k].mouth : mouth_.at(from + way * t),
                                0,
                                {ring.wrap(foot + footWay * t), 0},
                                true});
            }
            return path;
        }
        const auto& arm = arms_[std::size_t(end / 2)];
        const int step = end % 2 == 1 ? 1 : -1;
        const auto stop = end % 2 == 1 ? int(arm.points.size()) : -1;
        for (int k = int(end % 2 == 1 ? arm.last : arm.first); k != stop; k += step) {
            const auto& p = arm.points[std::size_t(k)];
            if (!path.empty() && (math::length(p.middle - path.back().at) < columnM ||
                                  math::length(p.middle - joint.centre) < .6 * columnM)) {
                continue;
            }
            const auto place = surface_.at({p.middle.x, p.middle.y});
            path.push_back(
                {p.middle,
                 path.empty() ? middle_ - p.deep : surface_.section(p.half, place.inside, place.half).depth,
                 {p.sRight, p.sLeft},
                 false});
        }
        // Where the edges part, the middle between them ends before the middle of the joint.
        const auto last = path.back();
        const int count = int(std::ceil(math::length(joint.centre - last.at) / columnM));
        for (int c = 1; c < count; ++c) {
            const auto at = last.at + (joint.centre - last.at) * (double(c) / count);
            path.push_back({at, depthOf(at), {last.foot[0], last.foot[1]}, false});
        }
        return path;
    }
    /// How deep the front lies at a place well inside the ceramic.
    double depthOf(Vec2 at) const {
        double edge = .8;
        for (const auto& pane : panes_) {
            edge = std::min(edge, pane.nearest(at, edge).distance);
        }
        const auto place = surface_.at({at.x, at.y});
        return surface_.section(edge, place.inside, place.half).depth;
    }
    /// How far from the edge towards the middle each lane lies at an end, and how deep.
    void sectionOf(int end, std::array<double, rows + 1>& share, std::array<double, rows + 1>& depth,
                   double& rim) const {
        for (int row = 0; row <= rows; ++row) {
            const auto r = std::size_t(row);
            if (isStrip(end)) {
                const auto& strip = stripOf(end);
                const double angle = std::numbers::pi / 2 * (1 - double(row) / rows);
                rim = std::min(strip.points[end % 2 == 1 ? strip.last : strip.first].rim, middle_ - .002);
                share[r] = 1 - std::sin(angle);
                depth[r] = rim * (1 - std::cos(angle));
            } else {
                const auto& arm = arms_[std::size_t(end / 2)];
                const auto& p = arm.points[end % 2 == 1 ? arm.last : arm.first];
                rim = middle_;
                share[r] = arm.lanes.share(row, p.half, p.reach);
                depth[r] = middle_ - p.deep * arm.lanes.deep[r];
            }
        }
    }
    std::uint32_t addJoint(Joint& joint, std::uint32_t number) {
        MeshPlan plan;
        plan.rim = Closed::Invalid; // until its neighbours are there
        std::map<std::array<std::int64_t, 3>, std::uint32_t> known;
        const auto vertex = [&](Vec2 at, double z) {
            const std::array<std::int64_t, 3> key{std::llround(at.x * 1e6), std::llround(at.y * 1e6),
                                                  std::llround(z * 1e6)};
            const auto [place, fresh] = known.emplace(key, std::uint32_t(plan.points.size()));
            if (fresh) {
                plan.points.push_back({at.x, at.y, window_.faceM + z});
            }
            return place->second;
        };
        const auto quad = [&](std::uint32_t a, std::uint32_t b, std::uint32_t d, std::uint32_t c) {
            for (const auto& t : {std::array{a, b, d}, std::array{a, d, c}}) {
                if (t[0] != t[1] && t[1] != t[2] && t[2] != t[0]) {
                    plan.triangles.push_back(t);
                }
            }
        };
        const double centreZ = joint.root ? 0 : depthOf(joint.centre);
        const bool through = !window_.glazed && !window_.blind;
        for (const auto& sector : joint.sectors) {
            const auto& pane = panes_[sector.pane];
            // From the one end over the middle to the other; whose ring is on which side of a rib.
            auto columns = pathOf(sector.from, joint, sector.foot);
            const auto before = columns.size();
            auto back = pathOf(sector.to, joint, sector.foot);
            const auto side = [&](int end) {
                return isStrip(end) || arms_[std::size_t(end / 2)].right == sector.pane ? 0 : 1;
            };
            const int sideFrom = side(sector.from), sideTo = side(sector.to);
            for (auto& step : columns) {
                step.foot[0] = step.foot[sideFrom];
            }
            for (auto& step : back) {
                step.foot[0] = step.foot[sideTo];
            }
            columns.push_back({joint.centre, centreZ, {sector.foot, 0}, joint.root});
            columns.insert(columns.end(), back.rbegin(), back.rend());
            std::array<double, rows + 1> shareA, shareB, depthA, depthB;
            double rimA{}, rimB{};
            sectionOf(sector.from, shareA, depthA, rimA);
            sectionOf(sector.to, shareB, depthB, rimB);
            const auto count = columns.size();
            // The columns stand on the edge as far apart, in proportion, as on the way through the middle.
            std::vector<double> way(count);
            for (std::size_t c = 1; c < count; ++c) {
                way[c] = way[c - 1] + math::length(columns[c].at - columns[c - 1].at);
            }
            const double begin = columns.front().foot[0], stretch = pane.from(begin, columns.back().foot[0]);
            for (std::size_t c = 1; c + 1 < count; ++c) {
                columns[c].foot[0] = begin + stretch * way[c] / way.back();
            }
            std::vector<std::array<std::uint32_t, rows + 1>> front(count), behind(count);
            for (std::size_t c = 0; c < count; ++c) {
                const auto& column = columns[c];
                const bool begins = c == 0, ends = c + 1 == count;
                Vec2 foot = pane.at(column.foot[0]);
                if (begins || ends) {
                    const int end = begins ? sector.from : sector.to;
                    if (isStrip(end)) {
                        const auto& strip = stripOf(end);
                        foot = strip.points[end % 2 == 1 ? strip.last : strip.first].pane;
                    } else {
                        const auto& arm = arms_[std::size_t(end / 2)];
                        const auto& p = arm.points[end % 2 == 1 ? arm.last : arm.first];
                        foot = side(end) == 0 ? p.right : p.left;
                    }
                }
                const double t = c < before ? .5 * double(c) / double(std::max<std::size_t>(before, 1))
                                            : .5 + .5 * double(c - before) / double(count - 1 - before);
                double rim = begins ? rimA : ends ? rimB : surface_.rim(surface_.at({foot.x, foot.y}).inside);
                if (middle_ - rim < 1e-3) {
                    rim = middle_;
                }
                for (int row = 0; row <= rows; ++row) {
                    const auto r = std::size_t(row);
                    const double share = begins ? shareA[r]
                                         : ends ? shareB[r]
                                                : lerp(shareA[r], shareB[r], t);
                    const auto at = row == rows ? column.at : foot + (column.at - foot) * share;
                    const double z = row == rows ? column.z
                                     : row == 0  ? rim
                                     : begins    ? depthA[r]
                                     : ends      ? depthB[r]
                                                 : std::min(depthAt(at, foot, column.at, pane), rim);
                    front[c][r] = vertex(at, z);
                    behind[c][r] = through ? vertex(at, window_.thicknessM - z) : 0;
                }
                if (!through) {
                    behind[c][0] = vertex(foot, middle_);
                }
            }
            for (std::size_t c = 0; c + 1 < count; ++c) {
                quad(behind[c][0], behind[c + 1][0], front[c + 1][0], front[c][0]);
                for (std::size_t r = 0; r < std::size_t(rows); ++r) {
                    quad(front[c][r], front[c + 1][r], front[c + 1][r + 1], front[c][r + 1]);
                    if (through) {
                        quad(behind[c][r + 1], behind[c + 1][r + 1], behind[c + 1][r], behind[c][r]);
                    }
                }
            }
        }
        return builder_.mesh(plan, labelOf(window_, frameIndex_, Role::Joint, number));
    }

    /// The mouth all the way round: along every strip, and past every rib between them.
    std::vector<Vec2> hole() const {
        std::vector<Vec2> ring;
        std::size_t at = 0;
        for (std::size_t turn = 0; turn < strips_.size(); ++turn) {
            const auto& strip = strips_[at];
            const int leaving = 2 * int(arms_.size() + at) + 1;
            for (const auto& point : sparse(strip)) {
                ring.push_back(point.mouth);
            }
            for (const auto& joint : joints_) {
                const Sector *out = nullptr, *in = nullptr;
                for (const auto& sector : joint.sectors) {
                    out = sector.from == leaving ? &sector : out;
                    in = isStrip(sector.to) ? &sector : in;
                }
                if (out == nullptr || in == nullptr) {
                    continue;
                }
                const auto there = pathOf(leaving, joint, out->foot), back = pathOf(in->to, joint, in->foot);
                for (std::size_t k = 1; k < there.size(); ++k) {
                    ring.push_back(there[k].at);
                }
                ring.push_back(joint.centre);
                for (std::size_t k = back.size(); k-- > 1;) {
                    ring.push_back(back[k].at);
                }
                at = std::size_t(in->to / 2) - arms_.size();
                break;
            }
            if (at == 0) {
                break;
            }
        }
        return ring;
    }
    /// Give a reason to the edges that end somewhere on purpose, and find those that should not.
    void finish(const FrameShape& out) {
        int loose = 0;
        for (const auto patch : out.patches) {
            for (std::uint32_t e = 0; e < builder_.edges(patch); ++e) {
                if (builder_.joined(patch, e)) {
                    continue;
                }
                const auto [a, b] = builder_.ends(patch, e);
                const auto both = [&](double z) {
                    return std::abs(a.z - window_.faceM - z) < 1e-3 &&
                           std::abs(b.z - window_.faceM - z) < 1e-3;
                };
                if (both(middle_) && (window_.glazed || window_.blind)) {
                    builder_.close(patch, e, window_.glazed ? Closed::Glass : Closed::Unmodelled);
                } else if (both(window_.thicknessM)) {
                    builder_.close(patch, e, Closed::Unmodelled);
                } else if (!both(0)) {
                    ++loose;
                }
            }
        }
        if (loose > 0) {
            fail((std::to_string(loose) + " edges of its ribs meet nothing").c_str());
        }
    }

    ShapeBuilder& builder_;
    const CastWindow& window_;
    const WindowFrame& frame_;
    std::size_t frameIndex_;
    RibSurface surface_;
    Curve mouth_;
    double middle_; ///< How far behind the wall's face the middle of the wall lies.
    std::vector<Curve> panes_;
    std::vector<std::vector<Sample>> samples_;
    std::vector<std::vector<Run>> runs_;
    std::vector<Arm> arms_;
    std::vector<Strip> strips_;
    std::vector<Joint> joints_;
};
} // namespace

FrameShape addFrame(ShapeBuilder& builder, const CastWindow& window, std::size_t index) {
    FrameShape out;
    const auto& frame = window.frames[index];
    if (window.glazed) {
        for (const auto& pane : frame.panes) {
            std::vector<Vec2> ring;
            for (const auto p : pane.ring) {
                ring.push_back({p.x, p.y});
            }
            builder.pane(ring, window.faceM + window.thicknessM / 2);
        }
    }
    if (frame.roundM > 0) {
        Network network(builder, window, index);
        if (network.add(out)) {
            return out;
        }
    } else if (frame.panes.size() == 1 && frame.panes[0].ring.size() == frame.mouth.size()) {
        std::vector<FramePoint> points;
        const auto& pane = frame.panes[0];
        for (std::size_t k = 0; k < frame.mouth.size(); ++k) {
            points.push_back(
                {{pane.ring[k].x, pane.ring[k].y}, {frame.mouth[k].x, frame.mouth[k].y}, pane.rimM[k]});
            out.hole.push_back(points.back().mouth);
        }
        // With the steps it is drawn with.
        const auto strip = addStrip(builder, window, points, true, buildings::shellWindowSteps, false,
                                    labelOf(window, index, Role::Frame, 0));
        out.patches.push_back(strip);
        if (window.blind) {
            std::vector<Vec2> bottom;
            for (std::size_t k = points.size(); k-- > 0;) {
                bottom.push_back({points[k].pane.y, points[k].pane.x});
            }
            const auto plate = builder.plane({{0, 0, window.faceM + window.thicknessM}, {0, 1, 0}, {1, 0, 0}},
                                             {bottom}, labelOf(window, index, Role::Panel, 0));
            const auto n = std::uint32_t(points.size());
            for (std::uint32_t k = 0; k < n; ++k) {
                builder.join(plate, (2 * n - 2 - k) % n, strip,
                             ShapeBuilder::edgeAtLow(builder.sweepOf(strip), k));
            }
            out.patches.push_back(plate);
        }
        return out;
    }
    // Only where it is, so that the wall ends there.
    out.patches.clear();
    out.hole.clear();
    for (const auto p : frame.mouth) {
        out.hole.push_back({p.x, p.y});
    }
    return out;
}
} // namespace prkos::rhizome::detail
