// Writes riotEngine/tests/fixtures/terrain/core-reference.json: outputs of Rock.core for fixed
// inputs, which terrain_core_tests reproduces bit for bit.
//
//     tools/terrain-reference/jsrun.sh tools/terrain-reference/coreReference.js \
//         > riotEngine/tests/fixtures/terrain/core-reference.json
const C = Rock.core;
const out = {};
// A separate, trivial generator for test inputs, so the inputs do not depend on the code under test.
let state = 12345;
const next = () => { state = (Math.imul(state, 1103515245) + 12345) >>> 0; return state / 4294967296; };

out.mulberry = [0, 1, 37, 4294967295, -5, 2.9, 123456789012].map(seed => { const r = C.mulberry32(seed); return [seed, r(), r(), r(), r(), r()]; });
out.ihash = [];
for (const [x, y, s] of [[0, 0, 0], [1, 2, 3], [-1, -2, -3], [1.9, -1.9, 7], [100000, 200000, 2147483647], [5e9, -5e9, 3e10], [12, 34, 0x5a17 + 2 * 7919]]) out.ihash.push([x, y, s, C.ihash(x, y, s)]);
out.perlin = [];
for (let i = 0; i < 60; i++) { const x = (next() - 0.5) * 400, y = (next() - 0.5) * 400, s = Math.floor(next() * 100000); out.perlin.push([x, y, s, C.perlin(x, y, s)]); }
out.round = [-2.5, -0.5, -0.4, 0.5, 1.5, 2.5, 0.49999999999999994, -1.005, 1.005, 123.455, -123.455, 4503599627370497].map(v => [v, Math.round(v), C.r2(v)]);
const pts = [{ x: 0, y: 455 }, { x: 220, y: 400 }, { x: 520, y: 280 }, { x: 800, y: 215 }, { x: 800.5, y: 215 }, { x: 1000, y: 205 }, { x: 1250, y: 250 }, { x: 1550, y: 370 }, { x: 1800, y: 450 }];
const sampler = C.monotoneSampler(pts);
out.sampler = { points: pts.map(p => [p.x, p.y]), samples: [] };
for (let x = -20; x <= 1820; x += 7.3) out.sampler.samples.push([x, sampler(x)]);
out.samplerSingle = C.monotoneSampler([{ x: 3, y: 9 }])(100);
{
  const w = 23, h = 17, mask = new Uint8Array(w * h);
  for (let i = 0; i < w * h; i++) mask[i] = next() < 0.8 ? 1 : 0;
  out.chamfer = { w, h, unit: 3, mask: Array.from(mask), d: Array.from(C.chamferDT(mask, w, h, 3)) };
}
{
  const a32 = new Float32Array(40), a64 = [];
  for (let i = 0; i < 40; i++) { a32[i] = next() * 100; a64.push(next() * 100); }
  out.blur = { r: 3, in32: Array.from(a32), in64: a64.slice(), out32: Array.from(C.blur1D(a32, 3)), out64: C.blur1D(a64, 3).slice() };
}
{
  const ring = [];
  for (let k = 0; k < 90; k++) { const t = k / 90 * Math.PI * 2, r = 80 + 30 * Math.sin(5 * t) + 4 * next(); ring.push(300 + Math.cos(t) * r, 200 + Math.sin(t) * r * 0.7); }
  const tests = [];
  for (let i = 0; i < 40; i++) { const x = 150 + next() * 300, y = 100 + next() * 200; tests.push([x, y, C.pointInRings([ring, C.ellipseRing(300, 200, 20, 10, 0.3, 12)], x, y)]); }
  out.polygon = {
    ring, area: C.ringArea(ring), bbox: C.ringBBox(ring), reversed: C.reverseRing(ring), inside: tests,
    simplified: [0.4, 2, 8].map(eps => [eps, C.simplifyRing(ring, eps)]),
    tiny: C.simplifyRing([0.123456, 1.987654, 5.5, 2.25, 3.14159, 9.99999], 1),
  };
}
out.ellipse = [[100, 50, 30, 12, 0.4, 16], [0, 0, 5.5, 9.25, -2.2, 7]].map(a => [a, C.ellipseRing(...a)]);
out.swept = [[100, 50, 30, 12, 0.4, 0, 16, 12], [100, 50, 30, 12, 0.4, -9.6, 9.6, 14], [10, 20, 6, 6, 0, 0, 0, 8]].map(a => [a, C.sweptEllipseRing(...a)]);
out.sweptWobble = C.sweptEllipseRing(100, 50, 30, 12, 0.4, 5, -11, 16, t => 2 * Math.sin(3 * t));
// Number formatting: the text of JSON.stringify for awkward values.
const numbers = [0, -0, 1, -1, 0.1, 100, 1e21, 1e-7, 123456789012345680000, 1.5e-10, 0.000001, 1e-6, 123.456, 5e-324, 1.7976931348623157e308, 4294967295, 0.30000000000000004, 100000, 1e5, 2.5e-5, 12345678901234567890, 0.1 + 0.7];
out.numbers = { values: numbers, text: JSON.stringify(numbers) };
out.math = [];
for (let i = 0; i < 200; i++) {
  const x = (next() - 0.5) * 20, y = (next() - 0.5) * 2000;
  out.math.push([x, y, Math.sin(x), Math.cos(x), Math.tan(x), Math.atan(x), Math.atan2(y, x), Math.exp(x), Math.pow(Math.abs(x), 1.7), Math.hypot(x, y), Math.sin(y), Math.cos(y), Math.log2(Math.abs(y) + 1e-3)]);
}
print(JSON.stringify(out));
