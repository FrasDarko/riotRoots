#include "grassAtlas.hpp"
#include "prkos/procgen/vegetation/grass.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace prkos::grass {
namespace {
constexpr double tau = 2 * std::numbers::pi;
double hash(int x, int y, unsigned seed) {
    unsigned v = seed + unsigned(x) * 2654435761u + unsigned(y) * 2246822519u;
    v = (v ^ (v >> 16)) * 0x7feb352du;
    v = (v ^ (v >> 15)) * 0x846ca68bu;
    return (v ^ (v >> 16)) / 4294967296.;
}
double fade(double x) {
    x = std::clamp(x, 0., 1.);
    return x * x * (3 - 2 * x);
}
double terrainNoise(double s, double d, unsigned seed) {
    int x = int(s), y = int(d);
    auto row = [&](int i) { return std::lerp(hash(x, i, seed), hash(x + 1, i, seed), fade(s - x)); };
    return std::lerp(row(y), row(y + 1), fade(d - y));
}
int priority(const Patch& p, int x, int y) {
    auto& m = *p.bed.region;
    double s = (x + .25 + .5 * hash(x, y, m.seed + 19)) * p.mask.q();
    double d = (y + .25 + .5 * hash(x, y, m.seed + 71)) * p.mask.q();
    double f = terrainNoise(s / .55, d / .30, m.seed);
    double slow = terrainNoise(s / 2.5, d / .85, m.seed + 413);
    double weight = d < .5 * p.depth(s) ? m.frontWeight() : 1 - m.frontWeight();
    return std::clamp(int(256 * (.80 * std::lerp(f, slow, m.clustering) + .20 * weight)), 0, 255);
}
Gap bounds(const Stroke& stroke) {
    Gap box{1e20, -1e20, 1e20, -1e20};
    auto b = stroke.brush;
    for (auto p : stroke.path) {
        double r = stroke.polygon ? 0 : .5 * p.scale * std::max(b.length, b.width) * (1 + b.irregularity);
        box.start = std::min(box.start, p.s - r);
        box.end = std::max(box.end, p.s + r);
        box.front = std::min(box.front, p.d - r);
        box.back = std::max(box.back, p.d + r);
    }
    return box;
}
bool inside(const Stroke& stroke, double s, double d) {
    bool odd = false;
    auto a = stroke.path.back();
    for (auto b : stroke.path) {
        if ((a.d > d) != (b.d > d) && s < a.s + (d - a.d) * (b.s - a.s) / (b.d - a.d)) {
            odd = !odd;
        }
        a = b;
    }
    return odd;
}
// Limit the subpixel work to the changed part of one page. Erasing a stroke can
// change any of its overlaps, so replay in document order within that rectangle.
void apply(const Patch& patch, Page& page, Gap clip, const Stroke& stroke) {
    int res = patch.mask.resolution;
    auto paint = [&](Gap box, auto hit) {
        int x0 = int(std::max(clip.start, box.start) * res), y0 = int(std::max(clip.front, box.front) * res);
        int x1 = int(std::ceil(std::min(clip.end, box.end) * res)),
            y1 = int(std::ceil(std::min(clip.back, box.back) * res));
        for (int x = x0; x < x1; ++x) {
            for (int y = y0; y < y1; ++y) {
                auto& cell = page.bits[patch.mask.offset(x, y)];
                if (cell == (stroke.erase ? 0 : 65535)) {
                    continue;
                }
                for (int j = 0; j < 16; ++j) {
                    int bit = 1 << j;
                    if (bool(cell & bit) != stroke.erase) {
                        continue;
                    }
                    double s = (x + ((j % 4) + .5) / 4) / res, d = (y + ((j / 4) + .5) / 4) / res;
                    if (hit(s, d) && patch.allowed(s, d)) {
                        cell ^= bit;
                    }
                }
            }
        }
    };
    if (stroke.polygon) {
        paint(bounds(stroke), [&](double s, double d) { return inside(stroke, s, d); });
        return;
    }
    const auto& b = stroke.brush;
    auto dab = [&](Point p) {
        double angle = (b.angle + p.twist) * tau / 360, c = std::cos(angle), sn = std::sin(angle);
        double r = .5 * std::max(b.length, b.width) * p.scale * (1 + b.irregularity);
        paint({p.s - r, p.s + r, p.d - r, p.d + r}, [&](double s, double d) {
            double x = s - p.s, y = d - p.d;
            double u = 2 * (x * c + y * sn) / (p.scale * b.length),
                   v = 2 * (y * c - x * sn) / (p.scale * b.width);
            double rr = u * u + v * v;
            if (rr <= (1 - b.irregularity) * (1 - b.irregularity)) {
                return true;
            }
            if (rr > (1 + b.irregularity) * (1 + b.irregularity)) {
                return false;
            }
            double a = std::atan2(v, u);
            auto ph = stroke.phases;
            double radius = 1 + b.irregularity * (.60 * std::cos(b.lobes * a + ph[0]) +
                                                  .28 * std::cos((b.lobes + 2) * a + ph[1]) +
                                                  .12 * std::cos((2 * b.lobes + 1) * a + ph[2]));
            return rr <= radius * radius;
        });
    };
    auto a = stroke.path.front();
    dab(a);
    for (size_t i = 1; i < stroke.path.size(); ++i) {
        auto z = stroke.path[i];
        double step = .25 * std::min(b.length, b.width) * std::min(a.scale, z.scale);
        int count = std::max(1, int(std::ceil(std::hypot(z.s - a.s, z.d - a.d) / step)));
        for (int k = 1; k <= count; ++k) {
            double f = double(k) / count;
            dab({std::lerp(a.s, z.s, f), std::lerp(a.d, z.d, f), std::lerp(a.scale, z.scale, f),
                 std::lerp(a.twist, z.twist, f)});
        }
        a = z;
    }
}
// Padding is read from the completed union, never from earlier page distances.
void chamfer(Mask& m, Key key, Page& page, int pad, double width) {
    int w = 8 * m.resolution, h = 2 * m.resolution, pitch = w + 2 * pad, rows = h + 2 * pad;
    std::vector<float> work(pitch * rows);
    for (int y = 0; y < rows; ++y) {
        for (int x = 0; x < pitch; ++x) {
            work[y * pitch + x] = m.occupied(key.first * w + x - pad, key.second * h + y - pad) ? 1e5f : 0;
        }
    }
    for (int dir : {1, -1}) {
        for (int y = 1; y < rows - 1; ++y) {
            for (int x = 1; x < pitch - 1; ++x) {
                int i = dir == 1 ? y * pitch + x : (rows - 1 - y) * pitch + pitch - 1 - x;
                int j = i - dir * pitch;
                work[i] = std::min({work[i], work[i - dir] + 1, work[j] + 1, work[j - 1] + 1.41421356f,
                                    work[j + 1] + 1.41421356f});
            }
        }
    }
    page.distance.resize(w * h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            page.distance[y * w + x] =
                float(std::clamp((work[(y + pad) * pitch + x + pad] - .5) * m.q(), 0., width));
        }
    }
}
} // namespace
Stroke stamp(std::uint32_t id, Brush brush, double s, double d) {
    Stroke stroke;
    stroke.id = id;
    stroke.brush = brush;
    stroke.path.push_back({s, d});
    for (unsigned j = 0; j < 3; ++j) {
        stroke.phases[j] = tau * std::uint32_t(brush.brushSeed * 2654435761u + j * 2246822519u) / 4294967296.;
    }
    return stroke;
}
void Surface::measure() {
    if (line.size() < 2) {
        throw std::invalid_argument("Grass needs a walk");
    }
    double arc = 0;
    line.front().arc = 0;
    for (size_t i = 1; i < line.size(); ++i) {
        auto& a = line[i - 1];
        auto& b = line[i];
        if (!(b.x > a.x)) {
            throw std::invalid_argument("Grass walk must increase in x");
        }
        arc += std::hypot(b.x - a.x, b.y - a.y);
        b.arc = arc;
    }
}
double Surface::arcAt(double x) const {
    auto it = std::clamp(std::ranges::upper_bound(line, x, {}, &Knot::x), line.begin() + 1, line.end() - 1);
    auto a = it[-1];
    return std::lerp(a.arc, it->arc, std::clamp((x - a.x) / (it->x - a.x), 0., 1.));
}
Sample Surface::project(double s, double d, double width) const {
    auto it = std::clamp(std::ranges::upper_bound(line, s, {}, &Knot::arc), line.begin() + 1, line.end() - 1);
    auto a = it[-1], b = *it;
    double span = b.arc - a.arc, t = std::clamp((s - a.arc) / span, 0., 1.);
    return {std::lerp(a.x, b.x, t), std::lerp(a.y, b.y, t) + below(d / width), (b.y - a.y) / span,
            (a.x - b.x) / span,
            s >= 0 && s <= line.back().arc && d >= 0 && d <= width &&
                (b.x - a.x) / span >= .6427876096865394};
}
double Patch::depth(double s) const {
    auto& w = bed.widths;
    if (w.empty()) {
        return bed.depth;
    }
    auto it = std::ranges::upper_bound(w, s, {}, [](auto k) { return k[0]; });
    if (it == w.begin()) {
        return w.front()[1];
    }
    if (it == w.end()) {
        return w.back()[1];
    }
    auto a = it[-1];
    return std::lerp(a[1], (*it)[1], (s - a[0]) / ((*it)[0] - a[0]));
}
bool Patch::allowed(double s, double d) const {
    if (depth(s) <= 0 || !surface.project(s, d, depth(s)).valid) {
        return false;
    }
    if (bed.region && !bed.region->outline.empty()) {
        auto& polygon = bed.region->outline;
        auto a = polygon.back();
        bool hit = false;
        for (auto b : polygon) {
            if ((a[1] > d) != (b[1] > d) && s < a[0] + (d - a[1]) * (b[0] - a[0]) / (b[1] - a[1]))
                hit = !hit;
            a = b;
        }
        if (!hit)
            return false;
    }
    return std::ranges::none_of(
        bed.gaps, [&](Gap b) { return s >= b.start && s < b.end && d >= b.front && d < b.back; });
}
std::uint16_t Mask::bits(int x, int y) const {
    if (x < 0 || y < 0) {
        return 0;
    }
    auto p = pages.find(key(x, y));
    return p == pages.end() ? 0 : p->second.bits[offset(x, y)];
}
int Mask::coverage(int x, int y) const {
    return (255 * std::popcount(bits(x, y)) + 8) / 16;
}
bool Mask::occupied(int x, int y) const {
    auto cell = bits(x, y);
    const int count = std::popcount(cell);
    if (count < 4 || count >= 8) {
        return count >= 8;
    }
    // A sub-threshold cell can carry an actual one-sample neck. Require a connected
    // subpixel path between opposite occupied neighbours, without growing either edge.
    auto across = [&](int before, int after, unsigned start, unsigned end) {
        if (std::popcount(unsigned(before)) < 8 || std::popcount(unsigned(after)) < 8) {
            return false;
        }
        unsigned reach = cell & start;
        while (reach) {
            if (reach & end) {
                return true;
            }
            unsigned horizontal = reach | ((reach & 0x7777) << 1) | ((reach & 0xeeee) >> 1);
            unsigned next = cell & (horizontal | (horizontal << 4) | (horizontal >> 4));
            if (next == reach) {
                break;
            }
            reach = next;
        }
        return false;
    };
    auto left = bits(x - 1, y), right = bits(x + 1, y);
    if (across(left, right, (left & 0x8888) >> 3, (right & 0x1111) << 3)) {
        return true;
    }
    auto top = bits(x, y - 1), bottom = bits(x, y + 1);
    return across(top, bottom, top >> 12, (bottom & 15) << 12);
}
float Mask::distance(int x, int y) const {
    if (x < 0 || y < 0) {
        return 0;
    }
    auto p = pages.find(key(x, y));
    return p == pages.end() ? 0 : p->second.distance[offset(x, y)];
}
std::uint64_t Mask::hash() const {
    std::uint64_t h = 14695981039346656037ull;
    for (auto& [key, page] : pages) {
        h = (h ^ key.first) * 1099511628211ull;
        h = (h ^ key.second) * 1099511628211ull;
        for (auto b : page.bits) {
            h = (h ^ b) * 1099511628211ull;
        }
    }
    return h;
}
double Patch::tallFraction() const {
    size_t den = 0, num = 0;
    for (auto& [key, p] : cover.pages)
        for (auto value : p.bits)
            den += std::popcount(value);
    for (auto& [key, p] : mask.pages)
        for (auto value : p.bits)
            num += std::popcount(value);
    return den ? double(num) / den : 0;
}
double Patch::landing(double s) const {
    if (!bed.region || bed.region->clearance == 0)
        return 1;
    double a = 1;
    for (double edge : bed.region->landings)
        a = std::min(a, fade(std::abs(s - edge) / std::max(.001, bed.region->clearance)));
    return a;
}
void Patch::rasterize(const Gap* changed) {
    if (style.profile && !bed.region)
        bed.region = style.profile->defaults;
    auto* region = bed.region ? &*bed.region : nullptr;
    if (region && region->threshold < 0)
        changed = nullptr;
    surface.measure();
    surface.front = bed.front;
    int r = bed.fine ? 32 : 16;
    if (mask.resolution != r) {
        mask.resolution = r;
        changed = nullptr;
    }
    int pad = int(std::ceil(style.edgeWidth * r)) + 2;
    ++mask.revision;
    if (!changed) {
        mask.pages.clear();
        cover.pages.clear();
        cover.resolution = r;
        slices.clear();
    }
    double width = bed.depth;
    for (auto k : bed.widths) {
        width = std::max(width, k[1]);
    }
    double length = surface.line.back().arc;
    Gap clip{0, length, 0, width};
    if (changed) {
        clip = {std::max(0., std::floor(changed->start * r) / r),
                std::min(length, std::ceil(changed->end * r) / r),
                std::max(0., std::floor(changed->front * r) / r),
                std::min(width, std::ceil(changed->back * r) / r)};
    }
    std::map<Key, std::vector<const Stroke*>> todo;
    auto visit = [&](Gap b, auto add) {
        for (int x = int(std::max(clip.start, b.start) / 8); x < std::ceil(std::min(clip.end, b.end) / 8);
             ++x) {
            for (int y = int(std::max(clip.front, b.front) / 2);
                 y < std::ceil(std::min(clip.back, b.back) / 2); ++y) {
                add(Key{x, y});
            }
        }
    };
    if (changed || region) {
        visit(clip, [&](Key k) { todo[k]; });
    }
    for (const auto& stroke : bed.strokes) {
        if (!stroke.path.empty()) {
            visit(bounds(stroke), [&](Key k) { todo[k].push_back(&stroke); });
        }
    }
    if (region) {
        // Count subpixels once for the initial fill. Brush edits reuse the authored threshold.
        std::array<size_t, 256> histogram{};
        size_t total = 0;
        for (auto& [key, edits] : todo) {
            auto& base = cover.pages[key];
            base.bits.resize(16 * r * r);
            int x0 = key.first * 8 * r, y0 = key.second * 2 * r;
            for (int j = std::max(y0, int(clip.front * r));
                 j < std::min(y0 + 2 * r, int(std::ceil(clip.back * r))); ++j)
                for (int i = std::max(x0, int(clip.start * r));
                     i < std::min(x0 + 8 * r, int(std::ceil(clip.end * r))); ++i) {
                    auto& cell = base.bits[mask.offset(i, j)];
                    cell = 0;
                    for (int bit = 0; bit < 16; ++bit) {
                        double s = (i + (.5 + bit % 4) / 4) / r, d = (j + (.5 + bit / 4) / 4) / r;
                        if (allowed(s, d))
                            cell |= std::uint16_t(1u << bit);
                    }
                    if (cell && region->threshold < 0) {
                        auto count = std::popcount(cell);
                        histogram[priority(*this, i, j)] += count;
                        total += count;
                    }
                }
        }
        if (region->threshold < 0) {
            region->threshold = 256;
            double target = total * region->target(), error = target;
            size_t sum = 0;
            for (int k = 255; k >= 0; --k) {
                sum += histogram[k];
                if (std::abs(sum - target) < error) {
                    error = std::abs(sum - target);
                    region->threshold = k;
                }
            }
        }
    }
    for (auto& [key, edits] : todo) {
        double x = key.first * 8, y = key.second * 2;
        Gap area{std::max(x, clip.start), std::min(x + 8, clip.end), std::max(y, clip.front),
                 std::min(y + 2, clip.back)};
        auto& p = mask.pages[key];
        p.bits.resize(16 * r * r);
        if (changed) {
            for (int j = int(area.front * r); j < std::ceil(area.back * r); ++j) {
                for (int i = int(area.start * r); i < std::ceil(area.end * r); ++i) {
                    p.bits[mask.offset(i, j)] = 0;
                }
            }
        }
        if (region) {
            auto& base = cover.pages.at(key);
            for (int j = int(area.front * r); j < std::ceil(area.back * r); ++j)
                for (int i = int(area.start * r); i < std::ceil(area.end * r); ++i) {
                    int at = mask.offset(i, j);
                    p.bits[at] =
                        base.bits[at] && priority(*this, i, j) >= region->threshold ? base.bits[at] : 0;
                }
            for (auto* stroke : edits)
                if (!stroke->erase)
                    apply(*this, p, area, *stroke);
            for (auto* stroke : edits)
                if (stroke->erase) {
                    apply(*this, p, area, *stroke);
                    apply(*this, base, area, *stroke);
                }
            if (std::ranges::none_of(base.bits, [](auto b) { return b != 0; })) {
                mask.pages.erase(key);
                cover.pages.erase(key);
            }
            continue;
        }
        for (auto* stroke : edits) {
            apply(*this, p, area, *stroke);
        }
        if (std::ranges::none_of(p.bits, [](auto b) { return b != 0; })) {
            mask.pages.erase(key);
        }
    }
    for (auto& [key, p] : mask.pages) {
        double x = key.first * 8, y = key.second * 2, h = double(pad) / r;
        if (x + 8 >= clip.start - h && x <= clip.end + h && y + 2 >= clip.front - h && y <= clip.back + h) {
            p.revision = mask.revision;
            chamfer(mask, key, p, pad, style.edgeWidth);
        }
    }
    if (changed) {
        double margin = double(pad + rootSpacing(style, r)) / r + shadeRadius;
        for (auto& [x, slice] : slices) {
            if (x * 8 + 8 >= clip.start - margin && x * 8 <= clip.end + margin) {
                slice.revision = 0;
            }
        }
    }
}
void Patch::append(Stroke stroke) {
    auto box = bounds(stroke);
    bed.strokes.push_back(std::move(stroke));
    rasterize(&box);
    mesh(false);
}
int Patch::components() const {
    std::set<Key> remaining;
    int r = mask.resolution;
    for (auto& [key, p] : mask.pages) {
        for (int i = 0; i < 16 * r * r; ++i) {
            int x = 8 * r * key.first + i % (8 * r), y = 2 * r * key.second + i / (8 * r);
            if (p.bits[i] && mask.occupied(x, y)) {
                remaining.emplace(x, y);
            }
        }
    }
    auto valid = [&](int x, int y) { return allowed((x + .5) / r, (y + .5) / r); };
    int count = 0;
    while (!remaining.empty()) {
        ++count;
        std::vector<Key> queue{*remaining.begin()};
        remaining.erase(remaining.begin());
        while (!queue.empty()) {
            auto [x, y] = queue.back();
            queue.pop_back();
            for (int i = x - 1; i <= x + 1; ++i) {
                for (int j = y - 1; j <= y + 1; ++j) {
                    if (i != x && j != y && !valid(x, j) && !valid(i, y)) {
                        continue;
                    }
                    if (remaining.erase({i, j})) {
                        queue.emplace_back(i, j);
                    }
                }
            }
        }
    }
    return count;
}
double Patch::bare(double start, double end) const {
    double area = 0, covered = 0;
    int r = mask.resolution;
    for (int x = int(start * r); x < end * r; ++x) {
        double span = std::min(end * r, x + 1.) - std::max(start * r, double(x));
        double w = depth((x + .5) / r) * r;
        area += span * w;
        for (int y = 0; y < w; ++y) {
            covered += span * std::popcount(mask.bits(x, y)) / 16;
        }
    }
    return 1 - covered / area;
}
} // namespace prkos::grass
