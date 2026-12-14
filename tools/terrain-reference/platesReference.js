// Writes riotEngine/tests/fixtures/terrain/plates-reference.json: fingerprints of the plates layer
// (Rock.plates.build, .body and .ground), which terrain_plates_tests reproduces bit for bit.
//
//     tools/terrain-reference/jsrun.sh tools/terrain-reference/platesReference.js \
//         > riotEngine/tests/fixtures/terrain/plates-reference.json
//
// Per layout (the seven golden cases, and a few with other parameters) the fixture holds the input
// (curves, parameters), two fingerprints of what the plates read (the layout summary of golden.js and
// the body's node mask, so that the test can tell an upstream difference from one in the plates), the
// outlines of the body's openings (the `voids` of Rock.plates.body, from the reference pipeline; one
// layout adds a lattice of small ones) and
// the runs. A run names the options of the three calls; its result is, per function, the number of
// plates and the FNV-1a hash of JSON.stringify(plates). The first run also carries the JSON text.
// platesTests.cpp decodes the same options and holds the same `open` function.
const waves = () => { const p = [[0, 430]]; for (let i = 1; i < 12; i++) p.push([i * 150, Math.round(300 + 85 * Math.sin(i * 1.25) - 20 * Math.cos(i * 2.7))]); p.push([1800, 430]); return p; };
// the CASES of golden.js
const CASES = [
  { name: 'gallery_ramp_s37', seed: 37, curves: [
    [[0, 404], [120, 398], [260, 380], [400, 378], [560, 388], [760, 384], [960, 392], [1160, 386], [1340, 380], [1500, 392], [1650, 398], [1800, 402]],
    [[380, 196], [520, 178], [700, 170], [880, 178], [1040, 186], [1140, 214], [1240, 290], [1320, 368], [1345, 382]],
    [[1460, 228], [1580, 214], [1720, 226]]] },
  { name: 'reference_s37', seed: 37, curves: [[[0, 374], [90, 340], [200, 325], [290, 300], [340, 268], [430, 236], [500, 205],
    [610, 205], [640, 230], [800, 232], [950, 238], [1050, 242], [1062, 310], [1170, 312], [1182, 210],
    [1280, 185], [1380, 162], [1480, 170], [1590, 183], [1662, 194], [1675, 386], [1760, 390], [1800, 398]]] },
  { name: 'reference_s5', seed: 5, curves: null },
  { name: 'three_levels_s37', seed: 37, curves: [
    [[0, 446], [300, 440], [700, 444], [1100, 438], [1500, 444], [1800, 446]],
    [[220, 282], [420, 272], [700, 276], [980, 268], [1260, 280], [1420, 300], [1560, 370], [1680, 442]],
    [[560, 112], [760, 100], [960, 106], [1120, 118]]] },
  { name: 'two_mesas_s37', seed: 37, curves: [[[0, 450], [90, 430], [140, 240], [560, 225], [700, 235], [760, 400], [1000, 410],
    [1060, 190], [1550, 180], [1640, 420], [1800, 440]]] },
  { name: 'hill_s11', seed: 11, curves: [[[0, 455], [220, 400], [520, 280], [800, 215], [1000, 205], [1250, 250], [1550, 370], [1800, 450]]] },
  { name: 'ridge_s37', seed: 37, curves: [waves()] },
];
CASES[2].curves = CASES[1].curves;
const fnv = s => { let h = 2166136261 >>> 0; for (let i = 0; i < s.length; i++) { h ^= s.charCodeAt(i); h = Math.imul(h, 16777619) >>> 0; } return h.toString(16).padStart(8, '0'); };
const r3 = v => Math.round(v * 1000) / 1000;
const RL = Rock.layout, TR = Rock.trace, PL = Rock.plates;

// a visual opening of the body for the option `open`: only +, -, * and comparisons, so that both sides
// evaluate it identically (three bands and a disc)
const OPEN = (x, y) => (x > 300 && x < 420) || (x > 900 && x < 1010) || (x > 1500 && x < 1580) ||
  (x - 700) * (x - 700) + (y - 330) * (y - 330) < 8100;

// The runs. Options of a run (all optional):
//   open: true = OPEN, else null;  zBody: number, or null = not given (build only; body and ground then use their default)
//   dTop, py;  beds / plates: members set on Rock.plates.BEDS / .PLATES for the run;
//   bodyStyle / groundStyle: the `style` of body() / ground()
const STANDARD = [{ name: 'default', zBody: -30 }, { name: 'open', zBody: -30, open: true }];
const LAYOUTS = CASES.map(c => ({ name: c.name, c, params: {}, runs: STANDARD }));
const extra = (index, tag, params, runs, pocks) => LAYOUTS.push({ name: CASES[index].name + '_' + tag, c: CASES[index], params, runs, pocks });
// the cap as one lip of the rock (BEDS): one slab per run, the lip in front of the body, base beds;
// then with the partial lower beds that neither table switches on (BEDS.under without a course)
extra(0, 'beds', { capPlates: 0 }, [{ name: 'default', zBody: -30 }, { name: 'open', zBody: -30, open: true }, { name: 'noBody', zBody: null },
  { name: 'under', zBody: -30, beds: { under: true, cracks: [100, 220] } }]);
// terraces; no rubble; a thick cap and the flow to the right (two partial beds, the other shingle direction)
extra(3, 'terrace', { terrace: 1 }, STANDARD);
extra(4, 'bare', { rubble: 0 }, [{ name: 'default', zBody: -30 }]);
extra(1, 'thick', { capThick: 36, flowAngle: 25 }, [{ name: 'default', zBody: -30 }, { name: 'noBody', zBody: null, open: true },
  { name: 'noCourse', zBody: -30, open: true, plates: { course: null } }]);
// other projections and styles
extra(5, 'styles', {}, [{ name: 'styles', zBody: -24, dTop: 12, py: 0.5,
  bodyStyle: { share: 0.9, len: [70, 160], overlap: 0.8, minArea: 700, stack: 0.8 },
  groundStyle: { top: 18, len: [50, 90], slant: 0.2, rough: 0, sort: 5, relief: 2.5 } },
  { name: 'noBodyPlates', zBody: -30, bodyStyle: { share: 0 } }]);
// other seeds, for paths the cases above do not reach: a talus block wide enough to crack into pieces; a base
// bed too short to place and flake vertices dropped at a worn nose; a crack dropped at the right end of a bed
extra(5, 'seed3_rubble', { seed: 3, rubble: 2 }, [{ name: 'default', zBody: -30 }]);
extra(0, 'seed5', { seed: 5 }, [{ name: 'default', zBody: -30 }]);
extra(4, 'seed1_beds', { seed: 1, capPlates: 0 }, [{ name: 'default', zBody: -30 }]);
// body plates with holes: small openings (diamonds) on a lattice, besides the body's own
extra(1, 'pocks', {}, [{ name: 'pocks', zBody: -30, bodyStyle: { share: 1 } }], true);
const POCKS = [];
for (let y = 150; y < 470; y += 70) for (let x = 60; x < 1800; x += 110) POCKS.push([x - 5, y, x, y - 5, x + 5, y, x, y + 5]);

const out = { open: 'bands 300..420, 900..1010, 1500..1580 and the disc of radius 90 around (700, 330)', layouts: [] };
for (const lay of LAYOUTS) {
  const params = Object.assign({ seed: lay.c.seed, width: 1800, height: 600, ground: 472 }, lay.params);
  const L = RL.generate(lay.c.curves, params);
  // the layout summary of golden.js
  const summary = {
    slabs: L.plates.map(p => [r3(p.xa), r3(p.xb), r3(p.ya), r3(p.yb)]),
    voids: L.voids.map(e => [e.kind, r3(e.cx), r3(e.cy), r3(e.rx), r3(e.ry), r3(e.rot), !!e.through]),
    blocks: L.blocks.map(b => [r3(b.xl), r3(b.xr), r3(b.yTL), r3(b.yTR), r3(b.yb)]),
    galleries: L.galleries.map(g => [g.ga, g.gb]),
    openings: L.openings.map(e => [r3(e.cx), r3(e.cy), r3(e.rx), r3(e.ry)]),
    regionGrid: { x0: 3, dx: 13, y0: 100, dy: 7, rows: [] },
  };
  for (let y = 100; y < 480; y += 7) { let row = ''; for (let x = 3; x < 1800; x += 13) row += RL.regionAt(L, x, y); summary.regionGrid.rows.push(row); }
  // the body's node mask, as Rock.terrain.build makes it
  const F = TR.sampleField(L, { grid: 2, coarse: 6, capBand: RL.CAP_BAND });
  const val = F.val, nx = F.nx, g = F.g, F_ = TR.FLAG, REG = RL.REGION;
  const code = k => val[k] & F_.CODE_MASK;
  const opened = mask => {
    const ny = F.ny, m = new Uint8Array(val.length), o = new Uint8Array(val.length);
    for (let k = 0; k < val.length; k++) m[k] = mask(k);
    for (let j = 0; j < ny - 1; j++) for (let i = 0; i < nx - 1; i++) {
      const k = j * nx + i;
      if (m[k] && m[k + 1] && m[k + nx] && m[k + nx + 1]) o[k] = o[k + 1] = o[k + nx] = o[k + nx + 1] = 1;
    }
    return o;
  };
  const bodyMask = opened(k => code(k) === REG.FRONT && !(val[k] & F_.CAP) ? 1 : 0);
  // the body's openings, as Rock.terrain.build passes them to Rock.plates.body
  const voids = Rock.terrain.build(L, {}).parts.body.holes.map(h => h.rim && h.rim.length ? h.rim[0].ring : h.ring).concat(lay.pocks ? POCKS : []);

  const entry = { name: lay.name, curves: lay.c.curves, params, layoutHash: fnv(JSON.stringify(summary)), maskHash: fnv(Array.from(bodyMask).join('')),
    voids, runs: [] };
  for (const run of lay.runs) {
    const savedBeds = Object.assign({}, PL.BEDS), savedPlates = Object.assign({}, PL.PLATES);
    Object.assign(PL.BEDS, run.beds || {}); Object.assign(PL.PLATES, run.plates || {});
    const bo = { open: run.open ? OPEN : null };
    if (run.zBody != null) bo.zBody = run.zBody;
    if (run.dTop != null) bo.dTop = run.dTop;
    if (run.py != null) bo.py = run.py;
    const built = PL.build(L, bo);
    Object.assign(PL.BEDS, savedBeds); Object.assign(PL.PLATES, savedPlates);
    const flakes = PL.body(L, { mask: bodyMask, nx, ny: F.ny, g, y0: F.y0, voids, plates: built, zBody: run.zBody, py: run.py, style: run.bodyStyle || null });
    const strip = PL.ground(L, { py: run.py, zBody: run.zBody, style: run.groundStyle || null });
    const print1 = list => ({ count: list.length, hash: fnv(JSON.stringify(list)) });
    const result = { options: run, build: print1(built), body: print1(flakes), ground: print1(strip) };
    if (!out.layouts.length && !entry.runs.length) result.json = { build: JSON.stringify(built), body: JSON.stringify(flakes), ground: JSON.stringify(strip) };
    entry.runs.push(result);
  }
  out.layouts.push(entry);
}
print(JSON.stringify(out));
