// Cost of three CPU reference layouts along the same 100 m line. This isolates
// sampling and deformation from the separate question of fragment coverage.
#include "prkos/sokrat/samples.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {
struct Root {
    double x, phase;
};
struct Point {
    double x, y;
};
struct Field {
    const char* name;
    int count, bladesPerRoot;
    double spacing;
    int triangles;
};

void run(Field field) {
    std::vector<Root> roots;
    for (int i = 0; i < field.count; ++i) {
        double x = (i + (field.bladesPerRoot ? .5 : 0)) * field.spacing;
        roots.push_back({x, .35 * x});
    }
    const int perRoot = field.bladesPerRoot ? 3 * field.bladesPerRoot : 3;
    std::vector<Point> vertices(perRoot * roots.size());
    prkos::sokrat::Samples samples(600);
    double checksum = 0;
    for (int frame = 0; frame < 720; ++frame) {
        const auto start = std::chrono::steady_clock::now();
        const double seconds = frame / 60.;
        const double front = seconds * 10;
        size_t next = 0;
        for (auto root : roots) {
            const auto height = .25 * std::clamp(front - root.x, 0., 1.);
            const double wind = .45 * std::sin(root.phase - 2.2 * seconds);
            if (field.bladesPerRoot == 0) {
                vertices[next++] = {root.x, 0};
                vertices[next++] = {root.x + height * wind * .3, height * std::sqrt(.25 - .09 * wind * wind)};
                vertices[next++] = {root.x + height * wind, height * std::sqrt(1 - wind * wind)};
            } else {
                for (int j = 0; j < field.bladesPerRoot; ++j) {
                    const double x = root.x + (double(j) + .5 - .5 * field.bladesPerRoot) * .01;
                    vertices[next++] = {x - .005, 0};
                    vertices[next++] = {x + .005, 0};
                    vertices[next++] = {x + height * wind, height * std::sqrt(1 - wind * wind)};
                }
            }
        }
        auto elapsed = std::chrono::steady_clock::now() - start;
        if (frame >= 120) {
            samples.add(std::chrono::duration<double, std::micro>(elapsed).count());
        }
        for (auto v : vertices) {
            checksum += v.y + v.x;
        }
    }
    if (!std::isfinite(checksum) || vertices.back().y <= 0) {
        throw std::runtime_error("invalid grass geometry");
    }
    std::cout << field.name << "  roots " << roots.size() << "  vertices " << vertices.size()
              << "  triangles " << field.triangles << "  CPU us median " << samples.percentile(.5) << "  p95 "
              << samples.percentile(.95) << "  p99 " << samples.percentile(.99) << "  checksum " << checksum
              << "\n";
}
} // namespace
int main() {
    run({"blades", 10000, 1, .01, 10000});
    run({"tufts", 1000, 10, .1, 10000});
    run({"strip", 401, 0, .25, 1600});
}
