const {test}=require('node:test');
const assert=require('node:assert/strict');
const fs=require('node:fs');
const path=require('node:path');
const vm=require('node:vm');
const {spawnSync}=require('node:child_process');
const root=path.resolve(__dirname,'../..');
const data=JSON.parse(fs.readFileSync(path.join(root,'CourseEditor/baseline.json'),'utf8'));
const context=vm.createContext({});
vm.runInContext(fs.readFileSync(path.join(root,'CourseEditor/bezier-paths.js'),'utf8'),context);
const C=vm.runInContext('CubicPaths',context);
const reference=r=>(['asphalt','wall','sponge','fence','screen'].includes(r.layer)||
  r.layer==='terrain'&&r.route==='main'&&r.part==='gravel-inner')&&
  !(r.layer==='asphalt'&&r.route==='mc'&&r.part!=='inner');
function fitted(){
  return data.runs.flatMap((run,i)=>reference(run)?[C.fit(data,i,s=>C.offsetPoint(data,run,s,0))]:[]);
}
test('Cartesian cubic fitting and exact subdivision',()=>{
  const paths=fitted();assert.ok(paths.length>40);
  for(const path of paths){
    const run=data.runs[path.run],a=path.anchors;
    assert.equal(a[0].s,run.points[0][0]);assert.equal(a.at(-1).s,run.points.at(-1)[0]);
    for(let i=1;i<a.length;i++){
      const chord=C.sub(a[i].p,a[i-1].p),len=C.dot(chord,chord);
      const u=C.dot(C.sub(a[i-1].out,a[i-1].p),chord)/len;
      const v=C.dot(C.sub(a[i].in,a[i-1].p),chord)/len;
      assert.ok(u>=-1e-5&&v<=1.00001&&u<=v+1e-5,`ordered handles on run ${path.run}`);
    }
  }
  const p=paths.find(p=>data.runs[p.run].layer==='wall'&&p.anchors.length>3);
  const a=structuredClone(p.anchors[1]),b=structuredClone(p.anchors[2]);
  const idx=C.split(data,p,1,.37);assert.ok(idx>0);
  for(let i=0;i<=20;i++){
    const t=i/20,w=t<=.37?C.cubic(p.anchors[1],p.anchors[2],t/.37):
      C.cubic(p.anchors[2],p.anchors[3],(t-.37)/.63);
    assert.ok(C.distance(C.cubic(a,b,t),w)<1e-8);
  }
});
test('Python accepts every reference and agrees on cross-sections',()=>{
  const python=process.env.COURSE_TEST_PYTHON||path.join(root,'.codex-debug/course-venv/Scripts/python.exe');
  if(!fs.existsSync(python))return;
  const paths=fitted(),doc={version:1,controls:[],beziers:paths};
  const input=JSON.stringify(doc);
  const script=`import json,sys
from CourseEditor.adjustments import Adjustments
from CourseEditor import bezier_paths as b
d=json.load(sys.stdin);a=Adjustments(d)
print(json.dumps([a.paths.offset(a.paths.find(b.baseline()['runs'][p['run']]['layer'],b.baseline()['runs'][p['run']]['route'],b.baseline()['runs'][p['run']]['side'],(p['anchors'][0]['s']+p['anchors'][1]['s'])/2)) for p in d['beziers']]))`;
  const result=spawnSync(python,['-c',script],{cwd:root,input,encoding:'utf8',maxBuffer:8e6,windowsHide:true});
  assert.equal(result.status,0,result.stderr);
  const values=JSON.parse(result.stdout);
  paths.forEach((p,i)=>{
    const run=data.runs[p.run],s=(p.anchors[0].s+p.anchors[1].s)/2;
    const js=C.offset(data,C.locate(data,[p],run.layer,run.route,run.side,s));
    assert.ok(Math.abs(js-values[i])<1e-8,`cross-section parity on run ${p.run}`);
  });
});
