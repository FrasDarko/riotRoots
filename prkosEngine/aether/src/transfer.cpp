// The CPU reference of the light transfer. Written for clarity and for comparison with the GPU's shaders,
// which follow the same records, branches and order of work (rhrcLeaves, rhrcUp, rhrcDown, rhrcResolve).
#include "prkos/aether/transfer.hpp"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace prkos::aether {
namespace {
constexpr double twoPi = 6.283185307179586;

/// The records of one level of one orientation: blocks of length m, offsets -m..m, rows of the cross axis.
struct Level {
    int m = 1, blocks = 1, rows = 1;
    std::vector<Rgb> left, right; ///< L and R.
    std::vector<float> through;   ///< T.

    Level(int length, int n, int crossRows) : m(length), blocks(n / length), rows(crossRows) {
        const std::size_t size = std::size_t(blocks) * std::size_t(2 * m + 1) * std::size_t(rows);
        left.resize(size);
        right.resize(size);
        through.resize(size);
    }
    std::size_t at(int block, int d, int y) const {
        return (std::size_t(block) * std::size_t(2 * m + 1) + std::size_t(d + m)) * std::size_t(rows) +
               std::size_t(y);
    }
};

/// Light arriving at the records of one level during the down pass, and their measure.
struct Down {
    std::vector<Rgb> fromLeft, fromRight; ///< I_L, I_R
    std::vector<float> measure;           ///< M
    explicit Down(std::size_t size) : fromLeft(size), fromRight(size), measure(size) {}
};

Rgb scaled(Rgb c, float s) {
    return c * s;
}

/// One orientation. `cell(x, y)` gives (S, T) for main coordinate x < W and cross coordinate y < H;
/// `deposit(x, y, light, measure)` receives the sum over the leaves of the cell.
template <class Cell, class Deposit> void orientation(int W, int H, Cell cell, Order order, Deposit deposit) {
    const int n = nextPowerOfTwo(std::max(W, 1));
    const int rows = H + 1; // the extra row absorbs everything: no light wraps across the cross axis
    if (n == 1 || H <= 0) {
        return; // a single cell along the main axis exchanges nothing with itself
    }

    // Leaves: L = R = S, T of the cell, for d = -1, 0, 1. Padding and the extra row are black and opaque.
    std::vector<Level> levels;
    levels.emplace_back(1, n, rows);
    {
        Level& leaf = levels.back();
        for (int x = 0; x < n; x++) {
            for (int y = 0; y < rows; y++) {
                Rgb s{};
                float t = 0;
                if (x < W && y < H) {
                    const auto [cs, ct] = cell(x, y);
                    s = cs;
                    t = ct;
                }
                for (int d = -1; d <= 1; d++) {
                    const std::size_t i = leaf.at(x, d, y);
                    leaf.left[i] = s;
                    leaf.right[i] = s;
                    leaf.through[i] = t;
                }
            }
        }
    }

    // Up: one record of length 2m from two of length m, over the branches. Levels up to N/2 are kept for
    // the down pass; the top's own L, R and T are never needed when nothing comes in from outside.
    for (int m = 1; 2 * m < n; m *= 2) {
        Level parent(2 * m, n, rows);
        const Level& child = levels.back();
        for (int p = 0; p < parent.blocks; p++) {
            for (int d = -2 * m; d <= 2 * m; d++) {
                const Branches br = branches(d, m);
                for (int y = 0; y < rows; y++) {
                    Rgb l{}, r{};
                    float t = 0;
                    for (int k = 0; k < br.count; k++) {
                        const Branch& b = br.list[std::size_t(k)];
                        const std::size_t A = child.at(2 * p, b.a, y);
                        const std::size_t B = child.at(2 * p + 1, b.b, positiveMod(y + b.a, rows));
                        l += scaled(child.left[A] + scaled(child.left[B], child.through[A]), b.w);
                        r += scaled(child.right[B] + scaled(child.right[A], child.through[B]), b.w);
                        t += b.w * child.through[A] * child.through[B];
                    }
                    const std::size_t i = parent.at(p, d, y);
                    parent.left[i] = l;
                    parent.right[i] = r;
                    parent.through[i] = t;
                }
            }
        }
        levels.push_back(std::move(parent));
    }

    // Top: no light comes in from outside; every line gets its measure.
    Down top(std::size_t(2 * n + 1) * std::size_t(rows));
    for (int d = -n; d <= n; d++) {
        const double s = double(d) / n;
        // The two diagonals belong to both orientations: each counts them half.
        const double e = std::abs(d) == n ? .5 : 1;
        const auto measure = float(e / (twoPi * n * std::pow(1 + s * s, 1.5)));
        for (int y = 0; y < rows; y++) {
            top.measure[std::size_t(d + n) * std::size_t(rows) + std::size_t(y)] = measure;
        }
    }

    // Down: from the top to the leaves, one level at a time.
    Down parentDown = std::move(top);
    for (std::size_t li = levels.size(); li-- > 0;) {
        const Level& child = levels[li];
        const int m = child.m;
        Down childDown(child.left.size());
        const auto parentAt = [&](int p, int d, int y) {
            return (std::size_t(p) * std::size_t(4 * m + 1) + std::size_t(d + 2 * m)) * std::size_t(rows) +
                   std::size_t(y);
        };
        if (order == Order::Scatter) {
            // Literally the formulas: every parent adds into its children.
            for (int p = 0; p < n / (2 * m); p++) {
                for (int d = -2 * m; d <= 2 * m; d++) {
                    const Branches br = branches(d, m);
                    for (int y = 0; y < rows; y++) {
                        const std::size_t pi = parentAt(p, d, y);
                        const Rgb il = parentDown.fromLeft[pi], ir = parentDown.fromRight[pi];
                        const float mm = parentDown.measure[pi];
                        for (int k = 0; k < br.count; k++) {
                            const Branch& b = br.list[std::size_t(k)];
                            const std::size_t A = child.at(2 * p, b.a, y);
                            const std::size_t B = child.at(2 * p + 1, b.b, positiveMod(y + b.a, rows));
                            const float q = b.w * mm;
                            childDown.measure[A] += q;
                            childDown.measure[B] += q;
                            childDown.fromLeft[A] += scaled(il, b.w);
                            childDown.fromRight[A] +=
                                scaled(ir, b.w * child.through[B]) + scaled(child.left[B], q);
                            childDown.fromLeft[B] +=
                                scaled(il, b.w * child.through[A]) + scaled(child.right[A], q);
                            childDown.fromRight[B] += scaled(ir, b.w);
                        }
                    }
                }
            }
        } else {
            // As the GPU: each child record finds the parents that branch into it (offsets 2o-2 .. 2o+2) and
            // sums what they pass on. A right child's parent starts a rows earlier: yParent = y - a.
            for (int blk = 0; blk < child.blocks; blk++) {
                const int p = blk / 2;
                const bool leftChild = blk % 2 == 0;
                for (int o = -m; o <= m; o++) {
                    for (int y = 0; y < rows; y++) {
                        Rgb il{}, ir{};
                        float mm = 0;
                        for (int d = 2 * o - 2; d <= 2 * o + 2; d++) {
                            if (d < -2 * m || d > 2 * m) {
                                continue;
                            }
                            const Branches br = branches(d, m);
                            for (int k = 0; k < br.count; k++) {
                                const Branch& b = br.list[std::size_t(k)];
                                if (leftChild && b.a == o) {
                                    const std::size_t pi = parentAt(p, d, y);
                                    const std::size_t B =
                                        child.at(2 * p + 1, b.b, positiveMod(y + b.a, rows));
                                    const float q = b.w * parentDown.measure[pi];
                                    mm += q;
                                    il += scaled(parentDown.fromLeft[pi], b.w);
                                    ir += scaled(parentDown.fromRight[pi], b.w * child.through[B]) +
                                          scaled(child.left[B], q);
                                } else if (!leftChild && b.b == o) {
                                    const int py = positiveMod(y - b.a, rows);
                                    const std::size_t pi = parentAt(p, d, py);
                                    const std::size_t A = child.at(2 * p, b.a, py);
                                    const float q = b.w * parentDown.measure[pi];
                                    mm += q;
                                    il += scaled(parentDown.fromLeft[pi], b.w * child.through[A]) +
                                          scaled(child.right[A], q);
                                    ir += scaled(parentDown.fromRight[pi], b.w);
                                }
                            }
                        }
                        const std::size_t i = child.at(blk, o, y);
                        childDown.fromLeft[i] = il;
                        childDown.fromRight[i] = ir;
                        childDown.measure[i] = mm;
                    }
                }
            }
        }
        parentDown = std::move(childDown);
        // An up level is no longer read once its own down pass is done: give its memory back early.
        levels[li] = Level(1, 1, 1);
        if (li == 0) {
            // parentDown now holds the leaves (m = 1): sum each cell's three leaves.
            const Level leafShape(1, n, rows);
            for (int x = 0; x < W; x++) {
                for (int y = 0; y < H; y++) {
                    Rgb light{};
                    float measure = 0;
                    for (int d = -1; d <= 1; d++) {
                        const std::size_t i = leafShape.at(x, d, y);
                        light += parentDown.fromLeft[i] + parentDown.fromRight[i];
                        measure += parentDown.measure[i];
                    }
                    deposit(x, y, light, measure);
                }
            }
        }
    }
}
} // namespace

float cellTransmittance(float coverage, float density, float sigmaT, float stepM) {
    const float open = 1 - clampFinite(coverage, 0.f, 1.f);
    const float rho = density > 0 && std::isfinite(density) ? density : 0.f;
    return clampFinite(open * std::exp(-sigmaT * rho * stepM), 0.f, 1.f);
}

Branches branches(int d, int m) {
    Branches out;
    if (d == 2 * m || d == -2 * m) {
        out.list[0] = {d / 2, d / 2, 1.f};
        out.count = 1;
    } else if (positiveMod(d, 2) == 1) {
        const int k = floorDiv(d, 2);
        out.list[0] = {k, k + 1, .5f};
        out.list[1] = {k + 1, k, .5f};
        out.count = 2;
    } else {
        const int k = d / 2; // even: exact either way
        out.list[0] = {k, k, .75f};
        out.list[1] = {k - 1, k + 1, .125f};
        out.list[2] = {k + 1, k - 1, .125f};
        out.count = 3;
    }
    return out;
}

Grid<Rgb> transferLight(const TransferImage& image, double cellM, Order order) {
    const GridSize size = image.size();
    Grid<Rgb> light(size);
    const auto scale = float(1 / (cellM > 0 ? cellM : 1));
    // Main axis x.
    orientation(
        size.width, size.height,
        [&](int x, int y) { return std::pair{image.emission.at(x, y), image.transmittance.at(x, y)}; }, order,
        [&](int x, int y, Rgb l, float) { light.at(x, y) += l * scale; });
    // Main axis y: the same with the coordinates swapped.
    orientation(
        size.height, size.width,
        [&](int x, int y) { return std::pair{image.emission.at(y, x), image.transmittance.at(y, x)}; }, order,
        [&](int x, int y, Rgb l, float) { light.at(y, x) += l * scale; });
    return light;
}

Grid<Rgb> transferOneOrientation(const TransferImage& image, Order order) {
    const GridSize size = image.size();
    Grid<Rgb> light(size);
    orientation(
        size.width, size.height,
        [&](int x, int y) { return std::pair{image.emission.at(x, y), image.transmittance.at(x, y)}; }, order,
        [&](int x, int y, Rgb l, float) { light.at(x, y) += l; });
    return light;
}

Grid<float> transferMeasure(GridSize size) {
    Grid<float> total(size);
    const auto open = [](int, int) { return std::pair{Rgb{}, 1.f}; };
    orientation(size.width, size.height, open, Order::Gather,
                [&](int x, int y, Rgb, float m) { total.at(x, y) += m; });
    orientation(size.height, size.width, open, Order::Gather,
                [&](int x, int y, Rgb, float m) { total.at(y, x) += m; });
    return total;
}

TransferMemory transferMemory(int main, int cross, int bytesPerRecord, int bytesPerDown) {
    TransferMemory out;
    out.mainLength = nextPowerOfTwo(std::max(main, 1));
    out.crossLength = cross + 1;
    for (int m = 1; m < out.mainLength; m *= 2) {
        const auto level = transferLevel(main, out.crossLength, m);
        if (m == 1) {
            out.leafRecords = level.upRecords;
        }
        out.upRecords += level.upRecords;
        out.largestLevel = std::max(out.largestLevel, level.upRecords);
        out.largestDown = std::max(out.largestDown, level.downRecords);
        // A partially filled level near the top can be larger than the leaves.
        auto& bytes = out.levels % 2 == 0 ? out.downABytes : out.downBBytes;
        bytes = std::max(bytes, level.downRecords * std::uint64_t(bytesPerDown));
        ++out.levels;
    }
    out.upBytes = out.upRecords * std::uint64_t(bytesPerRecord);
    out.downBytes = out.downABytes + out.downBBytes;
    return out;
}

TransferBuffers transferBuffers(GridSize size, int bytesPerRecord, int bytesPerDown) {
    const TransferMemory x = transferMemory(size.width, size.height, bytesPerRecord, bytesPerDown);
    const TransferMemory y = transferMemory(size.height, size.width, bytesPerRecord, bytesPerDown);
    return {x, y, std::max(x.upBytes, y.upBytes), std::max(x.downABytes, y.downABytes),
            std::max(x.downBBytes, y.downBBytes)};
}

std::uint64_t transferBytes(GridSize size, int bytesPerRecord, int bytesPerDown) {
    const auto buffers = transferBuffers(size, bytesPerRecord, bytesPerDown);
    return buffers.up + buffers.downA + buffers.downB;
}
} // namespace prkos::aether
