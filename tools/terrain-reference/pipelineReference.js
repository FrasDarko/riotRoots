// Writes riotEngine/tests/fixtures/terrain/pipeline-reference.json: fingerprints of the whole
// generator (layout -> terrain description -> collider -> scene) for inputs the golden cases of the
// reference do not cover: preview builds, build options, other rib styles, the older look without
// rib gaps, unusual parameters and world sizes. terrain_pipeline_tests reproduces them exactly.
//
//     tools/terrain-reference/jsrun.sh tools/terrain-reference/pipelineReference.js \
//         > riotEngine/tests/fixtures/terrain/pipeline-reference.json
//
// Per run: `terrain` = hash of JSON.stringify(description) without the legacy members `layers` and
// `sprites` (which the port does not produce), `collision` = hash of the collider sampled every 8
// units, `scene` = hash of the draw order, and a few counts that make a mismatch easier to place.
const waves = () => { const p = [[0, 430]]; for (let i = 1; i < 12; i++) p.push([i * 150, Math.round(300 + 85 * Math.sin(i * 1.25) - 20 * Math.cos(i * 2.7))]); p.push([1800, 430]); return p; };
const REFERENCE = [[0, 374], [90, 340], [200, 325], [290, 300], [340, 268], [430, 236], [500, 205],
  [610, 205], [640, 230], [800, 232], [950, 238], [1050, 242], [1062, 310], [1170, 312], [1182, 210],
  [1280, 185], [1380, 162], [1480, 170], [1590, 183], [1662, 194], [1675, 386], [1760, 390], [1800, 398]];
const CURVES = {
  gallery_ramp: [
    [[0, 404], [120, 398], [260, 380], [400, 378], [560, 388], [760, 384], [960, 392], [1160, 386], [1340, 380], [1500, 392], [1650, 398], [1800, 402]],
    [[380, 196], [520, 178], [700, 170], [880, 178], [1040, 186], [1140, 214], [1240, 290], [1320, 368], [1345, 382]],
    [[1460, 228], [1580, 214], [1720, 226]]],
  reference: [REFERENCE],
  three_levels: [
    [[0, 446], [300, 440], [700, 444], [1100, 438], [1500, 444], [1800, 446]],
    [[220, 282], [420, 272], [700, 276], [980, 268], [1260, 280], [1420, 300], [1560, 370], [1680, 442]],
    [[560, 112], [760, 100], [960, 106], [1120, 118]]],
  two_mesas: [[[0, 450], [90, 430], [140, 240], [560, 225], [700, 235], [760, 400], [1000, 410], [1060, 190], [1550, 180], [1640, 420], [1800, 440]]],
  hill: [[[0, 455], [220, 400], [520, 280], [800, 215], [1000, 205], [1250, 250], [1550, 370], [1800, 450]]],
  ridge: [waves()],
  // a wider and taller world: the reference curve stretched, with a second level above its right half
  wide: [REFERENCE.map(p => [Math.round(p[0] * 1.45), Math.round(p[1] * 1.2 + 70)]),
    [[1500, 150], [1750, 130], [2050, 138], [2300, 160]]],
  none: [],
};
const WORLD = { width: 1800, height: 600, ground: 472 };
const PREVIEW = { grid: 6, coarse: 12, refine: 3, eps: 0.8, walk: false };
// [name, curves, layout params (over seed 37 and WORLD), build options]
const RUNS = [
  ['preview reference', 'reference', {}, PREVIEW],
  ['preview gallery_ramp', 'gallery_ramp', {}, PREVIEW],
  ['preview three_levels s9', 'three_levels', { seed: 9 }, PREVIEW],
  ['strata reference', 'reference', {}, { strata: true }],
  ['strata options hill s11', 'hill', { seed: 11 }, { strata: { dip: 52, spacing: 15, hardShare: 0.8 } }],
  ['strata preview gallery_ramp', 'gallery_ramp', {}, Object.assign({ strata: true }, PREVIEW)],
  ['no struts two_mesas', 'two_mesas', {}, { struts: false }],
  ['no body plates, no ground strip ridge', 'ridge', {}, { bodyPlates: false, groundStrip: false }],
  ['cap band and plate depth reference s5', 'reference', { seed: 5 }, { capBand: 26, dTop: 12, refine: 4, eps: 0.5 }],
  ['rib style 0 reference s5', 'reference', { seed: 5, ribStyle: 0 }, {}],
  ['rib style 0 gallery_ramp', 'gallery_ramp', { ribStyle: 0 }, {}],
  ['rib style 1 gallery_ramp', 'gallery_ramp', { ribStyle: 1 }, {}],
  ['rib style 1 hill s11', 'hill', { seed: 11, ribStyle: 1 }, {}],
  ['no rib gaps reference', 'reference', { ribGaps: 0 }, {}],
  ['no rib gaps three_levels', 'three_levels', { ribGaps: 0 }, {}],
  ['no rib gaps, no windows hill s11', 'hill', { seed: 11, ribGaps: 0 }, { windows: false }],
  ['parameters gallery_ramp', 'gallery_ramp', { capThick: 24, capPlates: 0, arches: 2, legs: 0.5, struts: 0.6, archSize: 1.3,
    holeDensity: 0.8, holeSize: 1.0, throughRatio: 0.3, flowAngle: 20, undercut: 0.5, slabLen: 80, rubble: 0.3, erosion: 0.4, terrace: 1,
    clearance: 80, hang: 0.8, backOpen: 0.9 }, {}],
  ['parameters two_mesas s123456', 'two_mesas', { seed: 123456, arches: 0, legs: 0, struts: 0, undercut: 0, rubble: 0, erosion: 0, backOpen: 0 }, {}],
  ['wide world', 'wide', { seed: 4, width: 2610, height: 760, ground: 640 }, {}],
  ['wide world preview', 'wide', { seed: 4, width: 2610, height: 760, ground: 640 }, PREVIEW],
  ['no curves', 'none', {}, {}],
];
const fnv = s => { let h = 2166136261 >>> 0; for (let i = 0; i < s.length; i++) { h ^= s.charCodeAt(i); h = Math.imul(h, 16777619) >>> 0; } return h.toString(16).padStart(8, '0'); };
const out = { runs: [] };
for (const [name, curveKey, lp, opts] of RUNS) {
  const params = Object.assign({ seed: 37 }, WORLD, lp), curves = CURVES[curveKey];
  const run = { name, curves, params, options: opts };
  try {
    const L = Rock.layout.generate(curves, params), T = Rock.terrain.build(L, opts);
    delete T.layers; delete T.sprites;
    const col = Rock.terrain.collider(T), rows = [];
    for (let y = 4; y < params.height; y += 8) { let row = ''; for (let x = 4; x < params.width; x += 8) row += col.solid(x, y) ? '1' : '0'; rows.push(row); }
    const S = Rock.scene.build(T);
    const scene = { prisms: S.prisms.map(p => [p.kind, p.z, p.sortZ, p.front.length]), zMin: S.zMin, zMax: S.zMax, reliefMax: S.reliefMax };
    Object.assign(run, { terrain: fnv(JSON.stringify(T)), collision: fnv(rows.join('')), scene: fnv(JSON.stringify(scene)),
      counts: { bodyRings: T.parts.body.rings.length, holes: T.parts.body.holes.length, recessRings: T.parts.recess.rings.length,
        recessHoles: T.parts.recess.holes.length, beds: T.parts.beds.length, plates: T.parts.plates.length,
        collisionRings: T.collision.rings.length, walkLines: T.walkable.lines.length, prisms: S.prisms.length } });
  } catch (e) { run.error = String(e); }
  out.runs.push(run);
}
print(JSON.stringify(out));
