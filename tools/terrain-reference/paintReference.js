// Writes riotEngine/tests/fixtures/terrain/paint-reference.json: outputs of Rock.material and
// Rock.materialbake for fixed inputs, which terrain_paint_tests reproduces bit for bit.
//
//     (from the repository root)
//     tools/terrain-reference/jsrun.sh tools/terrain-reference/paintReference.js \
//         > riotEngine/tests/fixtures/terrain/paint-reference.json
//
// The gen pack's descriptor is read from assets/materials/terrain/gen/material.jsonc (or the file named
// by the environment variable RIOT_MATERIAL). The textures are the baked ones: the C++ test has no PNG
// decoder, and the colour rule does not care where the bytes come from.
//
// The inputs of the samples are not stored: both sides draw them from the same trivial generator
// (`next`, below) in the same order. terrain_paint_tests (riotEngine/tests/terrain/paintTests.cpp) mirrors
// this file block by block; change them together.
const M = Rock.material, B = Rock.materialbake, GLib = imports.gi.GLib;
const materialPath = GLib.getenv('RIOT_MATERIAL') || 'assets/materials/terrain/gen/material.jsonc';
const genText = new TextDecoder().decode(GLib.file_get_contents(materialPath)[1]);

// A separate, trivial generator for test inputs, so the inputs do not depend on the code under test.
let state = 1;
const reseed = s => { state = s >>> 0; };
const next = () => { state = (Math.imul(state, 1103515245) + 12345) >>> 0; return state / 4294967296; };
const pick = n => Math.floor(next() * n);

// 32-bit FNV-1a over the bytes of a typed array, as eight hex digits
function fnv(typed) {
  const bytes = new Uint8Array(typed.buffer, typed.byteOffset, typed.byteLength);
  let h = 0x811c9dc5;
  for (let i = 0; i < bytes.length; i++) { h ^= bytes[i]; h = Math.imul(h, 0x01000193); }
  return (h >>> 0).toString(16).padStart(8, '0');
}

const out = { generator: 'tools/terrain-reference/paintReference.js' };

// ---- baked textures
const textureSpecs = [
  { kind: 'detail', size: 512, seed: 7 },
  { kind: 'facets', size: 512, seed: 7, cells: [3, 10] },
  { kind: 'detail', size: 64, seed: 3 },
  { kind: 'facets', size: 64, seed: 11, cells: [4, 6] },
];
const textures = textureSpecs.map(t => t.kind === 'detail' ? B.bake(t) : B.bakeFacets(t));
out.textures = textureSpecs.map((t, i) => Object.assign({}, t, { hash: fnv(textures[i].data) }));

// ---- materials: the gen pack and variants that reach the other branches of the colour rule
const gen = Rock.jsonc.parse(genText);
const variant = change => { const d = JSON.parse(JSON.stringify(gen)); change(d); return JSON.stringify(d); };
const materialSpecs = [
  { name: 'gen', descriptor: null, detail: 0, facets: 1 },   // descriptor null = the gen pack's file
  { name: 'gen, small textures', descriptor: null, detail: 2, facets: 3 },
  { name: 'gen with drips, set tints, no fade', detail: 0, facets: 1, descriptor: variant(d => {
    d.stains.drips.amount = 0.8; d.stains.amount = 0.8; d.stains.tint = [0.7, 0.62, 0.5]; d.stains.fade = null;
    d.cavity.tint = [0.9, 0.8, 0.7]; d.saturation.cavity = 0.4; d.detail.patches = 0; }) },
  { name: 'default descriptor', detail: 0, facets: 1, descriptor: '{}' },
  { name: 'slate (a cool stone)', detail: 0, facets: 1, descriptor: JSON.stringify({
    ramp: [[0.9, '#aab8c8'], [0, '#0c1016'], [0.35, '#34404e'], [0.6, '#5f7186'], [1.3, '#eef4ff']],
    stains: { drips: { amount: 0.5, length: 30, scale: 0, stretch: 0 } }, saturation: { variation: 0, cavity: 0.7 } }) },
  { name: 'moss (a green stone, weak chroma)', detail: 2, facets: 3, descriptor: JSON.stringify({
    ramp: [[0, '#10140c'], [0.5, '#5c6a4c'], [1.3, '#e6f0d0']], detail: { facets: { amount: 0, value: 0.3, seam: 0.5 } } }) },
  { name: 'gen without a facet texture', descriptor: null, detail: 0, facets: -1 },
  { name: 'gen without textures', descriptor: null, detail: -1, facets: -1 },
];
const LIGHTS = [[1.73, 0.77, 0.29], [0.5, 1.2, 1.28], [0.64, 1.07, 1.55], [1, 1, 1], [0, 0, 0], [2, 0.5, 0.1]];
const rib = -50 * Math.PI / 180;
out.angles = [0, rib, rib * 0.4, rib * 0.6, 0.7];
out.scales = [0.25, 0.5, 0.906, 1, 1.5, 2, 3, 4, 8, 40];
out.lights = LIGHTS;

// the arguments of one colour() / facetNormal() call
function drawPoint(mat) {
  const p = {};
  p.kind = pick(7);            // 0 = the neutral part, 6 = unknown: the body
  p.face = pick(5);            // 4 = unknown: the front face
  p.wx = (next() - 0.5) * 4000;
  p.wy = (next() - 0.5) * 2000;
  const a = pick(out.angles.length + 1);
  p.angle = a < out.angles.length ? out.angles[a] : (next() - 0.5) * 6;
  p.level = mat.mips.length ? pick(mat.mips.length) : 0;
  return p;
}
function facetBatch(mat, seed, count) {
  reseed(seed);
  const res = [];
  for (let i = 0; i < count; i++) {
    const p = drawPoint(mat), n = [(next() - 0.5) * 1.2, (next() - 0.5) * 1.2, 0.2 + 0.8 * next()];
    M.facetNormal(mat, n, p.kind, p.face, p.wx, p.wy, p.angle, p.level);
    res.push(n[0], n[1], n[2], mat.fv);
    mat.fv = 1;
  }
  return res;
}
function colourBatch(mat, seed, count) {
  reseed(seed);
  const res = [], col = [0, 0, 0];
  for (let i = 0; i < count; i++) {
    const p = drawPoint(mat);
    const v = next() < 0.9 ? next() * 1.3 : next() * 1.7 - 0.2;
    const hasAo = next() < 0.85, ao = 0.3 + 0.7 * next();
    const hasTop = next() < 0.5, dTop = next() * 120;
    const hasLight = next() < 0.7, light = [0.7 + 0.6 * next(), 0.7 + 0.6 * next(), 0.7 + 0.6 * next()];
    const hasGrey = next() < 0.3, grey = next();
    if (next() < 0.5) {   // the facets first, as the renderer does: their value goes into the colour
      const n = [(next() - 0.5) * 1.2, (next() - 0.5) * 1.2, 0.2 + 0.8 * next()];
      M.facetNormal(mat, n, p.kind, p.face, p.wx, p.wy, p.angle, p.level);
    }
    M.colour(mat, col, v, p.kind, p.face, p.wx, p.wy, p.angle, p.level, hasAo ? ao : undefined, hasTop ? dTop : -1,
      hasLight ? light : undefined, hasGrey ? grey : 0);
    res.push(col[0], col[1], col[2], mat.v);
  }
  return res;
}

out.materials = materialSpecs.map((spec, index) => {
  const desc = spec.descriptor === null ? gen : JSON.parse(spec.descriptor);
  const mat = M.compile(desc, spec.detail >= 0 ? textures[spec.detail] : null, spec.facets >= 0 ? textures[spec.facets] : null);
  const r = Object.assign({}, spec);
  r.compiled = {
    lut: fnv(mat.lut), lutHead: Array.from(mat.lut.subarray(300, 330)), stone: mat.stone,
    stoneTurn: [mat.stoneTurn.angle, mat.stoneTurn.chroma, mat.stoneTurn.warm],
    stainTint: mat.stainTint, cavityTint: mat.cavityTint, satDust: mat.satDust, stainFade: mat.stainFade,
    drips: [mat.dripAmount, mat.dripLen, mat.dripScale, mat.dripStretch, mat.dripCover], streakAngle: mat.streakAngle,
    mips: mat.mips.map(m => [m.w, m.h, fnv(m.px)]), fmips: mat.fmips.map(m => [m.w, m.h, fnv(m.px)]),
    mipLevels: out.scales.map(s => M.mipLevel(mat, s)),
  };
  // automatic colours: the lights of the scene turned to this stone
  r.harmonize = [];
  for (const c of LIGHTS.concat([M.STAIN_TINT, M.CAVITY_TINT])) for (const refl of [false, true]) r.harmonize.push(M.harmonize(mat, c, refl));
  // texture samples: [chain, level, u, v] drawn, the four channels stored
  reseed(1000 + index);
  r.samples = [];
  for (let i = 0; i < 40; i++) {
    const chain = pick(2) ? mat.fmips : mat.mips, u = (next() - 0.5) * 20, v = (next() - 0.5) * 20;
    if (!chain.length) continue;
    const level = pick(chain.length);
    r.samples.push(...M.sample(mat, u, v, level, chain));
  }
  r.facetNormal = facetBatch(mat, 2000 + index, 60);
  r.colour = colourBatch(mat, 3000 + index, index === 0 ? 700 : index === 2 ? 500 : 120);
  // a larger batch by its hash only (the stored values above locate a difference; this one widens the net)
  r.colourHash = fnv(new Float64Array(colourBatch(mat, 4000 + index, 20000)));
  return r;
});
print(JSON.stringify(out));
