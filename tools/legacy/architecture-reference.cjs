// Development-only oracle. Load committed sources even when the reference worktree has local exports.
const {execFileSync} = require('node:child_process');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');
const root = path.resolve(__dirname, '../../Kovnica');
const revision = '11a1acfaef16ef4816ae8a87f8e79a50e2df77b1';
const read = name => execFileSync('git', ['-C',root,'show',revision+':'+name], {encoding:'utf8'});
const modules = ['world-scale','movement-profile','construction','spatial-input','level','structural','physics-world','building-frame','generator','spatial-analysis','spatial-sites','spatial-volumes','spatial-design','architecture','architecture-environment','organic-level'].map(n=>'izvor/'+n)
    .concat(['contours','sections','generator','organization','buildings'].map(n=>'eksperiment/organika/'+n), 'eksperiment/interaktivno/cjeline');
const api = vm.runInNewContext(modules.map(p=>read(p+'.js')).join('\n')+';OrganicContours.flatten=()=>[];({validate,generateLevel})');
const cases = vm.runInNewContext(read('provjere/prostori-4-6-1.cjs')+';module.exports',{module:{exports:{}}});
const out = process.argv[2];
fs.mkdirSync(out,{recursive:true});
function save(name,doc) {
    const result = api.generateLevel(api.validate(JSON.parse(JSON.stringify(doc)))).organic;
    const buildings=result.buildings.map(h=>({id:h.id, roof:h.roof, floor:h.floor.map(({x,y})=>({x,y})), roots:h.roots.map(a=>a.id),
        dividers:h.dividers.map(d=>d.id), panels:h.panels.map(p=>({id:p.id,room:p.roomId,role:p.function,reason:p.why,mount:p.mount,roots:p.roots,target:p.target,outline:p.outline,rim:p.openings[0]?.rim??[]}))}));
    fs.writeFileSync(path.join(out,name+'.json'),JSON.stringify({doc,buildings,reasons:result.reasons.map(r=>[r.owner,r.reason])}));
}
for(const c of cases) for(const seed of [1,37,144]){
    const d=JSON.parse(JSON.stringify(c.doc));d.generation.seed=seed;save(c.id+'-'+seed,d);
}
let state=973;
const random=()=>{state=(Math.imul(1664525,state)+1013904223)>>>0;return state/2**32};
for(let i=0;i<24;i++){
    const d=JSON.parse(JSON.stringify(cases[7].doc)), seam=Math.round(random()*12-6),top=-4-random()*10;
    d.generation.seed=Math.floor(random()*100000); d.paths[0].points[1].y-=random()*2;
    Object.assign(d.environment.areas[0].bounds,{right:seam,top});
    Object.assign(d.environment.areas[1].bounds,{left:seam,top});
    if(i%3===0)d.environment.areas[1].bounds.left-=1+random()*3;
    save('variation-'+i,d);
}
for(const purpose of ['passage','service','storage']) {
    const d=JSON.parse(JSON.stringify(cases[3].doc));d.environment.areas[0].purpose=purpose;save(purpose,d);
}
const deep=JSON.parse(JSON.stringify(cases[3].doc));deep.environment.areas.push({...deep.environment.areas[0],id:'Rear shop',purpose:'workshop',depthLayer:'background'});save('rear',deep);
const sky=JSON.parse(JSON.stringify(cases[3].doc));sky.environment.areas.push({id:'Sky',purpose:'exterior',openness:'open',bounds:{left:-3,right:3,top:-3,bottom:5}});save('sky',sky);
// A supported gallery reaches two separate envelopes in the earlier interactive regression.
const bridgeDoc=JSON.parse(JSON.stringify(cases[3].doc));
bridgeDoc.paths=[['West landing',-21,-12],['East landing',11,21],['Connecting deck',-17,17]]
    .map(([id,l,r])=>({id,name:id,points:[{x:l,y:0},{x:r,y:0}]}));
bridgeDoc.environment.areas=[['West hall','hall',-23,-10,-10],['East shop','workshop',10,23,-13]]
    .map(([id,purpose,left,right,top])=>({id,purpose,bounds:{left,right,top,bottom:5},openness:'auto',snap:false}));
// Place real surveyed mounts within reach of both envelope edges. A deck without two shared
// roots is a negative case, even if the endpoints visually reach the neighboring halls.
bridgeDoc.foundationBeds=[];
bridgeDoc.supportAnchors=[-15,0,15].map(x=>({id:'Bearing '+x,x,y:5,kind:'mount'}));
let joined;
for(const width of [13,11,10,9,8,7]){
    bridgeDoc.paths[2].points=[{x:-width-2,y:0},{x:width+2,y:0}];
    bridgeDoc.paths[0].points=[{x:-width-6,y:0},{x:-width+1,y:0}];
    bridgeDoc.paths[1].points=[{x:width-1,y:0},{x:width+6,y:0}];
    bridgeDoc.supportAnchors[0].x=-width;bridgeDoc.supportAnchors[2].x=width;
    bridgeDoc.environment.areas[0].bounds.left=-width-6;bridgeDoc.environment.areas[0].bounds.right=-width+2;
    bridgeDoc.environment.areas[1].bounds.left=width-2;bridgeDoc.environment.areas[1].bounds.right=width+6;
    joined=api.generateLevel(api.validate(JSON.parse(JSON.stringify(bridgeDoc)))).organic.joins;
    if(joined.length)break;
}
if(!joined.length)throw Error('No shared-root passage in the positive connection fixture');
save('connection',bridgeDoc);
const connection=JSON.parse(fs.readFileSync(path.join(out,'connection.json')));
connection.joins=joined.flatMap(join=>join.ends.map(e=>({
    connection:join.id,building:e.building,root:e.root,route:join.route,receiver:e.lap?.receiver??'',x:e.x,y:e.y})));
fs.writeFileSync(path.join(out,'connection.json'),JSON.stringify(connection));
