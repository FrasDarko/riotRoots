// Writes riotEngine/tests/fixtures/terrain/strata-reference.json: fingerprints of Rock.strata for the
// golden cases, which terrain_strata_tests reproduces exactly.
//
//     tools/terrain-reference/jsrun.sh tools/terrain-reference/strataReference.js \
//         > riotEngine/tests/fixtures/terrain/strata-reference.json
//
// Per run: `samples` = hash over the bed model sampled on a lattice, `beds` = hash of the traced hard
// beds, `count` = their number. The body holes are fixed ellipses, so the test needs no other layer.
const waves = () => { const p = [[0, 430]]; for (let i = 1; i < 12; i++) p.push([i * 150, Math.round(300 + 85 * Math.sin(i * 1.25) - 20 * Math.cos(i * 2.7))]); p.push([1800, 430]); return p; };
const REFERENCE = [[0, 374], [90, 340], [200, 325], [290, 300], [340, 268], [430, 236], [500, 205],
  [610, 205], [640, 230], [800, 232], [950, 238], [1050, 242], [1062, 310], [1170, 312], [1182, 210],
  [1280, 185], [1380, 162], [1480, 170], [1590, 183], [1662, 194], [1675, 386], [1760, 390], [1800, 398]];
const CASES = [
  { name: 'gallery_ramp_s37', seed: 37, curves: [
    [[0, 404], [120, 398], [260, 380], [400, 378], [560, 388], [760, 384], [960, 392], [1160, 386], [1340, 380], [1500, 392], [1650, 398], [1800, 402]],
    [[380, 196], [520, 178], [700, 170], [880, 178], [1040, 186], [1140, 214], [1240, 290], [1320, 368], [1345, 382]],
    [[1460, 228], [1580, 214], [1720, 226]]] },
  { name: 'reference_s37', seed: 37, curves: [REFERENCE] },
  { name: 'reference_s5', seed: 5, curves: [REFERENCE] },
  { name: 'three_levels_s37', seed: 37, curves: [
    [[0, 446], [300, 440], [700, 444], [1100, 438], [1500, 444], [1800, 446]],
    [[220, 282], [420, 272], [700, 276], [980, 268], [1260, 280], [1420, 300], [1560, 370], [1680, 442]],
    [[560, 112], [760, 100], [960, 106], [1120, 118]]] },
  { name: 'two_mesas_s37', seed: 37, curves: [[[0, 450], [90, 430], [140, 240], [560, 225], [700, 235], [760, 400], [1000, 410],
    [1060, 190], [1550, 180], [1640, 420], [1800, 440]]] },
  { name: 'hill_s11', seed: 11, curves: [[[0, 455], [220, 400], [520, 280], [800, 215], [1000, 205], [1250, 250], [1550, 370], [1800, 450]]] },
  { name: 'ridge_s37', seed: 37, curves: [waves()] },
];
// [name suffix, layout params, model options, beds options]
const VARIANTS = [
  ['', {}, null, { grid: 2.5, steps: 4, eps: 0.5 }],
  ['preview', {}, null, { grid: 6, steps: 3, eps: 0.9 }],
  ['steep-left', { flowAngle: 25 }, { dip: 52, spacing: 15, hardShare: 0.8, protrude: [0.5, 2] }, {}],
];
const fnv = s => { let h = 2166136261 >>> 0; for (let i = 0; i < s.length; i++) { h ^= s.charCodeAt(i); h = Math.imul(h, 16777619) >>> 0; } return h.toString(16).padStart(8, '0'); };
const HOLES = [[300, 330, 40, 22, 0.3], [640, 300, 26, 34, -0.5], [900, 340, 55, 18, 0.1], [1300, 260, 30, 30, 0], [1500, 330, 44, 25, 1.1], [1100, 400, 60, 30, -0.2]]
  .map(e => Rock.core.reverseRing(Rock.core.ellipseRing(e[0], e[1], e[2], e[3], e[4], 28)));
const RL = Rock.layout, out = { holes: [[300, 330, 40, 22, 0.3], [640, 300, 26, 34, -0.5], [900, 340, 55, 18, 0.1], [1300, 260, 30, 30, 0], [1500, 330, 44, 25, 1.1], [1100, 400, 60, 30, -0.2]], runs: [] };
for (const c of CASES) for (const [suffix, lp, mo, bo] of VARIANTS) {
  if (suffix && c.name !== 'reference_s37' && c.name !== 'gallery_ramp_s37') continue;
  const params = Object.assign({ seed: c.seed, width: 1800, height: 600, ground: 472 }, lp);
  const L = RL.generate(c.curves, params), M = Rock.strata.model(L, mo), bd = [NaN];
  let text = '';
  for (let y = 100; y < 480; y += 7) for (let x = 3; x < 1800; x += 13) {
    const d = RL.depthAt(L, x, y, bd), s = d >= RL.CAP_BAND ? M.sample(x, y, d, RL.CAP_BAND, bd[0]) : null;
    text += s ? s.key + (s.hard ? '#' : '.') + s.protrude + ';' : '-';
  }
  const beds = Rock.strata.beds(L, M, Object.assign({ band: RL.CAP_BAND, holes: HOLES }, bo));
  out.runs.push({ case: c.name, variant: suffix, curves: c.curves, params, model: mo, beds_options: bo,
    samples: fnv(text), beds: fnv(JSON.stringify(beds.map(b => [b.key, b.kind, b.protrude, b.rings]))), count: beds.length });
}
print(JSON.stringify(out));
