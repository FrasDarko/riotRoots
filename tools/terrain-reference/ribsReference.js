// Writes riotEngine/tests/fixtures/terrain/ribs-reference.json: fingerprints of the ribs layer
// (Rock.ribs), which terrain_ribs_tests reproduces bit for bit.
//
//     tools/terrain-reference/jsrun.sh tools/terrain-reference/ribsReference.js \
//         > riotEngine/tests/fixtures/terrain/ribs-reference.json
//
// Every run generates a layout (a golden case, optionally with other layout params), rebuilds the node
// masks exactly as Rock.terrain.build does, and calls Rock.ribs the way terrain.js calls it: the frame of
// the body and of the recess with rib gaps, the layout's tafoni + forBody + forRecess without. A frame is
// fingerprinted by the FNV-1a hash of JSON.stringify(holes), its count and a hash of air(x, y) on a fixed
// lattice (Math.round(v * 1000), joined with commas). `direct` holds the JSON text of plan, throughPlan,
// rimSteps and funnel for fixed inputs and a seeded random stream. ribsTests.cpp mirrors this file.
const waves = () => { const p = [[0, 430]]; for (let i = 1; i < 12; i++) p.push([i * 150, Math.round(300 + 85 * Math.sin(i * 1.25) - 20 * Math.cos(i * 2.7))]); p.push([1800, 430]); return p; };
// the golden cases (tools/terrain-reference/golden.js)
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
// the runs: [golden case, layout params on top of { seed, width: 1800, height: 600, ground: 472 }]
const RUNS = [
  ...CASES.map(c => [c.name, {}]),
  ['gallery_ramp_s37', { ribStyle: 0 }], ['two_mesas_s37', { ribStyle: 0 }],
  ['gallery_ramp_s37', { ribStyle: 1 }], ['hill_s11', { ribStyle: 1 }],
  ['reference_s37', { struts: 0.5 }],
  ['reference_s37', { holeDensity: 0.9 }],
  ['hill_s11', { holeSize: 2 }],
  ['gallery_ramp_s37', { throughRatio: 0.25 }],
  ['gallery_ramp_s37', { backOpen: 0.9 }],
  ['gallery_ramp_s37', { ribGaps: 0 }], ['two_mesas_s37', { ribGaps: 0, struts: 0 }],
];

const R = Rock.ribs, RL = Rock.layout, REG = RL.REGION, TR = Rock.trace, F_ = TR.FLAG, r2 = Rock.core.r2;
const fnv = s => { let h = 2166136261 >>> 0; for (let i = 0; i < s.length; i++) { h ^= s.charCodeAt(i); h = Math.imul(h, 16777619) >>> 0; } return h.toString(16).padStart(8, '0'); };
const clampI = (v, a, b) => (v < a ? a : v > b ? b : v);
const PROJECTION = { px: 0, py: 0.4 }, BODY = { depth: 60 }, RECESS = { depth: 30 };   // terrain.js
const bits = m => fnv(Array.prototype.join.call(m, ''));
const airHash = air => { const s = []; for (let y = 100; y < 480; y += 7) for (let x = 3; x < 1800; x += 13) s.push(Math.round(air(x, y) * 1000) + 0); return fnv(s.join(',')); };
const frame = (kind, f) => ({ kind, holes: fnv(JSON.stringify(f.holes)), n: f.holes.length, count: f.count, air: airHash(f.air) });
const cuts = list => ({ holes: fnv(JSON.stringify(list)), n: list.length });

function run(name, extra, debug) {
  const c = CASES.find(k => k.name === name);
  const L = RL.generate(c.curves, Object.assign({ seed: c.seed, width: 1800, height: 600, ground: 472 }, extra));
  // ---- the masks of Rock.terrain.build
  const band = RL.CAP_BAND, G = L.G;
  const F = TR.sampleField(L, { grid: 2, coarse: 6, capBand: band });
  const val = F.val, nx = F.nx, q = F.q, g = F.g;
  const code = k => val[k] & F_.CODE_MASK;
  const dilate = isBack => {
    const m = new Uint8Array(val.length);
    for (let k = 0; k < val.length; k++) m[k] = isBack(code(k)) ? 1 : 0;
    for (let J = 0; J < F.nCy; J++) for (let I = 0; I < F.nCx; I++) {
      if (!F.act[J * F.nCx + I]) continue;
      for (let j = J * q; j <= J * q + q; j++) for (let i = I * q; i <= I * q + q; i++) {
        const k = j * nx + i;
        if (m[k] || code(k) !== REG.FRONT) continue;
        let near = false;
        for (let dj = -2; dj <= 2 && !near; dj++) for (let di = -2; di <= 2; di++) {
          if (Math.abs(di) + Math.abs(dj) > 2) continue;
          const a = i + di, b = j + dj;
          if (a >= 0 && b >= 0 && a < nx && b < F.ny && isBack(code(b * nx + a))) { near = true; break; }
        }
        if (near) m[k] = 2;
      }
    }
    return m;
  };
  const recess = dilate(k => k === REG.BACK);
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
  const capMask = new Uint8Array(val.length);
  for (let k = 0; k < val.length; k++) capMask[k] = code(k) === REG.FRONT && (val[k] & F_.CAP) ? 1 : 0;
  const recessMask = new Uint8Array(val.length);
  for (let k = 0; k < val.length; k++) recessMask[k] = recess[k] ? 1 : 0;
  let regions = '';
  for (let y = 100; y < 480; y += 7) for (let x = 3; x < 1800; x += 13) regions += RL.regionAt(L, x, y);
  const out = { name: name + (Object.keys(extra).length ? ' ' + JSON.stringify(extra) : ''), case: name, params: extra,
    upstream: { nx, ny: F.ny, g, y0: F.y0, body: bits(bodyMask), cap: bits(capMask), recess: bits(recessMask), regions: fnv(regions), voids: L.voids.length } };

  // ---- the calls of Rock.terrain.build into Rock.ribs
  const sweep = [-PROJECTION.px, PROJECTION.py];
  const PL = L.P, ribGaps = (PL.ribGaps != null ? PL.ribGaps : 1) >= 0.5;
  const ribStyle = ribGaps ? Math.round(clampI(PL.ribStyle != null ? PL.ribStyle : 2, 0, 2)) : 0;
  const gapOpts = ribGaps ? { solid: R.STRUTS.ribSolid, small: PL.holeDensity, density: PL.holeDensity, through: PL.throughRatio,
    scale: (PL.holeSize || 1.4) / 1.4, minInner: R.STRUTS.ribInner, minBand: R.STRUTS.ribBand } : {};
  const ST = (ribStyle === 1 ? R.ribFrame : ribStyle === 2 ? R.voronoi : R.struts)(L, Object.assign({ mask: bodyMask, cap: capMask, nx, ny: F.ny, g, y0: F.y0 }, gapOpts));
  out.body = frame(ribStyle === 1 ? 'ribFrame' : ribStyle === 2 ? 'voronoi' : 'struts', ST);
  if (debug) out.bodyHoles = JSON.stringify(ST.holes);
  // the options of struts that terrain.js does not use (kept in the reference for experiments)
  if (extra.ribStyle === 0) {
    const base = Object.assign({ mask: bodyMask, cap: capMask, nx, ny: F.ny, g, y0: F.y0 }, gapOpts);
    out.experiments = [
      frame('struts', R.struts(L, Object.assign({}, base, { jitter: 0.35, whole: 0.5, minLen: 1.2, minInner: 3, steps: 4, eps: 0.8 }))),
      frame('struts', R.struts(L, Object.assign({}, base, { cluster: 1, blindLen: 3, oval: 6, through: 0.5, small: 0.8, minThick: 60, minBand: 20 }))),
    ];
  }
  const STRUT_KEEP = 6, avoid = ST && ST.count ? (x, y) => ST.air(x, y) > -STRUT_KEEP : null;
  const holes = [], outers = [], trnd = Rock.core.mulberry32(((L.seed * 2246822519) ^ 0x5eed1) >>> 0);
  if (!ribGaps) L.voids.forEach(e => {
    if (e.kind !== RL.VOID.HOLE) return;
    const rx = e.rx * (1 + e.amp * 0.5), ry = e.ry * (1 + e.amp * 0.5);
    const through0 = !!e.through || Math.min(rx, ry) > 22;
    const blind = r2(18 + 24 * Math.max(0, Math.min(1, (e.s - 0.5) / 0.25))), d0 = through0 ? BODY.depth : blind;
    const steps = R.rimSteps(Math.min(rx, ry) * 0.6, trnd);
    for (const [through, depth] of [[through0, d0], [false, Math.min(blind, 30)], [false, 18]]) {
      const P = through ? R.throughPlan(Math.min(rx, ry) * 0.6, depth, trnd) : R.plan(Math.min(rx, ry), depth, Math.min(3, steps + 1), trnd, 2.2);
      const wsum = P.widths.reduce((a, b) => a + b, 0), lift = 0.5 * P.depths[0] * (P.widths.length ? 1 : 0);
      const h = lift * Math.hypot(sweep[0], sweep[1]), wx = rx - wsum - h, wy = ry - wsum - h;
      if (Math.min(wx, wy) < 3) continue;
      const f = R.funnel(e.cx - sweep[0] * lift, e.cy - sweep[1] * lift, wx, wy, e.rot, P, sweep);
      const outer = f.rim.length ? f.rim[0].ring : f.ring;
      let ok = true;
      for (let i = 0; i < outer.length && ok; i += 6) if (!(RL.depthAt(L, outer[i], outer[i + 1]) >= band + 1) || (avoid && avoid(outer[i], outer[i + 1]))) ok = false;
      if (!ok) continue;
      holes.push({ kind: 'hole', through, depth: through ? BODY.depth : depth, ring: f.ring, rim: f.rim });
      outers.push(f.outer);
      break;
    }
  });
  const bodyAt = (x, y) => { const i = Math.round(x / g), j = Math.round((y - F.y0) / g); return i >= 0 && j >= 0 && i < nx && j < F.ny && bodyMask[j * nx + i] === 1; };
  if (!ribGaps) {
    out.tafoni = cuts(holes);
    out.outers = fnv(JSON.stringify(outers));
    out.lattice = cuts(R.forBody(L, { band, holes: outers, sweep, partDepth: BODY.depth, mask: bodyAt, windows: undefined, avoid }));
    out.latticeNoWindows = cuts(R.forBody(L, { band, holes: outers, sweep, partDepth: BODY.depth, windows: false }));
  }
  const PI_ = R.PILLARS, bOpen = PL.backOpen != null ? PL.backOpen : 0.5;
  const ribDeg = Math.max(-75, Math.min(75, (PL.flowAngle || 0) * R.STEEPEN));
  const pillarW = (PI_.width[0] + (PI_.width[1] - PI_.width[0]) * Math.min(1, bOpen)) * (R.STRUTS.width[0] + R.STRUTS.width[1]) / 2;
  if (ribGaps) {
    const RF = bOpen < 0.04 ? null : ribStyle >= 1 ? R.ribFrame(L, { mask: recessMask, nx, ny: F.ny, g, y0: F.y0, salt: 0x3e91d,
      jitter: ribStyle === 2 ? R.VORONOI.pillarJitter : undefined, minInner: ribStyle === 2 ? 12 : undefined,
      amount: 1, through: gapOpts.through, blind: [RECESS.depth * 0.6, RECESS.depth * 0.85], angle: 90 - PI_.lean * ribDeg,
      pitch: PI_.cell * R.STRUTS.cell * (gapOpts.scale || 1), width: [pillarW * 0.9, pillarW * 1.1], len: Infinity, rim: PI_.rim, round: PI_.round, minLen: 1,
      bend: PI_.bend, waist: PI_.waist })
      : R.struts(L, Object.assign({}, gapOpts, { mask: recessMask, nx, ny: F.ny, g, y0: F.y0,
        salt: 0x3e91d, small: 0, minInner: 0, minBand: 0, scale: PI_.cell * (gapOpts.scale || 1), blind: [RECESS.depth * 0.6, RECESS.depth * 0.85], angle: 90 - PI_.lean * ribDeg, elong: PI_.elong,
        rim: PI_.rim, round: PI_.round, warp: PI_.warp,
        widthScale: PI_.width[0] + (PI_.width[1] - PI_.width[0]) * Math.min(1, bOpen) }));
    out.recess = RF ? frame(ribStyle >= 1 ? 'ribFrame' : 'struts', RF) : null;
  } else out.recessLattice = cuts(R.forRecess(L, { sweep, partDepth: RECESS.depth }));
  return out;
}

// ---- plan, throughPlan, rimSteps and funnel on fixed inputs
const WOB_T = [0, 0.7, 2.1, 4.4];
const planView = P => ({ widths: P.widths, depths: P.depths, shifts: P.shifts, wobMax: P.wobMax, wob: WOB_T.map(P.wob) });
const direct = {};
{
  const rnd = Rock.core.mulberry32(12345), plans = [];
  for (const [r, depth, steps, wide, deep] of [[12, 60, 2, undefined, undefined], [5, 24, 1, 1.6, undefined], [25, 45, 3, 2.2, 0], [3, 18, 0, 1, 0.6], [30, 60, 2, 1, 0.6]])
    plans.push(planView(R.plan(r, depth, steps, rnd, wide, deep)));
  direct.plans = JSON.stringify(plans);
  const through = [];
  for (const r of [3, 8, 20, 26, 40, 22, 31, 20.5]) through.push(planView(R.throughPlan(r, 60, rnd)));
  direct.throughPlans = JSON.stringify(through);
  const steps = [];
  for (const r of [2, 4, 9.9, 10, 18, 18.5, 19, 25, 30, 22, 40, 19, 26, 3.99, 50, 21]) steps.push(R.rimSteps(r, rnd));
  direct.rimSteps = JSON.stringify(steps);
  const funnels = [];
  for (const [cx, cy, rx, ry, rot, depth, steps, wide, deep, sweep] of [
    [400.5, 300.25, 14, 9, 0.6, 60, 2, 1, 0.6, [0, 0.4]], [812.3, 251.7, 22.5, 20, -0.9, 42, 3, 1.6, 0, [0, 0.4]],
    [120, 410, 5, 3.5, 1.2, 18, 0, 1, 0, [0, 0.4]], [1500.1, 222.9, 40, 31, -0.35, 60, 1, 2.2, 0, [-0.15, 0.4]]]) {
    const f = R.funnel(cx, cy, rx, ry, rot, R.plan(ry, depth, steps, rnd, wide, deep), sweep);
    funnels.push({ ring: f.ring, rim: f.rim, outer: f.outer });
  }
  // a hand-made plan without shifts and wobble
  { const f = R.funnel(300, 200, 12, 8, 0.3, { widths: [4, 3], depths: [10, 20, 30] }, [0, 0.4]); funnels.push({ ring: f.ring, rim: f.rim, outer: f.outer }); }
  direct.funnels = JSON.stringify(funnels);
}

const out = { cases: {}, runs: [], direct };
for (const c of CASES) out.cases[c.name] = { seed: c.seed, curves: c.curves };
RUNS.forEach(([name, extra], i) => out.runs.push(run(name, extra, i === 0)));
print(JSON.stringify(out));
