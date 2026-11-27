// Development oracle. Read only committed JS and fixtures, even in a dirty checkout.
import { execFile } from 'node:child_process';
import { createHash } from 'node:crypto';
import { fileURLToPath } from 'node:url';
import { promisify } from 'node:util';
import vm from 'node:vm';

const revision = '11a1acfaef16ef4816ae8a87f8e79a50e2df77b1';
const [example, seedText, referenceDir = fileURLToPath(new URL('../../Kovnica/', import.meta.url))] = process.argv.slice(2);
const git = promisify(execFile);
async function read(path) {
    const { stdout } = await git('git', ['-C', referenceDir, 'show', revision + ':' + path]);
    return stdout;
}
const approved = JSON.parse(await read('provjere/odobrena-organika.json'));
if (!Object.hasOwn(approved.hashes, example) || !approved.seeds.map(String).includes(seedText)) {
    console.error('Uporaba: node tools/organic-reference.mjs A..I 7|37|144 [putanja-do-Kovnice]');
    process.exit(2);
}

const files = ['izvor/world-scale.js', ...['contours', 'sections', 'generator', 'examples']
    .map(name => 'eksperiment/organika/' + name + '.js')];
const sources = await Promise.all(files.map(read));
const api = vm.runInNewContext(sources.join('\n') +
    '\n;({ generate: OrganicFoundry.generate, examples: OrganicExamples })');
const input = { ...api.examples[example], seed: Number(seedText) };
const output = api.generate(input);
// Same number conversion and field order as the approved JS regression.
const rounded = JSON.stringify(output, (_, v) => typeof v === 'number' ? Number(v.toFixed(8)) : v);
const sha256 = createHash('sha256').update(rounded).digest('hex');
if (sha256 !== approved.hashes[example][seedText]) {
    throw Error('Rezultat odstupa od odobrenog otiska za ' + example + '/' + seedText);
}
console.log(JSON.stringify({ revision, approvedRevision: approved.revision, example, sha256, input, output }));
