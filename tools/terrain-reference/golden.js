// Regenerates the golden documents exactly as tools/golden.html does and prints the hashes.
const waves = () => { const p = [[0, 430]]; for (let i = 1; i < 12; i++) p.push([i * 150, Math.round(300 + 85 * Math.sin(i * 1.25) - 20 * Math.cos(i * 2.7))]); p.push([1800, 430]); return p; };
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
for (const c of CASES) {
  const params = { seed: c.seed, width: 1800, height: 600, ground: 472 };
  const t0 = Date.now();
  const L = Rock.layout.generate(c.curves, params);
  const layout = {
    slabs: L.plates.map(p => [r3(p.xa), r3(p.xb), r3(p.ya), r3(p.yb)]),
    voids: L.voids.map(e => [e.kind, r3(e.cx), r3(e.cy), r3(e.rx), r3(e.ry), r3(e.rot), !!e.through]),
    blocks: L.blocks.map(b => [r3(b.xl), r3(b.xr), r3(b.yTL), r3(b.yTR), r3(b.yb)]),
    galleries: L.galleries.map(g => [g.ga, g.gb]),
    openings: L.openings.map(e => [r3(e.cx), r3(e.cy), r3(e.rx), r3(e.ry)]),
    regionGrid: { x0: 3, dx: 13, y0: 100, dy: 7, rows: [] },
  };
  for (let y = 100; y < 480; y += 7) { let row = ''; for (let x = 3; x < 1800; x += 13) row += Rock.layout.regionAt(L, x, y); layout.regionGrid.rows.push(row); }
  const t1 = Date.now();
  const T = Rock.terrain.build(L, {});
  const t2 = Date.now();
  const col = Rock.terrain.collider(T), rows = [];
  for (let y = 4; y < 600; y += 8) { let row = ''; for (let x = 4; x < 1800; x += 8) row += col.solid(x, y) ? '1' : '0'; rows.push(row); }
  const S = Rock.scene.build(T);
  const scene = { prisms: S.prisms.map(p => [p.kind, p.z, p.sortZ, p.front.length]), zMin: S.zMin, zMax: S.zMax, reliefMax: S.reliefMax };
  // strip the timing statistics, which differ per run
  print(c.name + ' layout=' + fnv(JSON.stringify(layout)) + ' terrain=' + fnv(JSON.stringify(T)) + ' collision=' + fnv(rows.join('')) + ' scene=' + fnv(JSON.stringify(scene)) + '  layout_ms=' + (t1 - t0) + ' terrain_ms=' + (t2 - t1));
}
