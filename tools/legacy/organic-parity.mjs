// Compare native IEEE double output in the reference schema with the original JS rounding rule.
import assert from 'node:assert/strict';
import {execFile} from 'node:child_process';
import {createHash} from 'node:crypto';
import {readFile, writeFile} from 'node:fs/promises';
import {createRequire} from 'node:module';
import {fileURLToPath} from 'node:url';
import {promisify} from 'node:util';
import vm from 'node:vm';

const exec = promisify(execFile);
const repo = fileURLToPath(new URL('../../Kovnica/', import.meta.url));
const revision = '11a1acfaef16ef4816ae8a87f8e79a50e2df77b1';
const read = async file => (await exec('git', [ '-C', repo, 'show', revision + ':' + file ])).stdout;
const files = [
    'izvor/world-scale.js',
    ...['contours', 'sections', 'generator', 'examples'].map(n => 'eksperiment/organika/' + n + '.js')
];
const sources = await Promise.all(files.map(read));
const source = sources.join('\n');
const api = vm.runInNewContext(
    source +
    ';({examples:OrganicExamples,sections:OrganicSections,generate:OrganicFoundry.generate,validate:OrganicFoundry.validateGraph,blocked:OrganicSections.blocked,flatten:OrganicContours.flatten})');
const approved = JSON.parse(await read('provjere/odobrena-organika.json'));
const [binary, stage = 'full'] = process.argv.slice(2);
if (!binary || !['sections', 'plan', 'full', 'extended', 'visual', 'bench', 'levels'].includes(stage)) {
    throw Error(
        'Usage: node tools/organic-parity.mjs probe sections|plan|full|extended|bench|visual|levels [output]');
}
const id = s => s.split('').map(c => c.charCodeAt(0).toString(16).padStart(4, '0')).join('');
const path = p => [id(p.id), p.points.length, ...p.points.flatMap(q => [q.x, q.y])];
const anchor = a => [id(a.id), a.kind, a.x, a.y];
const canonical = obj => JSON.stringify(obj, (_, v) => typeof v === 'number' ? Number(v.toFixed(8)) : v);
async function native(words) {
    const pending = exec(binary, [], {maxBuffer : 96 * 1024 * 1024});
    pending.child.stdin.end(words.join(' ') + '\n');
    return JSON.parse((await pending).stdout);
}
function compare(label, actual, expected) {
    const left = canonical(actual), right = canonical(expected);
    if (left !== right) {
        const mismatch = (a, b, key) => {
            if (typeof a !== 'object' || a === null || b === null || typeof b !== 'object') {
                throw Error(label + ' ' + key + ': native ' + a + ' reference ' + b);
            }
            for (const k of new Set([...Object.keys(a), ...Object.keys(b) ])) {
                if (JSON.stringify(a[k]) !== JSON.stringify(b[k])) {
                    mismatch(a[k], b[k], key + '[' + (a.id ?? k) + '].' + k);
                }
            }
            throw Error(label + ' property order at ' + key);
        };
        mismatch(JSON.parse(left), JSON.parse(right), 'output');
    }
}
if (stage === 'levels') {
    const files = [
        ...['world-scale', 'movement-profile', 'construction', 'spatial-input', 'level', 'structural',
            'physics-world', 'building-frame', 'generator', 'spatial-analysis', 'spatial-sites',
            'spatial-volumes', 'spatial-design', 'architecture', 'architecture-environment', 'organic-level']
            .map(name => 'izvor/' + name + '.js'),
        ...['contours', 'sections', 'generator', 'organization', 'buildings']
            .map(name => 'eksperiment/organika/' + name + '.js'),
        'eksperiment/interaktivno/cjeline.js'
    ];
    const legacy = vm.runInNewContext((await Promise.all(files.map(read))).join('\n') +
        ';({validate, organicIntent, islands: ConstructionIslands, core: OrganicFoundry})');
    const demo = JSON.parse(await readFile(new URL('../docs/examples/gantry-yard.foundry.json', import.meta.url)));
    const rounded = structuredClone(demo);
    rounded.paths[1].rounding = 0.5;
    rounded.elementOverrides = {[rounded.paths[1].id]: {variant: 52}};
    const rear = structuredClone(demo);
    rear.paths[0].depth = 'back';
    const cases = [
        ['platform', JSON.parse(await read('prikazi/faza-4-6-1/01-platforma.foundry.json'))],
        ['workshop', JSON.parse(await read('prikazi/faza-4-6-1/07-radionica.foundry.json'))],
        ['recorded edits', demo], ['rounded local reroll', rounded], ['rear plane', rear]
    ];
    for (const [name, document] of cases) {
        const actual = await native(['level', JSON.stringify(document)]);
        const groups = legacy.islands.split(legacy.organicIntent(legacy.validate(structuredClone(document))));
        const planner = legacy.islands.planner(legacy.core.generate);
        assert.equal(Object.keys(actual).length, groups.length, name);
        for (const group of groups) {
            compare(name, actual[group.doc.paths[0].id], planner.prepare(group).world);
        }
        console.log(name, groups.length, 'complete island outputs matched');
    }
}
if (stage === 'sections') {
    const fixture = api.examples.E, p = fixture.paths[0], a = fixture.supportAnchors[1];
    for (const [kind, args, words] of [
             [ 'girder', [ p ], path(p) ], [ 'column', [ a, -14 ], [...anchor(a), -14 ] ],
             [ 'shoulder', [ p, a, 16, 4, true, .65, .5 ], [...path(p), ...anchor(a), 16, 4, 1, .65, .5 ] ],
             [ 'shoulder', [ p, a, 1, 3, false, .2, 0 ], [...path(p), ...anchor(a), 1, 3, 0, .2, 0 ] ]]) {
        compare(kind, await native([ kind, ...words ]), api.sections[kind](...args));
    }
    console.log('4 isolated sections, outlines, holes and guides match');
}
function encode(d) {
    return [
        d.version ?? "4.2", d.units, d.seed, d.paths.length, ...d.paths.flatMap(path),
        d.supportAnchors.length, ...d.supportAnchors.flatMap(anchor), d.reservations.length,
        ...d.reservations.flatMap(
            r => [id(r.id), r.bounds.left, r.bounds.right, r.bounds.top, r.bounds.bottom])
    ];
}
if (stage === 'plan' || stage === 'full') {
    for (const [letter, example] of Object.entries(api.examples)) {
        for (const seed of approved.seeds) {
            const d = {...example, seed}, expected = api.generate(d);
            const actual = await native([ stage, ...encode(d) ]);
            if (stage === 'plan') {
                expected.contours = [];
            }
            compare(letter + '/' + seed, actual, expected);
            if (stage === 'full') {
                assert.equal(createHash('sha256').update(canonical(actual)).digest('hex'),
                             approved.hashes[letter][seed]);
            }
        }
        console.log(letter, stage, '7/37/144 PASS');
    }
}

if (stage === 'extended') {
    // Replay the pinned assertions twice. The second pass consumes native responses in call order,
    // including fresh repeat/permutation runs. The historical harness itself is never edited.
    const suite = await read('provjere/organika-4-2.cjs');
    const requireBuiltin = createRequire(import.meta.url);
    function replay(generate) {
        const requireFixture = name => {
            if (name === './odobrena-organika.json') {
                return approved;
            }
            if (name === 'node:vm') {
                return {runInNewContext : () => ({...api, generate})};
            }
            if (name === 'node:fs') {
                return {readFileSync : path => sources[files.findIndex(f => path.endsWith('/' + f))]};
            }
            return requireBuiltin(name);
        };
        vm.runInNewContext(suite,
                           {require : requireFixture, __dirname : repo + 'provjere', console : {log() {}}});
    }
    const requests = [];
    replay(input => {
        const copy = structuredClone(input);
        requests.push(copy);
        return api.generate(copy);
    });
    const responses = [];
    for (const input of requests) {
        if (input.version !== '4.2') {
            await assert.rejects(native([ 'full', ...encode(input) ]), /Unsupported organic envelope/);
            responses.push(null);
        } else {
            const actual = await native([ 'full', ...encode(input) ]);
            compare(input.name + '/' + input.seed, actual, api.generate(input));
            responses.push(actual);
        }
    }
    let index = 0;
    replay(input => {
        assert.deepEqual(JSON.parse(JSON.stringify(input)), JSON.parse(JSON.stringify(requests[index])));
        const result = responses[index++];
        if (result === null) {
            throw Error('Unsupported organic envelope');
        }
        return result;
    });
    assert.equal(index, requests.length);
    console.log('91 scaled/seeded/asymmetric cases plus special cases; all', index,
                'native requests verified');
}
if (stage === 'bench') {
    for (const letter of ['A', 'D']) {
        const input = api.examples[letter], rows = await native([ 'bench', ...encode(input) ]);
        const js = [];
        for (let i = -3; i < 31; ++i) {
            const start = performance.now();
            api.generate(input);
            const elapsed = performance.now() - start;
            if (i >= 0) {
                js.push(elapsed);
            }
        }
        for (const [i, name] of ['planning', 'sections', 'graph', 'union', 'total', 'JS total'].entries()) {
            const samples = (i === 5 ? js : rows.map(row => row[i])).sort((a, b) => a - b);
            console.log(letter, name, ...[15, 29, 30].map(k => samples[k].toFixed(3)));
        }
    }
}
if (stage === 'visual') {
    const pairs = {};
    for (const [letter, input] of Object.entries(api.examples)) {
        const actual = await native([ 'full', ...encode(input) ]), expected = api.generate(input);
        compare(letter + '/' + input.seed, actual, expected);
        pairs[letter] = {input, native : actual.contours, reference : expected.contours};
    }
    await writeFile(process.argv[4], JSON.stringify(pairs));
}
