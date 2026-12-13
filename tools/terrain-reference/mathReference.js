// Writes riotEngine/tests/fixtures/terrain/math-reference.json: fingerprints of Math.sin, cos, tan,
// atan, atan2, exp, log2, pow and hypot as this JavaScript engine computes them, which
// terrain_math_tests (riotEngine/tests/terrain/mathTests.cpp) reproduces bit for bit with jsm::.
//
//     tools/terrain-reference/jsrun.sh tools/terrain-reference/mathReference.js \
//         > riotEngine/tests/fixtures/terrain/math-reference.json
//
// The file stays small because the inputs are not stored: both sides generate them from the same
// integer generator and the same recipes, which use only exact arithmetic. Per function and input
// range the file holds the recipe, a count, an FNV-1a hash over the 64-bit patterns of the results
// (low byte first, every NaN as 7ff8000000000000) and the first results in full, so that a
// mismatch can be located. Values that JSON cannot carry are written as the strings "-0", "NaN",
// "Infinity" and "-Infinity".
//
// Math.pow depends on the machine: SpiderMonkey computes everything but the simple cases with the
// C library's pow. Record this file on the reference machine (x86-64 Linux, glibc 2.28 or later,
// processor with FMA); see riotEngine/procgen/terrain/src/libmPow.hpp.

// ---------------------------------------------------------------- inputs
// A separate, trivial generator, as in coreReference.js. One stream per range.
let state = 0;
const next = () => { state = (Math.imul(state, 1103515245) + 12345) >>> 0; return state / 4294967296; };
// Recipes for one argument. mathTests.cpp implements the same five, with the same operations in the
// same order and the same number of next() calls.
const RECIPES = {
  uniform: (lo, hi) => lo + (hi - lo) * next(),
  // (1 + u) * one of `scales`, with a random sign if `signed`: spans many orders of magnitude
  scaled: (scales, signed) => { const s = scales[Math.floor(next() * scales.length)], m = 1 + next(); return (signed && next() < 0.5 ? -1 : 1) * m * s; },
  choice: values => values[Math.floor(next() * values.length)],
  integer: (lo, hi) => Math.floor(lo + (hi - lo + 1) * next()),
  // next to the multiples of `step` up to +-kmax * step
  near: (step, kmax, spread) => { const k = Math.floor(next() * (2 * kmax + 1)) - kmax; return k * step + (next() - 0.5) * spread; },
};

const TINY = [1e-300, 1e-250, 1e-200, 1e-150, 1e-100, 1e-50, 1e-30, 1e-20, 1e-12, 1e-9, 1e-7, 1e-6, 1e-5];
const HUGE = [1e7, 1e8, 1e9, 1e10, 1e12, 1e15, 1e18, 1e20, 1e22, 1e30, 1e50, 1e100, 1e200, 1e300];
const ALL = [1e-320, 1e-310, 1e-300, 1e-200, 1e-100, 1e-30, 1e-10, 1e-5, 1e-2, 1, 1e2, 1e5, 1e10, 1e30, 1e100, 1e200, 1e300];
const HALF_PI = Math.PI / 2;
const trig = [
  ['tiny', 20000, ['scaled', TINY, true]],
  ['within pi/4', 30000, ['uniform', -1, 1]],
  ['ordinary', 60000, ['uniform', -10, 10]],
  ['wide', 60000, ['uniform', -2000, 2000]],
  ['up to 1e6', 30000, ['uniform', -1e6, 1e6]],
  ['huge, up to 1e300', 10000, ['scaled', HUGE, true]],
  ['next to multiples of pi/2', 10000, ['near', HALF_PI, 1000, 1e-6]],
  ['very close to multiples of pi/2', 5000, ['near', HALF_PI, 100000, 1e-11]],
];
const AWKWARD = [0, -0, 1, -1, 0.5, 2, 10, 1e-320, 5e-324, 1.7976931348623157e308, 0.9999999999999999, 1.0000000000000002, -8, -0.5, 3, 1e155, 1e-155, Infinity, -Infinity, NaN];
const RANGES = {
  sin: trig, cos: trig, tan: trig,
  atan: [
    ['tiny', 20000, ['scaled', TINY, true]],
    ['within 1', 40000, ['uniform', -1, 1]],
    ['around the breakpoints', 20000, ['uniform', 0.4, 2.5]],
    ['ordinary', 60000, ['uniform', -10, 10]],
    ['wide', 60000, ['uniform', -2000, 2000]],
    ['huge', 20000, ['scaled', HUGE, true]],
  ],
  atan2: [
    ['all quadrants', 50000, ['uniform', -10, 10], ['uniform', -10, 10]],
    ['steep', 50000, ['uniform', -2000, 2000], ['uniform', -10, 10]],
    ['flat', 40000, ['uniform', -10, 10], ['uniform', -2000, 2000]],
    ['very different magnitudes', 40000, ['scaled', ALL, true], ['scaled', ALL, true]],
    ['y is zero or special', 10000, ['choice', [0, -0, 5e-324, -1e-300, 1, -1, Infinity, -Infinity]], ['uniform', -10, 10]],
    ['x is zero or special', 10000, ['uniform', -10, 10], ['choice', [0, -0, 5e-324, -1e-300, 1, -1, Infinity, -Infinity]]],
  ],
  exp: [
    ['tiny', 20000, ['scaled', TINY, true]],
    ['within 1', 40000, ['uniform', -1, 1]],
    ['ordinary', 50000, ['uniform', -10, 10]],
    ['whole range', 40000, ['uniform', -710, 710]],
    ['near overflow', 30000, ['uniform', 700, 710]],
    ['near underflow, subnormal results', 30000, ['uniform', -745.5, -700]],
    ['beyond', 10000, ['uniform', -2000, 2000]],
  ],
  log2: [
    ['ordinary', 50000, ['uniform', 0, 10]],
    ['wide', 40000, ['uniform', 0, 2000]],
    ['around 1', 40000, ['uniform', 0.5, 2]],
    ['next to 1', 20000, ['uniform', 0.999999, 1.000001]],
    ['all magnitudes, subnormal included', 50000, ['scaled', ALL, false]],
    ['half negative', 10000, ['uniform', -10, 10]],
  ],
  hypot: [
    ['ordinary', 50000, ['uniform', -10, 10], ['uniform', -10, 10]],
    ['wide', 50000, ['uniform', -2000, 2000], ['uniform', -2000, 2000]],
    ['mixed', 30000, ['uniform', -10, 10], ['uniform', -2000, 2000]],
    ['very different magnitudes', 50000, ['scaled', ALL, true], ['scaled', ALL, true]],
    ['both tiny, subnormal included', 15000, ['scaled', [5e-324, 1e-320, 1e-315, 1e-310, 1e-308, 1e-305, 1e-300, 1e-290], true], ['scaled', [5e-324, 1e-320, 1e-315, 1e-310, 1e-308, 1e-305, 1e-300, 1e-290], true]],
    ['both huge', 15000, ['scaled', [1e290, 1e300, 1e305, 1e307, 4e307], true], ['scaled', [1e290, 1e300, 1e305, 1e307, 4e307], true]],
    ['one is zero or special', 5000, ['choice', [0, -0, Infinity, -Infinity, 5e-324, 1]], ['scaled', ALL, true]],
  ],
  pow: [
    ['integer exponents 2, 3, 4, 7, -1, -2', 50000, ['uniform', -30, 30], ['choice', [2, 3, 4, 7, -1, -2]]],
    ['integer base, integer exponent', 30000, ['integer', -40, 40], ['choice', [0, 1, 2, 3, 4, 5, 7, 10, 13, 20, 31, 40, 63, 64, -1, -3]]],
    ['large integer base', 10000, ['integer', -3e9, 3e9], ['choice', [2, 3, 4, 5, 6, 7, 9]]],
    ['square roots', 20000, ['uniform', 0, 2000], ['choice', [0.5, -0.5]]],
    ['square roots, all magnitudes', 10000, ['scaled', ALL, false], ['choice', [0.5, -0.5]]],
    ['fractional exponents', 40000, ['uniform', 0, 10], ['choice', [1.7, 0.3, 2.5, -1.7, -0.3, -2.5, 2.6, 3.4, 1.5, 0.1, 0.75]]],
    ['cove profile: base 0..1, exponent 2.6..3.4', 40000, ['uniform', 0, 1], ['uniform', 2.6, 3.4]],
    ['all magnitudes', 30000, ['scaled', ALL, false], ['uniform', -3, 3]],
    ['awkward bases', 20000, ['choice', AWKWARD], ['uniform', -5, 5]],
    ['awkward bases, integer exponents', 10000, ['choice', AWKWARD], ['integer', -70, 70]],
    ['overflow and underflow', 20000, ['uniform', 0.5, 1.5], ['uniform', -3000, 3000]],
    ['subnormal results', 10000, ['uniform', 1.9, 2.1], ['uniform', -1075, -1020]],
    ['base next to 1, huge exponent', 20000, ['uniform', 0.999, 1.001], ['uniform', -1e6, 1e6]],
    ['negative base', 10000, ['uniform', -30, 0], ['integer', -40, 40]],
  ],
};
const SAMPLES = 30; // results written in full per range

// ---------------------------------------------------------------- output
const view = new DataView(new ArrayBuffer(8));
// FNV-1a over the 8 bytes of a double, low byte first.
const mix = (h, v) => {
  if (v !== v) { view.setUint32(0, 0, true); view.setUint32(4, 0x7ff80000, true); } else view.setFloat64(0, v, true);
  for (let i = 0; i < 8; i++) h = Math.imul(h ^ view.getUint8(i), 0x01000193);
  return h;
};
const enc = v => (Object.is(v, -0) ? '-0' : Number.isFinite(v) ? v : String(v));
const encRecipe = r => r.map(p => (Array.isArray(p) ? p.map(enc) : typeof p === 'number' ? enc(p) : p));

const out = { about: 'Reference results of the Math functions; see tools/terrain-reference/mathReference.js', ranges: [], special: [] };
let seed = 1000;
for (const fn of Object.keys(RANGES)) {
  const f = Math[fn];
  for (const [name, count, ...args] of RANGES[fn]) {
    state = seed += 7919;
    const samples = [];
    let h = 0x811c9dc5;
    for (let i = 0; i < count; i++) {
      const a = args.map(([kind, ...params]) => RECIPES[kind](...params)), r = f(...a);
      h = mix(h, r);
      if (i < SAMPLES) samples.push([...a, r].map(enc));
    }
    out.ranges.push({ fn, name, seed, count, args: args.map(encRecipe), hash: (h >>> 0).toString(16).padStart(8, '0'), samples });
  }
}
// Special values, one by one.
const S = [0, -0, 1, -1, Infinity, -Infinity, NaN];
for (const fn of ['sin', 'cos', 'tan', 'atan', 'exp', 'log2']) for (const x of [...S, 5e-324, 1e-320, 1.7976931348623157e308]) out.special.push([fn, [enc(x)], enc(Math[fn](x))]);
for (const fn of ['atan2', 'hypot']) for (const a of [...S, 5e-324, 1e300]) for (const b of [...S, 5e-324, 1e300]) out.special.push([fn, [enc(a), enc(b)], enc(Math[fn](a, b))]);
for (const x of [...S, 0.5, 2, -8, 10, 5e-324, 1e-160, 1e160, 3037000500, 2097152, -2097152, 4294967296, 9007199254740992, 9223372036854775808])
  for (const y of [...S, 2, 3, 4, 5, 6, 7, 8, 21, 31, 62, 63, 64, -2, -3, 0.5, -0.5, 1.5, 1e-320, 2147483647, -2147483648, 2147483648, 1e300])
    out.special.push(['pow', [enc(x), enc(y)], enc(Math.pow(x, y))]);
print(JSON.stringify(out));
