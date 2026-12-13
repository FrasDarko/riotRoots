// Writes riotEngine/tests/fixtures/terrain/trace-reference.json: outlines traced by
// Rock.trace.gridContours for analytic shapes, which terrain_trace_tests reproduces bit for bit.
//
//     tools/terrain-reference/jsrun.sh tools/terrain-reference/traceReference.js \
//         > riotEngine/tests/fixtures/terrain/trace-reference.json
//
// The shapes use only +, -, * and comparisons, so that both sides evaluate them identically.
// traceTests.cpp holds the same table under the same names.
const sq = v => v * v;
const SHAPES = {
  // a disc well inside the grid
  disc: (x, y) => sq(x - 50.3) + sq(y - 40.7) < sq(30.2),
  // a ring: the outline of the hole must come out reversed
  annulus: (x, y) => { const d = sq(x - 61) + sq(y - 47.5); return d < sq(36) && d > sq(14.5); },
  // two opposite quadrants meeting in a point inside a cell: a saddle, decided by the cell centre
  quadrants: (x, y) => (x - 50.2) * (y - 40.9) > 0 && sq(x - 50.2) + sq(y - 40.9) < sq(33),
  // a half plane cut off by the border of the grid: the outline runs along the border
  slope: (x, y) => y > 30 + 0.21 * x,
  // discs smaller than the area threshold, a thin bar, and one large disc: specks are dropped
  specks: (x, y) => sq(x - 20) + sq(y - 20) < 0.3 || sq(x - 70.4) + sq(y - 33.1) < sq(16.3) ||
    (x > 30 && x < 55 && y > 60.2 && y < 61.1),
  // a lattice of blobs: many rings, their order is the order in which the cells are visited
  lattice: (x, y) => { const u = x - 24 * Math.floor(x / 24) - 12, v = y - 20 * Math.floor(y / 20) - 10; return sq(u) + sq(v) * 1.7 < 61; },
};
const CASES = [
  ['disc', 1.5, 2.5, 40, 30, 3, 5, 0.5],
  ['disc', 0, 0, 60, 45, 2, 4, 0.6],
  ['annulus', 3.25, 1.75, 50, 40, 2.5, 5, 0.35],
  ['quadrants', 2, 3, 34, 27, 3, 5, 0.5],
  ['slope', 0, 0, 30, 25, 4, 5, 0.5],
  ['specks', 0.5, 0.5, 60, 45, 1.5, 4, 0.6],
  ['lattice', 0, 0, 80, 60, 1.5, 3, 0.8],
];
const out = { cases: [] };
for (const [shape, x0, y0, nx, ny, grid, steps, eps] of CASES) {
  const inside = SHAPES[shape], mask = new Uint8Array(nx * ny);
  for (let j = 0; j < ny; j++) for (let i = 0; i < nx; i++) mask[j * nx + i] = inside(x0 + i * grid, y0 + j * grid) ? 1 : 0;
  out.cases.push({ shape, x0, y0, nx, ny, grid, steps, eps, rings: Rock.trace.gridContours(x0, y0, nx, ny, grid, mask, inside, steps, eps) });
}
print(JSON.stringify(out));
