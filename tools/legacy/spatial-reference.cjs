// Recompute the oracle from the read-only integrated Foundry survey implementation.
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');
const root = path.resolve(__dirname, '../../Kovnica/izvor');
const source = name => fs.readFileSync(path.join(root, name), 'utf8');
// The integrated entry point first measures occupied air, then applies accepted architecture once.
if (process.argv[2] === '--project') {
    const modules = ['world-scale','movement-profile','construction','spatial-input','level','structural',
        'physics-world','building-frame','generator','spatial-analysis','spatial-sites','spatial-volumes',
        'spatial-design','architecture','architecture-environment','organic-level'].map(n=>n+'.js')
        .concat(['contours','sections','generator','organization','buildings'].map(n=>'../eksperiment/organika/'+n+'.js'),
            '../eksperiment/interaktivno/cjeline.js');
    const api = vm.runInNewContext(modules.map(source).join('\n')+
        ';({validate,generateLevel,analyzeSpace,organicArchitecture,architecturalSurvey})');
    const doc=api.validate(JSON.parse(fs.readFileSync(process.argv[3],'utf8')));
    const built=api.generateLevel(doc);
    const base=api.analyzeSpace(doc,built);
    const measured=api.architecturalSurvey(base,api.organicArchitecture(doc,built));
    process.stdout.write(JSON.stringify(measured));
    return;
}
const input = [
    {id:'soil', kind:'soil', bounds:{left:-10,right:12,top:5,bottom:7}},
    {id:'ceiling', kind:'slab', bounds:{left:-3,right:7,top:0,bottom:1}},
    {id:'pier', kind:'barrier', bounds:{left:3,right:4,top:1,bottom:5}}
];
const read = ['world-scale.js','structural.js','spatial-input.js','physics-world.js','spatial-analysis.js','spatial-design.js','spatial-sites.js'].map(source).join('\n');
const regions = vm.runInNewContext(read + `
const strips = spatialStrips({physics:{bodies: input.map(surveyedBody)}});
const groups = groupSpatialCells(spatialCells(strips, 7), strips).groups;
groups.map(g => {
    const r = describeRegion(g, {left:-10,right:12}, {});
    return {id:r.id, type:r.inferredType, floor:r.floorId || '', ceiling:r.ceilingId || '',
        left:r.environment.horizontalOpenness.left.openHeightM, right:r.environment.horizontalOpenness.right.openHeightM};
});`, {input});
const reservations = [{id:'lane',kind:'GameplayClearance',layer:'gameplay',bounds:{left:-2,right:5,top:.5,bottom:4}},
    {id:'motor',kind:'MechanismReservedSpace',layer:'gameplay',bounds:{left:1,right:2,top:2,bottom:3}}];
const conflicts = vm.runInNewContext(read + `
const result = {reservedSpaces:reservations,architecturalEvidence:[],occupiedSpaces:input.map(s=>{
 const b=s.bounds;return {ownerId:s.id,polygon:[pt(b.left,b.top),pt(b.right,b.top),pt(b.right,b.bottom),pt(b.left,b.bottom)]};
})};analyzeConflicts({paths:[],environment:{}},{plans:[],surveySupports:[]},result);
result.conflicts.map(c=>[c.objectId,c.reservationId,c.code]);`, {input,reservations});
const data = JSON.stringify({input,regions,reservations,conflicts},null,2) + '\n';
const fixture = path.resolve(__dirname,'../tests/fixtures/spatial-survey.json');
if(process.argv.includes('--write')) fs.writeFileSync(fixture,data);
else if(fs.readFileSync(fixture,'utf8') !== data) throw Error('Integrated survey oracle changed');
