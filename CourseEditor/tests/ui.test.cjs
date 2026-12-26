// Exercise editor state and pointer interaction without opening a browser.
const {test}=require('node:test');
const assert=require('node:assert/strict');
const fs=require('node:fs');
const path=require('node:path');
const vm=require('node:vm');
const root=path.resolve(__dirname,'..');

test('selection, drag, range editing, history and save',async()=>{
  const baseline=JSON.parse(fs.readFileSync(path.join(root,'baseline.json'),'utf8'));
  const elements=new Map();
  const context=new Proxy({}, {get:(o,k)=>o[k]||(()=>{}),set:(o,k,v)=>(o[k]=v,true)});
  class Element {
    constructor(id=''){this.id=id;this.events={};this.style={};this.dataset={};this.tagName='DIV';this.value='';}
    addEventListener(name,fn){this.events[name]=fn;}
    replaceChildren(){} append(){} setPointerCapture(){} click(){this.onclick?.();}
    getContext(){return context;}
    getBoundingClientRect(){return {left:0,top:0,width:900,height:600};}
  }
  const get=id=>{if(!elements.has(id))elements.set(id,new Element(id));return elements.get(id);};
  const document={getElementById:get,createElement:()=>new Element(),createTextNode:()=>({}),
    querySelectorAll:()=>[],activeElement:new Element()};
  class Option extends Element {constructor(label,value){super();this.label=label;this.value=value;}}
  let saved;
  const sandbox={document,Option,window:{devicePixelRatio:1,addEventListener(){}},
    ResizeObserver:class{observe(){}},console,Math,Date,JSON,Map,Set,Number,
    fetch:async(url,options)=>({ok:true,json:async()=>{
      if(url==='/baseline.json')return baseline;
      if(url==='/api/state')return {editorProtocol:5,document:{version:1,controls:[],ranges:{}},revision:'r',token:'t',aerialAvailable:false};
      if(url==='/api/edits'){saved=JSON.parse(options.body);return {document:saved.document,revision:'r2'};}
      throw Error(url);
    }})};
  vm.createContext(sandbox);
  vm.runInContext(fs.readFileSync(path.join(root,'bezier-paths.js'),'utf8'),sandbox);
  await vm.runInContext(fs.readFileSync(path.join(root,'app.js'),'utf8'),sandbox);
  const run=code=>vm.runInContext(code,sandbox);
  run("$('bezier-mode').checked=false;$('bezier-mode').onchange()");
  assert.equal(run('data.routes.main.length'),2045);
  run("chooseLayer('wall'); view={x:0,y:0,z:1}; selection={run:data.runs.find(r=>r.rangeKey==='wall:-1:117:560'),station:300}; draw();");
  const p=run('screen(mapPoint(selection.run,basePoint(selection.run,300)))');
  const n=run('normal(selection.run.route,selection.run.side,300)');
  const event=(x,y,button=0)=>({clientX:x,clientY:y,button,pointerId:1,preventDefault(){}});
  get('map').events.pointerdown(event(...p));
  get('map').events.pointermove(event(p[0]+n[0]*.5,p[1]+n[1]*.5));
  get('map').events.pointerup(event(...p));
  assert.equal(run('doc.controls.length'),1);
  assert.ok(Math.abs(run('doc.controls[0].lateral')-.5)<.001);
  assert.ok(run("profile('fence','main',-1,300)[0]")>.49);
  const section=get('section');
  section.events.pointerdown(event(100,100));
  section.events.pointermove(event(100,90));
  section.events.pointerup(event(100,90));
  assert.ok(run('doc.controls[0].height')>0);
  run("remember(); setRange('kerb:-1:299:361',297,365); changed();");
  assert.equal(run("doc.ranges['kerb:-1:299:361'].end"),365);
  assert.equal(run("setRange('kerb:-1:299:361',400,440)"),false);
  run('historyMove(undo,redo)');
  assert.equal(run("Object.keys(doc.ranges).length"),0);
  await run('save()');
  assert.equal(saved.document.controls.length,1);
  assert.equal(run('dirty()'),false);
});
