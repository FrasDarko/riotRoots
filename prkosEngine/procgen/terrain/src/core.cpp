// Port of src/core.js (Rock.core). Keep the order of floating-point operations: see DETERMINISM.md.
#include "prkos/procgen/terrain/core.hpp"

#include <algorithm>
#include <limits>
#include <utility>

namespace prkos::terrain::core {
std::uint32_t ihash(jsm::Int32 x, jsm::Int32 y, jsm::Int32 s) {
    std::uint32_t h = static_cast<std::uint32_t>(x.value) * 374761393u +
                      static_cast<std::uint32_t>(y.value) * 668265263u +
                      static_cast<std::uint32_t>(s.value) * 1442695041u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h = (h ^ (h >> 16)) * 0x85ebca6bu;
    return h ^ (h >> 15);
}

namespace {
constexpr double GX[8] = {1, -1, 0, 0, 0.7071, -0.7071, 0.7071, -0.7071};
constexpr double GY[8] = {0, 0, 1, -1, 0.7071, 0.7071, -0.7071, -0.7071};
} // namespace
double perlin(double x, double y, jsm::Int32 s) {
    // The lattice coordinates stay doubles, as in the reference; ihash wraps them to 32 bits.
    const double ix = std::floor(x), iy = std::floor(y);
    const double fx = x - ix, fy = y - iy;
    const unsigned h00 = ihash(ix, iy, s) & 7, h10 = ihash(ix + 1, iy, s) & 7;
    const unsigned h01 = ihash(ix, iy + 1, s) & 7, h11 = ihash(ix + 1, iy + 1, s) & 7;
    const double n00 = GX[h00] * fx + GY[h00] * fy;
    const double n10 = GX[h10] * (fx - 1) + GY[h10] * fy;
    const double n01 = GX[h01] * fx + GY[h01] * (fy - 1);
    const double n11 = GX[h11] * (fx - 1) + GY[h11] * (fy - 1);
    const double u = fx * fx * fx * (fx * (fx * 6 - 15) + 10);
    const double v = fy * fy * fy * (fy * (fy * 6 - 15) + 10);
    const double a = n00 + (n10 - n00) * u, b = n01 + (n11 - n01) * u;
    return (a + (b - a) * v) * 1.4;
}

MonotoneSampler::MonotoneSampler(const std::vector<Point>& points) {
    const size_t n = points.size();
    xs.reserve(n);
    ys.reserve(n);
    for (const auto& p : points) {
        xs.push_back(p.x);
        ys.push_back(p.y);
    }
    if (n == 1) {
        return;
    }
    std::vector<double> d;
    m.assign(n, 0.0);
    for (size_t i = 0; i + 1 < n; i++) {
        d.push_back((ys[i + 1] - ys[i]) / std::max(1e-6, xs[i + 1] - xs[i]));
    }
    m[0] = d[0];
    m[n - 1] = d[n - 2];
    for (size_t i = 1; i + 1 < n; i++) {
        m[i] = d[i - 1] * d[i] <= 0 ? 0 : (d[i - 1] + d[i]) / 2;
    }
    for (size_t i = 0; i + 1 < n; i++) {
        if (d[i] == 0) {
            m[i] = 0;
            m[i + 1] = 0;
            continue;
        }
        const double a = m[i] / d[i], b = m[i + 1] / d[i], s = a * a + b * b;
        if (s > 9) {
            const double t = 3 / std::sqrt(s);
            m[i] = t * a * d[i];
            m[i + 1] = t * b * d[i];
        }
    }
}
double MonotoneSampler::operator()(double x) const {
    const size_t n = xs.size();
    if (n == 1) {
        return ys[0];
    }
    if (x <= xs[0]) {
        return ys[0];
    }
    if (x >= xs[n - 1]) {
        return ys[n - 1];
    }
    size_t lo = 0, hi = n - 1;
    while (hi - lo > 1) {
        const size_t mid = (lo + hi) >> 1;
        if (xs[mid] <= x) {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    const double h = xs[hi] - xs[lo], t = (x - xs[lo]) / h, t2 = t * t, t3 = t2 * t;
    return (2 * t3 - 3 * t2 + 1) * ys[lo] + (t3 - 2 * t2 + t) * h * m[lo] + (-2 * t3 + 3 * t2) * ys[hi] +
           (t3 - t2) * h * m[hi];
}

std::vector<float> chamferDT(const std::vector<std::uint8_t>& mask, int w, int h, double unit) {
    const double INF = 1e9;
    std::vector<float> d(static_cast<size_t>(w) * static_cast<size_t>(h));
    for (int i = 0; i < w * h; i++) {
        d[i] = mask[i] ? static_cast<float>(INF) : 0.0f;
    }
    // Sums are formed in double and rounded to float only when stored, as with a Float32Array.
    const double D1 = unit, D2 = unit * jsm::SQRT2;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            const int i = y * w + x;
            double v = d[i];
            if (v == 0) {
                continue;
            }
            if (x > 0 && d[i - 1] + D1 < v) {
                v = d[i - 1] + D1;
            }
            if (y > 0) {
                if (d[i - w] + D1 < v) {
                    v = d[i - w] + D1;
                }
                if (x > 0 && d[i - w - 1] + D2 < v) {
                    v = d[i - w - 1] + D2;
                }
                if (x < w - 1 && d[i - w + 1] + D2 < v) {
                    v = d[i - w + 1] + D2;
                }
            }
            d[i] = static_cast<float>(v);
        }
    }
    for (int y = h - 1; y >= 0; y--) {
        for (int x = w - 1; x >= 0; x--) {
            const int i = y * w + x;
            double v = d[i];
            if (v == 0) {
                continue;
            }
            if (x < w - 1 && d[i + 1] + D1 < v) {
                v = d[i + 1] + D1;
            }
            if (y < h - 1) {
                if (d[i + w] + D1 < v) {
                    v = d[i + w] + D1;
                }
                if (x < w - 1 && d[i + w + 1] + D2 < v) {
                    v = d[i + w + 1] + D2;
                }
                if (x > 0 && d[i + w - 1] + D2 < v) {
                    v = d[i + w - 1] + D2;
                }
            }
            d[i] = static_cast<float>(v);
        }
    }
    return d;
}

namespace {
// `a` is a Float32Array or a plain array in the reference; the copy it reads from is always float.
template <typename T> void boxBlur(std::vector<T>& a, int r) {
    const int n = static_cast<int>(a.size());
    if (n < 3 || r < 1) {
        return;
    }
    std::vector<float> src(a.begin(), a.end());
    const double inv = 1.0 / (2 * r + 1);
    double acc = 0;
    for (int k = -r; k <= r; k++) {
        acc += src[static_cast<size_t>(std::clamp(k, 0, n - 1))];
    }
    for (int i = 0; i < n; i++) {
        a[i] = static_cast<T>(acc * inv);
        acc += static_cast<double>(src[std::min(n - 1, i + r + 1)]) -
               static_cast<double>(src[std::max(0, i - r)]);
    }
}
} // namespace
void blur1D(std::vector<float>& a, int r) {
    boxBlur(a, r);
}
void blur1D(std::vector<double>& a, int r) {
    boxBlur(a, r);
}

double ringArea(const Ring& r) {
    double a = 0;
    for (size_t i = 0, n = r.size(); i < n; i += 2) {
        const size_t j = (i + 2) % n;
        a += r[i] * r[j + 1] - r[j] * r[i + 1];
    }
    return a / 2;
}
std::array<double, 4> ringBBox(const Ring& r) {
    const double inf = std::numeric_limits<double>::infinity();
    double x0 = inf, y0 = inf, x1 = -inf, y1 = -inf;
    for (size_t i = 0; i < r.size(); i += 2) {
        const double x = r[i], y = r[i + 1];
        if (x < x0) {
            x0 = x;
        }
        if (x > x1) {
            x1 = x;
        }
        if (y < y0) {
            y0 = y;
        }
        if (y > y1) {
            y1 = y;
        }
    }
    return {x0, y0, x1, y1};
}
Ring reverseRing(const Ring& r) {
    Ring o;
    o.reserve(r.size());
    for (size_t i = r.size(); i >= 2; i -= 2) {
        o.push_back(r[i - 2]);
        o.push_back(r[i - 1]);
    }
    return o;
}
bool pointInRings(const Rings& rings, double x, double y) {
    bool inside = false;
    for (const auto& r : rings) {
        const size_t n = r.size();
        if (n < 2) {
            continue;
        }
        for (size_t i = 0, j = n - 2; i < n; j = i, i += 2) {
            const double yi = r[i + 1], yj = r[j + 1];
            if ((yi > y) != (yj > y) && x < (r[j] - r[i]) * (y - yi) / (yj - yi) + r[i]) {
                inside = !inside;
            }
        }
    }
    return inside;
}
Ring simplifyRing(const Ring& p, double eps) {
    const int n = static_cast<int>(p.size() / 2);
    if (n < 4) {
        return p;
    }
    int far = 0;
    double fd = -1; // start: the point farthest from the first one (stable split)
    for (int i = 1; i < n; i++) {
        const double dx = p[2 * i] - p[0], dy = p[2 * i + 1] - p[1];
        const double d = dx * dx + dy * dy;
        if (d > fd) {
            fd = d;
            far = i;
        }
    }
    std::vector<std::uint8_t> keep(static_cast<size_t>(n) + 1);
    keep[0] = keep[far] = keep[n] = 1;
    const auto X = [&](int i) { return p[2 * (i % n)]; };
    const auto Y = [&](int i) { return p[2 * (i % n) + 1]; };
    std::vector<std::pair<int, int>> stack{{0, far}, {far, n}};
    while (!stack.empty()) {
        const auto [a, b] = stack.back();
        stack.pop_back();
        if (b - a < 2) {
            continue;
        }
        const double ax = X(a), ay = Y(a), dx = X(b) - ax, dy = Y(b) - ay;
        double len = jsm::hypot(dx, dy);
        if (len == 0) {
            len = 1e-9;
        }
        int im = -1;
        double dm = 0;
        for (int i = a + 1; i < b; i++) {
            const double d = std::abs((X(i) - ax) * dy - (Y(i) - ay) * dx) / len;
            if (d > dm) {
                dm = d;
                im = i;
            }
        }
        if (dm > eps) {
            keep[im] = 1;
            stack.push_back({a, im});
            stack.push_back({im, b});
        }
    }
    Ring out;
    for (int i = 0; i < n; i++) {
        if (keep[i]) {
            out.push_back(r2(p[2 * i]));
            out.push_back(r2(p[2 * i + 1]));
        }
    }
    return out;
}
Ring ellipseRing(double cx, double cy, double rx, double ry, double rot, int n) {
    const double ca = jsm::cos(rot), sa = jsm::sin(rot);
    Ring out;
    out.reserve(static_cast<size_t>(n) * 2);
    for (int k = 0; k < n; k++) {
        const double t = static_cast<double>(k) / n * jsm::PI * 2, x = jsm::cos(t) * rx, y = jsm::sin(t) * ry;
        out.push_back(r2(cx + x * ca - y * sa));
        out.push_back(r2(cy + x * sa + y * ca));
    }
    return out;
}
Ring sweptEllipseRing(double cx, double cy, double rx, double ry, double rot, double sx, double sy, int n,
                      const std::function<double(double)>& wob) {
    const double ca = jsm::cos(rot), sa = jsm::sin(rot);
    const auto P = [&](double t) {
        const double o = wob ? wob(t) : 0, x = jsm::cos(t) * (rx + o), y = jsm::sin(t) * (ry + o);
        return std::pair<double, double>{cx + x * ca - y * sa, cy + x * sa + y * ca};
    };
    Ring pts;
    if (jsm::hypot(sx, sy) < 1e-6) {
        for (int k = 0; k < n; k++) {
            const auto p = P(static_cast<double>(k) / n * jsm::PI * 2);
            pts.push_back(r2(p.first));
            pts.push_back(r2(p.second));
        }
        return pts;
    }
    // the sweep in the ellipse frame, per radius
    const double a = (sx * ca + sy * sa) / rx, b = (-sx * sa + sy * ca) / ry;
    const double t1 = jsm::atan2(-a, b); // normal . sweep > 0 on (t1, t1 + pi)
    const int h = n >> 1;
    for (int k = 0; k < n; k++) {
        const auto p = P(t1 + static_cast<double>(k) / n * jsm::PI * 2);
        if (k == 0) {
            pts.insert(pts.end(), {p.first, p.second, p.first + sx, p.second + sy});
        } else if (k < h) {
            pts.insert(pts.end(), {p.first + sx, p.second + sy});
        } else if (k == h) {
            pts.insert(pts.end(), {p.first + sx, p.second + sy, p.first, p.second});
        } else {
            pts.insert(pts.end(), {p.first, p.second});
        }
    }
    for (double& v : pts) {
        v = r2(v);
    }
    return pts;
}
} // namespace prkos::terrain::core
