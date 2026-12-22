#include "prkos/procgen/vegetation/motion.hpp"
#include <algorithm>
#include <cmath>

namespace prkos::vegetation {
namespace {
double smoothRange(double x, double a, double b) {
    const double t = std::clamp((x - a) / (b - a), 0., 1.);
    return t * t * (3 - 2 * t);
}
} // namespace
Development develop(const veg::Organ& n, const veg::Pose& pose) {
    auto origin = veg::deform(n.anchor, pose);
    auto d = veg::deform(n.tip, pose) - origin;
    if (n.kind != veg::OrganKind::Petal) {
        double progress = pose.clock[0] / (pose.spans.back()[0] + pose.spans.back()[1]);
        return {d, smoothRange(progress, n.tip.start, n.tip.end), false};
    }
    double age = pose.clock[1];
    if (age >= 1) {
        return {d, 1, true};
    }
    // Derive individual schedules from the seed-dependent timings already stored on the petal.
    double delay = std::clamp(double(n.tip.start) - .8, 0., .05);
    double size = smoothRange(age, .72 + delay * .35, .87 + delay * .3);
    double open = smoothRange(age, .835 + delay, n.tip.end);
    auto mature = pose;
    mature.clock[1] = 1;
    auto goal = veg::deform(n.tip, mature) - veg::deform(n.anchor, mature);
    // Interpolate angles to keep a downward petal from reversing through a zero-length chord.
    auto& head = pose.spans.back();
    double up = std::atan2(head[3], head[2]);
    double angle = std::remainder(std::atan2(goal.x, goal.y) - up, 6.283185307179586);
    double direction = up + std::lerp(.135 * std::sin(angle), angle, open);
    double extent = std::hypot(goal.x, goal.y) * size * (.55 + .45 * open);
    return {{std::sin(direction) * extent, std::cos(direction) * extent}, open, true};
}
void unfurl(BladePose& palette, const Development& stage, double length) {
    if (stage.open >= 1) {
        return;
    }
    double closed = 1 - stage.open;
    for (size_t i = 0; i < palette.size(); ++i) {
        double t = double(i) / 4;
        auto& m = palette[i];
        double front = smoothRange(stage.open, 0, .4 + .6 * t);
        double width = stage.petal ? std::lerp(.68 - .48 * t * t, 1., front) : std::lerp(.23, 1., front);
        // Shorten the axis from the tip back, preserving the root, and cup the distal sections.
        double bend = closed * t * (stage.petal ? .9 : .56);
        double lift = length * closed * t * t * (stage.petal ? .34 : .22);
        double retreat = length * t * t * (1 - front) * .19;
        double c = std::cos(bend), s = std::sin(bend);
        for (int j : {0, 4, 8}) {
            double along = m[j + 1], normal = m[j + 2];
            m[j] *= float(width);
            m[j + 1] = float(along * c + normal * s);
            m[j + 2] = float((normal * c - along * s) * width);
            m[j + 3] += float((along - m[j + 1]) * length * t + normal * lift - along * retreat);
        }
    }
}
void bindBlade(prkos::model::Model& model) {
    for (int i = 1; i <= 4; ++i) {
        auto joint = model.joints.front();
        joint.name = "station" + std::to_string(i);
        joint.parent = i - 1;
        model.joints.push_back(std::move(joint));
    }
    for (auto& vertex : model.vertices) {
        float f = std::clamp(vertex.uv[1] * 4, 0.f, 4.f);
        int i = std::min(3, int(f));
        vertex.joints = {std::uint8_t(i), std::uint8_t(i + 1), 0, 0};
        vertex.weights = {1 - (f - i), f - i, 0, 0};
    }
}
void Motion::Spring::advance(double target, double frequency, double dt) {
    // Semi-implicit integration with bounded steps and slightly undercritical damping.
    speed += dt * (frequency * frequency * (target - value) - 1.4 * frequency * speed);
    value += dt * speed;
}
void Motion::advance(const veg::Assembly& plant, veg::Frame frame, double scale) {
    double dt = frame.seconds - time;
    if (dt == 0 && wind == frame.wind && touch == frame.contact && lastScale == scale) {
        return;
    }
    if (time < 0 || dt < 0 || dt > .2 || dt == 0) {
        // Seeking or editing a paused frame has bounded cost, even late in a long play session.
        blades = {};
        head = {};
        dt = .5;
    }
    lastScale = scale;
    wind = frame.wind;
    touch = frame.contact;
    time = frame.seconds;
    int steps = std::clamp(int(std::ceil(dt * 120)), 1, 60);
    double h = dt / steps;
    std::array<int, 67> counts{};
    for (size_t i = 0; i < plant.organs.size() && i < counts.size(); ++i) {
        const auto& n = plant.organs[i];
        if (!n.visible || (n.kind != veg::OrganKind::Petal && n.kind != veg::OrganKind::Leaf)) {
            continue;
        }
        double pixels = scale * std::hypot(n.tip.x, n.tip.y);
        counts[i] = pixels < 90 ? 0 : pixels < 200 ? 1 : 4;
    }
    const auto& f = plant.form;
    for (int step = 1; step <= steps; ++step) {
        double t = time - dt + step * h;
        auto gust = [&](double x, double y) {
            double phase = t * 2.2 - x * 2.7 + y * .48;
            double wave = std::max(0., std::sin(phase));
            return wind * (.47 * std::sin(.74 * t - x) + .73 * wave * wave * wave * wave);
        };
        auto crown = f.axis.back();
        double impulse = gust(crown.x, crown.y) + touch;
        head.advance(impulse, 10, h);
        for (size_t i = 0; i < plant.organs.size() && i < blades.size(); ++i) {
            const auto& n = plant.organs[i];
            bool petal = n.kind == veg::OrganKind::Petal;
            if (!counts[i]) {
                continue;
            }
            double x = n.tip.x + f.axis[int(n.tip.segment)].x, y = n.tip.arc + n.tip.y;
            double local = gust(x, y) + .14 * wind * std::sin(6.7 * t + n.tip.phase + 5 * x + 2 * y);
            double parent = petal ? head.value : gust(x, n.tip.arc) + touch * .72;
            double bend =
                (petal ? .08 : .155) * (local + .56 * parent + touch * .51) + .07 * (parent - impulse);
            double roll = (.11 * local + .13 * parent) * std::sin(n.tip.phase + 1.3 * x + .67);
            auto& controls = blades[i].controls;
            int count = counts[i];
            for (int j = 0; j < count; ++j) {
                auto& c = controls[j];
                double frequency = (petal ? 24. : 18.) - 1.6 * j;
                c.bend.advance(bend, frequency, h);
                c.twist.advance(roll, frequency + 2, h);
                bend = .72 * c.bend.value + .28 * bend;
                roll = .66 * c.twist.value + .34 * roll;
            }
            if (count == 1) {
                std::fill(controls.begin() + 1, controls.end(), controls.front());
            }
        }
    }
}
BladePose Motion::palette(size_t organ, const prkos::model::JointMatrix& base, double length,
                          double pixels) const {
    BladePose result{};
    result[0] = base;
    auto& blade = blades.at(organ);
    double fade = std::clamp((pixels - 90) / 160., 0., 1.);
    double x = 0, y = 0;
    for (int i = 1; i <= 4; ++i) {
        double t = i * .25;
        const auto& c = blade.controls[i - 1];
        double bend = c.bend.value * t * fade, roll = c.twist.value * t * fade;
        double a = std::cos(bend), b = std::sin(bend), u = std::cos(roll), v = std::sin(roll);
        // Integrate unit directions to keep the chord length of every moving section fixed.
        x += length * .25 * b;
        y += length * .25 * a;
        for (int j : {0, 4, 8}) {
            auto& out = result[i];
            double across = base[j] * a - base[j + 1] * b;
            out[j] = float(across * u + base[j + 2] * v);
            out[j + 1] = float(base[j] * b + base[j + 1] * a);
            out[j + 2] = float(base[j + 2] * u - across * v);
            out[j + 3] = float(base[j + 3] + base[j] * x + base[j + 1] * y - out[j + 1] * (t * length));
        }
    }
    return result;
}
} // namespace prkos::vegetation
