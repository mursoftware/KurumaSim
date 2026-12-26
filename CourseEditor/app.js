'use strict';
const $ = id => document.getElementById(id);
const layers = {
  asphalt: ['アスファルト', '#4de4d4'], kerb: ['縁石', '#ff796b'],
  terrain: ['芝・土地帯', '#9cdb64'], sponge: ['スポンジ', '#ff75bc'],
  wall: ['壁', '#ffab46'], fence: ['フェンス', '#69b9ff'], screen: ['遮音板', '#d2a3ff']
};
const routeNames = {main:'本コース', pit:'ピット', mc:'MC シケイン',
  'service-rail':'サービス道路の柵', 'mc-rail':'MC 防護柵'};
const allowed = {main:Object.keys(layers), pit:['asphalt'], mc:['asphalt','kerb','terrain'],
  'service-rail':['wall'], 'mc-rail':['wall']};
const keys = ['lateral','elevation','height','width','soil'];
const editableKeys = [...keys,'tangent','elevationTangent'];
const canvas = $('map'), ctx = canvas.getContext('2d'), section = $('section'), sc = section.getContext('2d');
let data, doc, revision, token, saved, active='asphalt', route='all', selection=null, selectedId=null;
let image=null, showPhoto=true, showOriginal=true, undo=[], redo=[], drag=null, pointer=null;
let sectionScale=null, sectionDrag=null;
let generationActive=false, generationMode='preview';
let virtualSelected=null, showGuides=true, showTangents=true, guideCache=new Map(), splineCache=new Map();
let bendMode=false, selectedBendId=null, profileIndex=null;
let bezierMode=true, selectedCurveRun=null, selectedCurveAnchor=0;
const GUIDE_SPACING=25;
let view={x:0,y:0,z:1}, size={w:1,h:1}, visible=new Set(Object.keys(layers)), cache=new Map(), pointCache=new Map();
const clone = x => JSON.parse(JSON.stringify(x));
const clamp = (x,a,b) => Math.max(a,Math.min(b,x));
const mod = (x,n) => ((x%n)+n)%n;
const smooth = x => { x=clamp(x,0,1); return x*x*(3-2*x); };
const status = msg => { $('status').textContent=msg; };
function currentControl(){return doc.controls.find(c=>c.id===selectedId)||(virtualSelected?.id===selectedId?virtualSelected:null);}
function guideHandles(){
  if(!data||!doc||!showGuides)return [];
  const key=active+'|'+route+'|'+JSON.stringify(doc.ranges||{});
  if(guideCache.has(key))return guideCache.get(key);
  const result=[],seen=new Set();
  for(const run of data.runs){
    if(run.layer!==active||(route!=='all'&&run.route!==route))continue;
    // Main kerbs share a profile across their inner and outer edges.
    if(run.route==='main'&&run.layer==='kerb'&&run.part==='outer')continue;
    if(run.layer==='terrain'&&run.part==='gravel-outer')continue;
    const pts=pointsFor(run),a=pts[0][0],b=pts.at(-1)[0],r=data.routes[run.route];
    const stations=b-a<8?[(a+b)/2]:[a,b];
    for(let s=Math.ceil((a+4)/GUIDE_SPACING)*GUIDE_SPACING;s<b-4;s+=GUIDE_SPACING)stations.push(s);
    for(let s of stations){
      s=r.closed?mod(s,r.length):clamp(s,0,r.length-1e-6);
      s=Number(s.toFixed(3));
      s=Math.min(s,Math.floor((r.length-1e-6)*1000)/1000);
      const id=['guide',run.layer,run.route,run.side,run.part,s].join(':');
      if(seen.has(id))continue;seen.add(id);
      result.push({id,auto:true,layer:run.layer,route:run.route,side:run.side,part:run.part,station:s,
        radius:GUIDE_SPACING,inHandle:GUIDE_SPACING/3,outHandle:GUIDE_SPACING/3,follow:true,
        lateral:0,elevation:0,height:0,width:0,soil:0,tangent:0,elevationTangent:0,run});
    }
  }
  if(guideCache.size>12)guideCache.clear();guideCache.set(key,result);return result;
}
function coveredGuide(c){
  const n=data.routes[c.route].length,closed=data.routes[c.route].closed;
  return doc.controls.some(p=>{
    if(p.mode==='bend'||p.layer!==c.layer||p.route!==c.route||p.side!==c.side)return false;
    let d=Math.abs(p.station-c.station);if(closed)d=Math.min(d,n-d);return d<4;
  });
}
function guidePoint(c){return screen(mapPoint(c.run,basePoint(c.run,c.station)));}
function handleWorld(c,run,s,value){
  const pt=basePoint(run,s), own=c.mode==='spline'?
    splineValue(splineNodes(c.layer,c.route,c.side),pt[0],data.routes[c.route])[0]:contribution(c,pt[0])[0];
  const total=profile(c.layer,c.route,c.side,pt[0])[0];
  return mapPoint(run,pt,true,{layer:c.layer,route:c.route,side:c.side,lateral:total-own+value});
}
function splineLimits(c){
  const nodes=splineNodes(c.layer,c.route,c.side),routeData=data.routes[c.route],split=splineSplit(c.layer,c.route,c.side,c.station);
  let prev,next;
  if(split.neighbors.length){[prev,next]=split.neighbors;}
  else {
    const i=nodes.findIndex(n=>Math.abs(n.station-split.node.station)<1e-5);
    prev=i>0?nodes[i-1]:(routeData.closed?nodes.at(-1):null);
    next=i+1<nodes.length?nodes[i+1]:(routeData.closed?nodes[0]:null);
  }
  const dist=(a,b)=>routeData.closed?mod(b-a,routeData.length):b-a;
  return {inHandle:prev?Math.max(0,dist(prev.station,split.node.station)-prev.outHandle):0,
    outHandle:next?Math.max(0,dist(split.node.station,next.station)-next.inHandle):0};
}
function handleLength(c,k){
  if(c[k]!=null)return c[k];
  if(c.mode==='spline')return splineSplit(c.layer,c.route,c.side,c.station).node[k];
  return c.radius/3;
}
function splineHandleBasis(c,run,s,a,b,loop){
  const value=c.lateral||0,at=(t,v)=>handleWorld(c,run,t,v);
  const p=at(s,value),unit=at(s,value+1),n=[unit[0]-p[0],unit[1]-p[1]];
  const lo=loop?s-.05:Math.max(a,s-.05),hi=loop?s+.05:Math.min(b,s+.05);
  if(hi<=lo)return null;
  const p0=at(lo,value),p1=at(hi,value),d=[(p1[0]-p0[0])/(hi-lo),(p1[1]-p0[1])/(hi-lo)];
  return {p,n,d};
}
function moveSplineStation(c,requested){
  const route=data.routes[c.route],nodes=splineNodes(c.layer,c.route,c.side),i=nodes.findIndex(n=>n.control?.id===c.id);
  if(i<0)return;
  const a=i?nodes[i-1]:(route.closed?nodes.at(-1):null),b=nodes[i+1]||(route.closed?nodes[0]:null);
  if(!a||!b)return;
  const x=nodes[i],left=route.closed?mod(x.station-a.station,route.length):x.station-a.station;
  const right=route.closed?mod(b.station-x.station,route.length):b.station-x.station;
  const lo=Math.max(0,x.station-left+a.outHandle+x.inHandle+1e-5);
  const hi=Math.min(route.length-1e-6,x.station+right-b.inHandle-x.outHandle-1e-5);
  if(hi<lo)return;
  const grid=Math.round(c.station/25)*25;
  if(c.originGrid==null&&grid<route.length&&Math.abs(c.station-grid)<1e-6&&
      !doc.controls.some(p=>p!==c&&p.mode==='spline'&&p.layer===c.layer&&p.route===c.route&&p.side===c.side&&p.originGrid===grid))
    c.originGrid=grid;
  c.station=clamp(requested,lo,hi);splineCache.clear();
}
function tangentGeometry(){
  if(!showTangents||!selection||!selectedId)return null;
  const c=currentControl(),run=selection.run;
  if(!c||!fieldList(c,run).includes('tangent'))return null;
  const pts=pointsFor(run),a=pts[0][0],b=pts.at(-1)[0],n=data.routes[run.route].length;
  let s=c.station;
  if(run.route==='main'&&s<a&&s+n<=b+1e-6)s+=n;
  const loop=run.route==='main'&&b-a>=n-1e-6;
  const basis=c.mode==='spline'?splineHandleBasis(c,run,s,a,b,loop):null;
  const center=screen(mapPoint(run,basePoint(run,s))),handles=[];
  for(const sign of [-1,1]){
    const h=handleLength(c,sign<0?'inHandle':'outHandle'),sh=s+sign*h;
    if(h<1e-5)continue;
    if(!loop&&(sh<a-1e-6||sh>b+1e-6))continue;
    const p=basis?screen([0,1].map(i=>basis.p[i]+sign*h*(basis.d[i]+basis.n[i]*(c.tangent||0)))):
      screen(handleWorld(c,run,sh,(c.lateral||0)+sign*h*(c.tangent||0)));
    handles.push({sign,h,p});
  }
  return {center,handles,station:s,run,loop,start:a,end:b,basis};
}
function drawTangents(){
  const g=tangentGeometry();if(!g)return;
  ctx.save();ctx.strokeStyle='#ffd578';ctx.fillStyle='#ffd578';ctx.lineWidth=1.8;
  for(const {p} of g.handles){ctx.beginPath();ctx.moveTo(...g.center);ctx.lineTo(...p);ctx.stroke();}
  for(const {p} of g.handles){ctx.beginPath();ctx.arc(...p,5,0,Math.PI*2);ctx.fill();ctx.strokeStyle='#17232d';ctx.stroke();}
  ctx.restore();
}
function tangentHit(p){
  const g=tangentGeometry();if(!g)return null;
  if(Math.hypot(g.center[0]-p[0],g.center[1]-p[1])<6)return null;
  const hit=g.handles.find(h=>Math.hypot(h.p[0]-p[0],h.p[1]-p[1])<7);
  return hit?{...g,...hit}:null;
}
function projectHandle(c,dragState,target){
  const {run,station,sign,loop,start,end}=dragState;
  const min=c.mode==='spline'?1e-5:c.radius*.001;
  const max=c.mode==='spline'?splineLimits(c)[sign<0?'inHandle':'outHandle']:c.radius*2/3;
  let lo=min,hi=max;
  if(!loop){if(sign<0)hi=Math.min(hi,station-start);else hi=Math.min(hi,end-station);}
  if(hi<lo)return null;
  const p=world(target);
  if(c.mode==='spline'&&dragState.basis){
    const {p:origin,n,d}=dragState.basis,det=d[0]*n[1]-d[1]*n[0];
    if(Math.abs(det)<1e-8)return null;
    const x=p[0]-origin[0],y=p[1]-origin[1];
    const h=clamp(sign*(x*n[1]-y*n[0])/det,lo,hi);
    const slope=(d[0]*y-d[1]*x)/(det*sign*h);
    return {h,offset:slope*sign*h};
  }
  function sample(h){
    const s=station+sign*h,base=handleWorld(c,run,s,c.lateral||0),unit=handleWorld(c,run,s,(c.lateral||0)+1);
    const nx=unit[0]-base[0],ny=unit[1]-base[1],den=nx*nx+ny*ny;
    const offset=den>1e-12?((p[0]-base[0])*nx+(p[1]-base[1])*ny)/den:0;
    const error=(p[0]-base[0]-offset*nx)**2+(p[1]-base[1]-offset*ny)**2;
    return {h,offset,error};
  }
  let best=sample(lo),step=(hi-lo)/24;
  for(let i=1;i<=24;i++){const q=sample(lo+i*step);if(q.error<best.error)best=q;}
  let a=Math.max(lo,best.h-step),b=Math.min(hi,best.h+step);
  for(let i=0;i<22;i++){const x=sample(a+(b-a)/3),y=sample(b-(b-a)/3);
    if(x.error<y.error)b=y.h;else a=x.h;
  }
  const q=sample((a+b)/2);return q.error<best.error?q:best;
}
const dirty = () => JSON.stringify(doc)!==saved;
function refreshStatus(extra='') {
  status((dirty()?'未保存の変更':'保存済み') + (extra?' · '+extra:''));
  $('undo').disabled=!undo.length; $('redo').disabled=!redo.length;
  $('save').disabled=!dirty(); $('generate').disabled=dirty()||generationActive;
  $('apply').disabled=dirty()||generationActive;
}
function remember(before=clone(doc)) { undo.push(before); if(undo.length>100)undo.shift(); redo=[]; }
function changed() { cache.clear(); pointCache.clear(); splineCache.clear(); profileIndex=null; refreshStatus(); draw(); drawSection(); }
function profileGroup(layer,r,side){
  if(!profileIndex){
    profileIndex=new Map();
    for(const c of doc.controls){
      const key=[c.layer,c.route,c.side].join('|');
      if(!profileIndex.has(key))profileIndex.set(key,{legacy:[],bends:[],spline:false});
      const g=profileIndex.get(key);
      if(c.mode==='spline')g.spline=true;else if(c.mode==='bend')g.bends.push(c);else g.legacy.push(c);
    }
  }
  return profileIndex.get([layer,r,side].join('|'))||{legacy:[],bends:[],spline:false};
}
function profile(layer, r, side, station) {
  const key=[layer,r,side,Math.round(station*1000)].join('|');
  if(cache.has(key))return cache.get(key);
  const out=[0,0,0,0,0], length=data.routes[r].length;
  const own=profileGroup(layer,r,side),wall=['sponge','fence','screen'].includes(layer)?profileGroup('wall',r,side):null;
  let linkedLateral=0;
  for(const c of [...own.legacy,...(wall?wall.legacy.filter(c=>c.follow):[])]) {
    let signed=station-c.station;if(data.routes[r].closed)signed=mod(signed+length/2,length)-length/2;
    const d=Math.abs(signed);
    if(d>=c.radius)continue;
    const [w,tw]=bezierBasis(signed,c);
    for(let i=0;i<5;i++)if(c.layer===layer||i<2)out[i]+=w*(c[keys[i]]||0);
    if(wall&&c.layer==='wall')linkedLateral+=w*c.lateral+tw*(c.tangent||0);
    out[0]+=tw*(c.tangent||0);out[1]+=tw*(c.elevationTangent||0);
  }
  for(const group of (['sponge','fence','screen'].includes(layer)?[layer,'wall']:[layer])){
    if(!profileGroup(group,r,side).spline)continue;
    const v=splineValue(splineNodes(group,r,side),station,data.routes[r]);
    if(group===layer)for(let i=0;i<5;i++)out[i]+=v[i];
    else {out[0]+=v[5];out[1]+=v[6];linkedLateral+=v[5];}
  }
  for(const c of [...own.bends,...(wall?wall.bends.filter(c=>c.follow):[])]){
    let d=station-c.station;if(data.routes[r].closed)d=mod(d+length/2,length)-length/2;
    const [w,k]=bendBasis(d,c.radius);out[0]+=w*c.lateral+k*(c.curvature||0);
    if(wall&&c.layer==='wall')linkedLateral+=w*c.lateral+k*(c.curvature||0);
  }
  const find=l=>CubicPaths.locate(data,doc.beziers,l,r,side,station);
  const road=(layer==='asphalt'||layer==='kerb')&&find('asphalt'),ownPath=find(layer),wallPath=wall&&find('wall');
  if(road){
    let v=CubicPaths.offset(data,road);
    if(r==='pit'||r==='mc'){
      const fade=endFade(station,length);
      if(r==='pit')v-=profile('wall','main',1,mainStation('pit',station))[0];
      v=fade>1e-6?v/fade:0;
    }
    out[0]=layer==='asphalt'?v:0;
  } else if(ownPath)out[0]=CubicPaths.offset(data,ownPath);
  else if(wallPath)out[0]+=(wallPath.path.follow?CubicPaths.offset(data,wallPath):0)-linkedLateral;
  cache.set(key,out); return out;
}
function bendBasis(distance,radius){
  const u=Math.abs(distance)/radius;if(u>=1)return [0,0];const q=1-u;
  return [q*q*q*(1+3*u+6*u*u),.5*distance*distance*q*q*q];
}
function bezierBasis(signed,c){
  const r=c.radius,d=Math.abs(signed);if(d>=r)return [0,0];
  const h=(signed>=0?c.outHandle:c.inHandle)??r/3,u=d/r;
  let t=u;
  if(Math.abs(h-r/3)>=1e-10){
    const a=h/r;let lo=0,hi=1;
    for(let i=0;i<24;i++){
      const q=1-t,x=3*q*q*t*a+2*q*t*t+t*t*t;
      if(Math.abs(x-u)<1e-12)break;
      if(x<u)lo=t;else hi=t;
      const derivative=3*q*q*a+6*q*t*(2/3-a)+t*t;
      const next=derivative>1e-12?t-(x-u)/derivative:-1;
      t=next>lo&&next<hi?next:(lo+hi)/2;
    }
  }
  const q=1-t,b1=3*q*q*t;
  return [q*q*q+b1,b1*h*(signed>=0?1:-1)];
}
function contribution(c,station){
  let signed=station-c.station;const route=data.routes[c.route];
  if(route.closed)signed=mod(signed+route.length/2,route.length)-route.length/2;
  const [w,g]=bezierBasis(signed,c),v=keys.map(k=>w*(c[k]||0));
  v[0]+=g*(c.tangent||0);v[1]+=g*(c.elevationTangent||0);return v;
}
const slopeKeys=['tangent','elevationTangent','heightTangent','widthTangent','soilTangent'];
function splineNodes(layer,r,side){
  const key=[layer,r,side].join('|');if(splineCache.has(key))return splineCache.get(key);
  const route=data.routes[r],end=route.closed?route.length:Math.max(0,route.length-1e-6),nodes=[];
  const empty=station=>({station,values:Array(7).fill(0),slopes:Array(7).fill(0),inHandle:null,outHandle:null,control:null});
  for(let s=0;s<end;s+=25)nodes.push(empty(s));
  if(!route.closed)nodes.push(empty(end));
  const removed=new Set(doc.controls.filter(c=>c.mode==='spline'&&c.layer===layer&&c.route===r&&c.side===side&&c.originGrid!=null).map(c=>c.originGrid));
  for(let i=nodes.length-1;i>=0;i--)if(removed.has(nodes[i].station))nodes.splice(i,1);
  for(const c of doc.controls.filter(c=>c.mode==='spline'&&c.layer===layer&&c.route===r&&c.side===side)){
    let s=c.station;if(!route.closed&&Math.abs(s-end)<1e-5)s=end;
    const near=Math.round(s/25)*25;if(Math.abs(s-near)<1e-5&&nodes.some(n=>n.station===near))s=near;
    const values=keys.map(k=>c[k]||0),slopes=slopeKeys.map(k=>c[k]||0);
    values.push(...(c.followValues|| (c.follow?values.slice(0,2):[0,0])));
    slopes.push(...(c.followSlopes|| (c.follow?slopes.slice(0,2):[0,0])));
    const node={station:s,values,slopes,inHandle:c.inHandle??null,outHandle:c.outHandle??null,control:c};
    const i=nodes.findIndex(n=>n.station===s);if(i>=0)nodes[i]=node;else nodes.push(node);
  }
  nodes.sort((a,b)=>a.station-b.station);
  for(let i=0;i<nodes.length;i++){
    const a=nodes[i],prev=i?nodes[i-1]:(route.closed?nodes.at(-1):null),next=nodes[i+1]||(route.closed?nodes[0]:null);
    a.inHandle??=prev?mod(a.station-prev.station,route.length)/3:0;
    a.outHandle??=next?mod(next.station-a.station,route.length)/3:0;
  }
  splineCache.set(key,nodes);return nodes;
}
function splineParameter(x,h0,h1,gap){
  const u=clamp(x/gap,0,1),a=h0/gap,b=1-h1/gap;
  if(Math.abs(a-1/3)<1e-12&&Math.abs(b-2/3)<1e-12)return u;
  let lo=0,hi=1,t=u;
  for(let i=0;i<32;i++){
    const q=1-t,v=3*q*q*t*a+3*q*t*t*b+t*t*t;if(Math.abs(v-u)<1e-12)break;
    if(v<u)lo=t;else hi=t;
    const d=3*q*q*a+6*q*t*(b-a)+3*t*t*(1-b),next=d>1e-12?t-(v-u)/d:-1;
    t=next>lo&&next<hi?next:(lo+hi)/2;
  }return t;
}
function splineSegment(nodes,s,route){
  const n=route.length;s=route.closed?mod(s,n):clamp(s,nodes[0].station,nodes.at(-1).station);
  let lo=0,hi=nodes.length;while(lo<hi){const m=(lo+hi)>>1;if(nodes[m].station<=s)lo=m+1;else hi=m;}
  const i=Math.max(0,lo-1),a=nodes[i],b=nodes[(i+1)%nodes.length];
  let x0=a.station,x1=b.station;if(x1<=x0){if(!route.closed)return {a,b,s,x0,x1,t:0};x1+=n;if(s<x0)s+=n;}
  return {a,b,s,x0,x1,t:splineParameter(s-x0,a.outHandle,b.inHandle,x1-x0)};
}
function splineValue(nodes,s,route){
  const {a,b,t}=splineSegment(nodes,s,route),q=1-t,b0=q*q*q,b1=3*q*q*t,b2=3*q*t*t,b3=t*t*t;
  return a.values.map((v,i)=>b0*v+b1*(v+a.outHandle*a.slopes[i])+b2*(b.values[i]-b.inHandle*b.slopes[i])+b3*b.values[i]);
}
function splineSplit(layer,r,side,s){
  const nodes=splineNodes(layer,r,side),route=data.routes[r],seg=splineSegment(nodes,s,route),{a,b,x0,x1,t}=seg;
  const copy=n=>({...n,values:n.values.slice(),slopes:n.slopes.slice()});
  if(Math.abs(seg.s-x0)<1e-5)return {node:copy(a),neighbors:[]};
  if(Math.abs(seg.s-x1)<1e-5)return {node:copy(b),neighbors:[]};
  const lerp=(p,q)=>p.map((v,i)=>v+(q[i]-v)*t);
  const p0=[x0,...a.values],p1=[x0+a.outHandle,...a.values.map((v,i)=>v+a.outHandle*a.slopes[i])];
  const p2=[x1-b.inHandle,...b.values.map((v,i)=>v-b.inHandle*b.slopes[i])],p3=[x1,...b.values];
  const q0=lerp(p0,p1),q1=lerp(p1,p2),q2=lerp(p2,p3),r0=lerp(q0,q1),r1=lerp(q1,q2),v=lerp(r0,r1);
  const prev=copy(a),next=copy(b);prev.outHandle=q0[0]-x0;next.inHandle=x1-q2[0];
  const node={station:route.closed?mod(v[0],route.length):v[0],values:v.slice(1),
    slopes:r1.slice(1).map((x,i)=>(x-r0[i+1])/(r1[0]-r0[0]||1)),
    inHandle:v[0]-r0[0],outHandle:r1[0]-v[0],control:null};
  return {node,neighbors:[prev,next]};
}
function nodeControl(node,layer,r,side,part,id){
  const c={id,mode:'spline',layer,route:r,side,part,station:node.station,radius:25,
    inHandle:node.inHandle,outHandle:node.outHandle,follow:true};
  keys.forEach((k,i)=>c[k]=node.values[i]);slopeKeys.forEach((k,i)=>c[k]=node.slopes[i]);
  c.followValues=node.values.slice(5,7);c.followSlopes=node.slopes.slice(5,7);
  c.follow=c.followValues.every((v,i)=>Math.abs(v-node.values[i])<1e-6)&&c.followSlopes.every((v,i)=>Math.abs(v-node.slopes[i])<1e-6);
  return c;
}
function splineGuide(c){
  const split=splineSplit(c.layer,c.route,c.side,c.station);
  return {...c,...nodeControl(split.node,c.layer,c.route,c.side,c.part,c.id),auto:true,run:c.run};
}
function insertSpline(c){
  const split=splineSplit(c.layer,c.route,c.side,c.station);
  if(split.node.control)return split.node.control;
  for(const n of split.neighbors){
    if(n.control){n.control.inHandle=n.inHandle;n.control.outHandle=n.outHandle;}
    else {const id=['spline',c.layer,c.route,c.side,n.station.toFixed(6)].join(':');
      doc.controls.push(nodeControl(n,c.layer,c.route,c.side,c.part,id));}
  }
  const savedControl=nodeControl(split.node,c.layer,c.route,c.side,c.part,c.id);
  doc.controls.push(savedControl);splineCache.clear();cache.clear();profileIndex=null;return savedControl;
}
function repairSplineHandles(layer,r,side){
  splineCache.clear();const nodes=splineNodes(layer,r,side),route=data.routes[r];
  for(let i=0;i<(route.closed?nodes.length:nodes.length-1);i++){
    const a=nodes[i],b=nodes[(i+1)%nodes.length],gap=route.closed?mod(b.station-a.station,route.length):b.station-a.station;
    if(a.outHandle+b.inHandle<=gap+1e-8)continue;
    if(a.control&&b.control){const f=gap/(a.outHandle+b.inHandle);a.control.outHandle=a.outHandle*f;b.control.inHandle=b.inHandle*f;}
    else if(a.control)a.control.outHandle=Math.max(0,gap-b.inHandle);
    else if(b.control)b.control.inHandle=Math.max(0,gap-a.outHandle);
  }
  splineCache.clear();
}
function syncFollow(c,force=false){
  if(c.mode!=='spline'||c.layer!=='wall')return;
  if(!c.follow&&!force)return;
  c.followValues=c.follow?[c.lateral||0,c.elevation||0]:[0,0];
  c.followSlopes=c.follow?[c.tangent||0,c.elevationTangent||0]:[0,0];
}
function convertLegacyGroup(c){
  const routeData=data.routes[c.route],length=routeData.length,closed=routeData.closed;
  const group=doc.controls.filter(p=>p.mode!=='bend'&&p.layer===c.layer&&p.route===c.route&&p.side===c.side);
  const old=group.filter(p=>p.mode!=='spline'),nodes=splineNodes(c.layer,c.route,c.side);
  const end=closed?length:Math.max(0,length-1e-6),stations=new Set([0,end]);
  for(let s=0;s<end;s+=25)stations.add(s);
  for(const n of nodes)stations.add(n.station);
  const bound=s=>closed?mod(s,length):clamp(s,0,end);
  for(const p of old)for(const s of [p.station-p.radius,p.station,p.station+p.radius])stations.add(bound(s));
  function sample(s){
    s=bound(s);const v=splineValue(nodes,s,routeData).slice();
    for(const p of old){const q=contribution(p,s);for(let i=0;i<5;i++)v[i]+=q[i];
      if(c.layer!=='wall'||p.follow){v[5]+=q[0];v[6]+=q[1];}}
    return v;
  }
  function slope(s){const a=closed?s-1e-4:Math.max(0,s-1e-4),b=closed?s+1e-4:Math.min(end,s+1e-4);
    const va=sample(a),vb=sample(b);return va.map((v,i)=>(vb[i]-v)/(b-a));}
  function at(s){return {station:s,values:sample(s),slopes:slope(s),inHandle:null,outHandle:null};}
  const result=[],base=[...stations].sort((a,b)=>a-b).filter((s,i,arr)=>!i||s-arr[i-1]>1e-5);
  function refine(a,b,depth){
    const gap=b.station-a.station;let error=0;
    for(const t of [.25,.5,.75]){
      const q=1-t,truth=sample(a.station+t*gap);
      for(let i=0;i<7;i++){
        const v=q*q*q*a.values[i]+3*q*q*t*(a.values[i]+gap*a.slopes[i]/3)+
          3*q*t*t*(b.values[i]-gap*b.slopes[i]/3)+t*t*t*b.values[i];
        error=Math.max(error,Math.abs(v-truth[i]));
      }
    }
    if(error>2e-4&&depth<12){const mid=at((a.station+b.station)/2);refine(a,mid,depth+1);refine(mid,b,depth+1);}
    else result.push(a);
    if(result.length+doc.controls.length-group.length>1990)throw Error('変換点が多すぎます。');
  }
  for(let i=0;i<base.length-1;i++)refine(at(base[i]),at(base[i+1]),0);
  if(!closed)result.push(at(end));
  const converted=result.map((n,i)=>{
    const prev=i?result[i-1]:(closed?result.at(-1):null),next=result[i+1]||(closed?result[0]:null);
    n.inHandle=prev?mod(n.station-prev.station,length)/3:0;
    n.outHandle=next?mod(next.station-n.station,length)/3:0;
    const matching=group.find(p=>Math.abs(p.station-n.station)<1e-5);
    const id=matching?.id||['converted',c.layer,c.route,c.side,n.station.toFixed(6)].join(':');
    return nodeControl(n,c.layer,c.route,c.side,matching?.part||c.part,id);
  });
  const limits=[5,2,3,4,1],slopeLimits=[3,1,100,100,100];
  if(converted.some(p=>keys.some((k,i)=>Math.abs(p[k])>limits[i]+1e-8)||slopeKeys.some((k,i)=>Math.abs(p[k])>slopeLimits[i]+1e-8)))
    throw Error('補正量または接線が変換可能な範囲を超えています。');
  return {group,converted};
}
function frame(r,s) {
  const routeData=data.routes[r], f=routeData.frames, n=f.length, length=routeData.length;
  let u=routeData.closed?mod(s,length)/length*n:clamp(s/length,0,1)*(n-1);
  const i=Math.floor(u), t=u-i, a=f[i%n], b=f[routeData.closed?(i+1)%n:Math.min(i+1,n-1)];
  return a.map((v,k)=>v+(b[k]-v)*t);
}
function normal(r,side,s) { const f=frame(r,s), d=r==='main'?side:1; return [f[2]*d,f[3]*d]; }
function mainStation(r,s) { return r==='pit'?mod(data.pitStart+s,data.routes.main.length):r==='mc'?data.mcStart+s:mod(s,data.routes.main.length); }
function pitActive(s) { s=mod(s,data.routes.main.length); return s>=data.pitStart||s<182; }
function endFade(s,length) { return smooth(Math.min(s,length-s)/5); }
function kerbFade(side,s) {
  s=mod(s,data.routes.main.length); let w=0;
  for(const r of data.runs)if(r.layer==='kerb'&&r.route==='main'&&r.side===side&&r.part==='inner') {
    const p=pointsFor(r),a=p[0][0],b=p.at(-1)[0];
    if(s>=a&&s<=b)w=Math.max(w,smooth(Math.min(s-a,b-s)/2));
  }
  return w;
}
function displacement(run,s,override=null) {
  const r=run.route, side=run.side, layer=run.layer, part=run.part;
  const get=(l,rt,sd,st)=>{
    const p=profile(l,rt,sd,st);
    if(override&&l===override.layer&&rt===override.route&&sd===override.side){const q=p.slice();q[0]=override.lateral;return q;}
    return p;
  };
  const p=get(layer,r,side,s), m=mainStation(r,s);
  if(r==='main') {
    const a=get('asphalt',r,side,s), k=get('kerb',r,side,s), w=get('wall',r,side,s);
    const kf=kerbFade(side,s);
    if(layer==='asphalt')return a[0]+k[0]*kf;
    if(layer==='kerb')return a[0]+(k[0]+(part==='outer'?k[3]:0))*kf;
    if(layer==='terrain') {
      if(part==='outer')return side>0&&pitActive(s)?0:w[0];
      return (p[0]+(part==='gravel-outer'?p[3]:0));
    }
    return p[0];
  }
  if(r==='pit')return (p[0]*endFade(s,data.routes.pit.length)+get('wall','main',1,m)[0]);
  if(r==='mc') {
    const a=get('asphalt',r,0,s), k=get('kerb',r,0,s), f=endFade(s,data.routes.mc.length);
    if(layer==='asphalt')return (a[0]+k[0]+(part==='outer'?a[3]-k[3]:0))*f;
    if(layer==='kerb')return (a[0]+k[0]+(part==='outer'?a[3]:0))*f;
    return (a[0]+k[0])*f;
  }
  return p[0];
}
function templateFor(run) {return data.templates[`${run.route}:${run.layer}:${run.side}:${run.part}`];}
function pointsFor(run) {
  const span=run.rangeKey&&doc.ranges?.[run.rangeKey];
  if(!span)return run.points;
  const key=run.rangeKey+'|'+run.part;
  if(pointCache.has(key))return pointCache.get(key);
  const template=templateFor(run);if(!template)return run.points;
  const guide={route:run.route,points:template}, pts=[];
  for(let s=span.start;s<span.end;s+=2)pts.push([s,...basePoint(guide,s).slice(1)]);
  pts.push([span.end,...basePoint(guide,span.end).slice(1)]);pointCache.set(key,pts);return pts;
}
function basePoint(run,s) {
  const pts=pointsFor(run); let t=s;
  if(run.route==='main') {const n=data.routes.main.length; t=mod(s,n); if(t<pts[0][0]&&t+n<=pts.at(-1)[0]+1e-6)t+=n;}
  t=clamp(t,pts[0][0],pts.at(-1)[0]);
  let lo=0,hi=pts.length-1;
  while(hi-lo>1){const m=(lo+hi)>>1;if(pts[m][0]<=t)lo=m;else hi=m;}
  const a=pts[lo],b=pts[hi],u=(t-a[0])/(b[0]-a[0]||1);
  return [t,a[1]+(b[1]-a[1])*u,a[2]+(b[2]-a[2])*u,a[3]+(b[3]-a[3])*u];
}
function mapPoint(run,point,edited=true,override=null) {
  const [s,x,y]=point, d=edited?displacement(run,s,override):0, n=normal(run.route,run.side,s);
  return [x+n[0]*d,y+n[1]*d];
}
const screen = p => [view.x+p[0]*view.z,view.y+p[1]*view.z];
const world = p => [(p[0]-view.x)/view.z,(p[1]-view.y)/view.z];
function resizeCanvas(el,context) {
  const rect=el.getBoundingClientRect(), dpr=window.devicePixelRatio||1;
  const w=Math.max(1,rect.width),h=Math.max(1,rect.height);
  if(el.width!==Math.round(w*dpr)||el.height!==Math.round(h*dpr)) {
    el.width=Math.round(w*dpr);el.height=Math.round(h*dpr);
  }
  context.setTransform(dpr,0,0,dpr,0,0); return {w,h};
}
function fit() {
  if(!data)return;
  size=resizeCanvas(canvas,ctx);
  // Include the outer facilities and current edits in the fitted bounds.
  let x0=Infinity,x1=-Infinity,y0=Infinity,y1=-Infinity;
  for(const run of data.runs)for(const pt of pointsFor(run)) {
    const [x,y]=mapPoint(run,pt);x0=Math.min(x0,x);x1=Math.max(x1,x);y0=Math.min(y0,y);y1=Math.max(y1,y);
  }
  const z=Math.min(Math.max(1,size.w-48)/(x1-x0),Math.max(1,size.h-76)/(y1-y0));
  view={z,x:(size.w-(x1+x0)*z)/2,y:(size.h-(y1+y0)*z)/2}; draw();
}
function drawPath(run,edited,dim=false) {
  const curve=edited&&(doc.beziers||[]).find(p=>data.runs[p.run]===run);
  if(curve&&pointsFor(run)===run.points){
    const a=curve.anchors;ctx.beginPath();ctx.moveTo(...screen(a[0].p));
    for(let i=1;i<a.length;i++)ctx.bezierCurveTo(...screen(a[i-1].out),...screen(a[i].in),...screen(a[i].p));
    ctx.strokeStyle=layers[run.layer][1];ctx.globalAlpha=run.layer===active?1:.66;
    ctx.lineWidth=run.layer===active?2.6:1.4;ctx.stroke();ctx.globalAlpha=1;return;
  }
  ctx.beginPath();const pts=edited?renderPoints(run):pointsFor(run);
  for(let i=0;i<pts.length;i++) {
    const p=screen(mapPoint(run,pts[i],edited));
    if(i===0)ctx.moveTo(...p);else ctx.lineTo(...p);
  }
  ctx.strokeStyle=edited?layers[run.layer][1]:'#ffffff';
  ctx.globalAlpha=dim ? .35 : (run.layer===active?1:.66);
  ctx.lineWidth=edited?(run.layer===active?2.6:1.4):1;
  ctx.setLineDash(edited?[]:[4,4]);ctx.stroke();ctx.setLineDash([]);ctx.globalAlpha=1;
}
function runFor(c) {
  const n=data.routes[c.route].length;
  const candidates=data.runs.filter(r=>r.layer===c.layer&&r.route===c.route&&r.side===c.side);
  const contains=r=>{const p=pointsFor(r);return [c.station,c.station+n,c.station-n].some(s=>s>=p[0][0]-1e-4&&s<=p.at(-1)[0]+1e-4);};
  return candidates.find(r=>r.part===c.part&&contains(r))||candidates.find(contains)||null;
}
function handlePoint(c) {
  const run=runFor(c); if(!run)return null;
  return screen(mapPoint(run,basePoint(run,c.station)));
}
function curvePath(){return (doc?.beziers||[]).find(p=>p.run===selectedCurveRun)||null;}
function curveClosed(path){
  const r=data.runs[path.run],p=r.points;
  return r.route==='main'&&Math.abs(p.at(-1)[0]-p[0][0]-data.routes.main.length)<1e-5;
}
function curveReference(run,station){
  let layer=run.layer,part=run.part;
  if(run.route==='main'&&(layer==='asphalt'||layer==='kerb')){layer='asphalt';part='edge';}
  else if(run.route==='mc'&&(layer==='asphalt'||layer==='kerb')){layer='asphalt';part='inner';}
  else if(layer==='terrain'){
    if(part==='outer'){layer='wall';part='rail';}
    else if(run.route==='main'&&part.startsWith('gravel-'))part='gravel-inner';
    else return null;
  }
  const len=data.routes[run.route].length;
  return data.runs.findIndex(r=>{
    if(r.layer!==layer||r.route!==run.route||r.side!==run.side||r.part!==part)return false;
    const lo=r.points[0][0],hi=r.points.at(-1)[0],s=run.route==='main'?mod(station-lo,len)+lo:station;
    return s>=lo-1e-5&&s<=hi+1e-5;
  });
}
function selectCurve(index,station){
  if(index==null||index<0){selectedCurveRun=null;selectedCurveAnchor=0;selection=null;}
  else {
    selectedCurveRun=index;const run=data.runs[index],path=curvePath();
    if(path){const lo=path.anchors[0].s;if(run.route==='main')station=lo+mod(station-lo,data.routes.main.length);
      let best=Infinity;selectedCurveAnchor=0;
      for(let i=0;i<path.anchors.length;i++){const d=Math.abs(path.anchors[i].s-station);
        if(d<best){best=d;selectedCurveAnchor=i;}}
      if(curveClosed(path)&&selectedCurveAnchor===path.anchors.length-1)selectedCurveAnchor=0;
    }else selectedCurveAnchor=0;
    selection={run,station};
  }
  selectedId=null;virtualSelected=null;refreshFields();draw();drawSection();
}
function syncCurveEnds(path){
  if(!curveClosed(path))return;
  const a=path.anchors[0],b=path.anchors.at(-1);
  b.p=a.p.slice();b.in=a.in.slice();b.out=a.out.slice();
}
function curveValidNear(path,i){
  const run=data.runs[path.run],as=path.anchors,last=as.length-1;
  const segments=new Set([i-1,i]);if(curveClosed(path)&&i===0)segments.add(last-1);
  for(const k of segments)if(k>=0&&k<last&&!CubicPaths.monotone(data,run,as[k],as[k+1]))return false;
  return true;
}
function curveHandle(path,i,which,p,linked){
  const as=path.anchors,closed=curveClosed(path),last=as.length-1;
  if(closed&&i===last)i=0;
  const prev=i>0?i-1:closed?last-1:-1,next=i<last?i+1:-1,a=as[i];
  const before=i>0?as[i]:as[last];
  if(which==='in'){
    if(prev<0)return;
    before.in=CubicPaths.limit(as[prev],before,'in',p);a.in=before.in.slice();
  }else{
    if(next<0)return;
    a.out=CubicPaths.limit(a,as[next],'out',p);
  }
  if(linked){
    const current=which==='in'?a.in:a.out,other=which==='in'?a.out:a.in;
    const d=CubicPaths.sub(a.p,current),n=Math.hypot(...d),length=CubicPaths.distance(a.p,other);
    if(n>1e-8&&length>1e-8){
      const target=CubicPaths.add(a.p,CubicPaths.mul(d,length/n));
      if(which==='in'&&next>=0)a.out=CubicPaths.limit(a,as[next],'out',target);
      if(which==='out'&&prev>=0){a.in=CubicPaths.limit(as[prev],a,'in',target);}
    }
  }
  syncCurveEnds(path);
}
function moveCurveAnchor(path,i,target,stationOverride=null){
  const as=path.anchors,run=data.runs[path.run],closed=curveClosed(path),last=as.length-1;
  if(closed&&i===last)i=0;
  const a=as[i],lo=i?as[i-1].s+.01:as[0].s,hi=i<last?as[i+1].s-.01:as[last].s;
  let x;
  if(i===0||i===last){
    if(run.route==='pit'||run.route==='mc')return;
    x=CubicPaths.project(data,run,target,a.s,a.s);
  }else if(stationOverride!=null){
    const s=clamp(stationOverride,lo,hi),old=CubicPaths.sub(a.p,CubicPaths.base(run,a.s));
    const n=CubicPaths.normal(data,run,a.s),d=CubicPaths.dot(old,n)/CubicPaths.dot(n,n);
    x={s,p:CubicPaths.offsetPoint(data,run,s,d)};
  }else x=CubicPaths.project(data,run,target,lo,hi);
  const d=CubicPaths.sub(x.p,a.p);a.s=x.s;a.p=x.p;a.in=CubicPaths.add(a.in,d);a.out=CubicPaths.add(a.out,d);
  syncCurveEnds(path);
  if(i>0)CubicPaths.repair(as[i-1],a);
  if(i<last)CubicPaths.repair(a,as[i+1]);
  if(closed&&i===0){CubicPaths.repair(as[last-1],as[last]);a.in=as[last].in.slice();a.out=as[0].out.slice();syncCurveEnds(path);}
  if(closed&&i===1){as[last].in=as[0].in.slice();}
}
function drawCurveControls(){
  if(!bezierMode)return;
  const path=curvePath();
  if(!path){
    if(selectedCurveRun!=null&&selection){
      const run=data.runs[selectedCurveRun],p=screen(mapPoint(run,basePoint(run,selection.station)));
      ctx.beginPath();ctx.arc(...p,7,0,Math.PI*2);ctx.strokeStyle='#fff';ctx.lineWidth=2.5;ctx.stroke();
    }
    return;
  }
  const as=path.anchors,closed=curveClosed(path),last=as.length-1,i=selectedCurveAnchor;
  const visiblePoint=p=>{const q=screen(p);return q[0]>=-10&&q[0]<=size.w+10&&q[1]>=-10&&q[1]<=size.h+10;};
  let previous=null;
  for(let j=0;j<as.length;j++){
    if(closed&&j===last)continue;if(!visiblePoint(as[j].p))continue;
    const p=screen(as[j].p);if(j!==i&&previous&&Math.hypot(p[0]-previous[0],p[1]-previous[1])<14)continue;
    previous=p;ctx.beginPath();ctx.arc(...p,j===i?6:3.5,0,Math.PI*2);
    ctx.fillStyle=j===i?'#fff':'#273641';ctx.fill();ctx.strokeStyle='#ffe29a';ctx.lineWidth=1.8;ctx.stroke();
  }
  const a=as[i];if(!a)return;
  const handles=[];if(i>0||closed)handles.push(a.in);if(i<last)handles.push(a.out);
  const center=screen(a.p);ctx.strokeStyle='#ffd578';ctx.fillStyle='#ffd578';ctx.lineWidth=1.6;
  for(const h of handles){const p=screen(h);ctx.beginPath();ctx.moveTo(...center);ctx.lineTo(...p);ctx.stroke();
    ctx.beginPath();ctx.arc(...p,5,0,Math.PI*2);ctx.fill();}
}
function curveHit(p){
  const path=curvePath();if(!path)return null;
  const as=path.anchors,closed=curveClosed(path),last=as.length-1,i=selectedCurveAnchor,a=as[i];
  if(a&&CubicPaths.distance(screen(a.p),p)<6)return {kind:'anchor',i};
  if(a)for(const which of ['in','out']){
    if((which==='in'&&i===0&&!closed)||(which==='out'&&i===last))continue;
    const q=screen(a[which]);if(Math.hypot(q[0]-p[0],q[1]-p[1])<8)return {kind:'handle',i,which};
  }
  let hit=null,best=9;
  for(let j=0;j<as.length;j++){if(closed&&j===last)continue;
    const q=screen(as[j].p),d=Math.hypot(q[0]-p[0],q[1]-p[1]);if(d<best){best=d;hit={kind:'anchor',i:j};}}
  return hit;
}
function bendsForLayer(){
  return (doc?.controls||[]).filter(c=>c.mode==='bend'&&c.layer===active&&(route==='all'||c.route===route));
}
function currentBend(){return bendsForLayer().find(c=>c.id===selectedBendId)||null;}
function lateralVector(run,s){
  const pt=basePoint(run,s),base=mapPoint(run,pt),value=profile(run.layer,run.route,run.side,pt[0])[0];
  const shifted=mapPoint(run,pt,true,{layer:run.layer,route:run.route,side:run.side,lateral:value+1});
  return [shifted[0]-base[0],shifted[1]-base[1]];
}
function bendGrip(c){
  const run=runFor(c);if(!run)return null;
  const pts=pointsFor(run),lo=pts[0][0],hi=pts.at(-1)[0],len=data.routes[c.route].length;
  const s=[c.station,c.station+len,c.station-len].find(v=>v>=lo-1e-6&&v<=hi+1e-6);
  if(s===undefined)return null;
  const options=[-1,1].map(sign=>{
    const at=clamp(s+sign*.4*c.radius,lo,hi),coefficient=bendBasis(at-s,c.radius)[1];
    return {at,coefficient};
  }).sort((a,b)=>b.coefficient-a.coefficient);
  const g=options[0];if(g.coefficient<1e-5)return null;
  const point=screen(mapPoint(run,basePoint(run,g.at))),center=screen(mapPoint(run,basePoint(run,s)));
  const n=lateralVector(run,g.at);if(Math.hypot(...n)<1e-5)return null;
  return {...g,point,center,run,normal:n};
}
function drawBends(){
  if(!bendMode)return;
  for(const c of bendsForLayer()){
    const p=handlePoint(c);if(!p)continue;
    ctx.beginPath();ctx.arc(...p,c.id===selectedBendId?6:4.5,0,Math.PI*2);
    ctx.fillStyle=c.id===selectedBendId?'#fff':'#bd8bff';ctx.fill();ctx.strokeStyle='#683bb0';ctx.lineWidth=2;ctx.stroke();
  }
  const c=currentBend(),g=c&&bendGrip(c);if(!g)return;
  ctx.save();ctx.strokeStyle='#ca9bff';ctx.lineWidth=1.5;ctx.setLineDash([3,3]);
  ctx.beginPath();ctx.moveTo(...g.center);ctx.lineTo(...g.point);ctx.stroke();ctx.setLineDash([]);
  const [x,y]=g.point;ctx.beginPath();ctx.moveTo(x,y-7);ctx.lineTo(x+7,y);ctx.lineTo(x,y+7);ctx.lineTo(x-7,y);ctx.closePath();
  ctx.fillStyle='#ca9bff';ctx.fill();ctx.strokeStyle='#543087';ctx.stroke();ctx.restore();
}
function renderPoints(run){
  const pts=pointsFor(run);
  const cubic=(doc.beziers||[]).some(p=>{const r=data.runs[p.run];return r.route===run.route&&r.side===run.side;});
  if(!cubic&&!doc.controls.some(c=>c.mode==='bend'&&c.route===run.route&&c.side===run.side))return pts;
  const out=[pts[0]],len=data.routes[run.route].length,closed=data.routes[run.route].closed;
  const bends=doc.controls.filter(c=>c.mode==='bend'&&c.route===run.route&&c.side===run.side);
  for(let i=1;i<pts.length;i++){
    const a=pts[i-1][0],b=pts[i][0],mid=(a+b)/2;
    const near=bends.some(c=>{let d=mid-c.station;if(closed)d=mod(d+len/2,len)-len/2;return Math.abs(d)<c.radius+(b-a)/2;});
    const count=cubic?Math.ceil(b-a):near?Math.ceil((b-a)/.5):1;
    for(let j=1;j<count;j++)out.push(basePoint(run,a+(b-a)*j/count));
    out.push(pts[i]);
  }
  return out;
}
function draw() {
  if(!data||!doc)return;
  cache.clear(); size=resizeCanvas(canvas,ctx);
  ctx.clearRect(0,0,size.w,size.h);ctx.fillStyle='#18252a';ctx.fillRect(0,0,size.w,size.h);
  if(showPhoto&&image)ctx.drawImage(image,view.x,view.y,5000*view.z,5000*view.z);
  if(showOriginal)for(const r of data.runs)if(visible.has(r.layer))drawPath(r,false,true);
  for(const r of data.runs)if(visible.has(r.layer))drawPath(r,true);
  for(const c of (bendMode||bezierMode?[]:guideHandles()))if(!coveredGuide(c)){
    const p=guidePoint(c),selected=c.id===selectedId;
    ctx.beginPath();ctx.arc(...p,selected?6:4,0,Math.PI*2);
    ctx.fillStyle=selected?'#fff':'#17232a';ctx.fill();ctx.strokeStyle=selected?'#fff':layers[c.layer][1];
    ctx.lineWidth=selected?2.5:1.7;ctx.stroke();
  }
  for(const c of doc.controls)if(c.mode!=='bend'&&!bendMode&&!bezierMode&&c.layer===active&&(route==='all'||c.route===route)) {
    const p=handlePoint(c);if(!p)continue;
    ctx.beginPath();ctx.arc(...p,c.id===selectedId?6:4.5,0,Math.PI*2);
    ctx.fillStyle=c.id===selectedId?'#fff':'#18252a';ctx.fill();ctx.strokeStyle=layers[c.layer][1];ctx.lineWidth=2;ctx.stroke();
  }
  if(!bendMode&&!bezierMode&&selection?.run.rangeKey) {
    const run=selection.run,pts=pointsFor(run);
    for(const pt of [pts[0],pts.at(-1)]) {const p=screen(mapPoint(run,pt));
      ctx.fillStyle='#fff';ctx.fillRect(p[0]-4,p[1]-4,8,8);ctx.strokeStyle='#17232a';ctx.strokeRect(p[0]-4,p[1]-4,8,8);}
  }
  if(!bendMode&&!bezierMode&&selection&&!selectedId) {
    const p=screen(mapPoint(selection.run,basePoint(selection.run,selection.station)));
    ctx.beginPath();ctx.arc(...p,6,0,Math.PI*2);ctx.strokeStyle='#fff';ctx.lineWidth=2;ctx.stroke();
  }
  if(!bendMode&&!bezierMode)drawTangents();drawBends();drawCurveControls();
}
function nearest(p,forBend=false) {
  let best=null;
  for(const run of data.runs) {
    if(run.layer!==active||(route!=='all'&&run.route!==route))continue;
    if(forBend&&!fieldList(null,run).includes('lateral'))continue;
    const pts=renderPoints(run);let prev=screen(mapPoint(run,pts[0]));
    for(let i=1;i<pts.length;i++) {
      const next=screen(mapPoint(run,pts[i]));
      const dx=next[0]-prev[0],dy=next[1]-prev[1];
      const t=clamp(((p[0]-prev[0])*dx+(p[1]-prev[1])*dy)/(dx*dx+dy*dy||1),0,1);
      const d=Math.hypot(p[0]-prev[0]-t*dx,p[1]-prev[1]-t*dy);
      if(!best||d<best.d)best={run,station:pts[i-1][0]+t*(pts[i][0]-pts[i-1][0]),d};
      prev=next;
    }
  }
  return best&&best.d<18?best:null;
}
function nearestHandle(p) {
  let best=null;
  for(const c of doc.controls)if(c.mode!=='bend'&&c.layer===active&&(route==='all'||c.route===route)) {
    const q=handlePoint(c);if(!q)continue;const d=Math.hypot(q[0]-p[0],q[1]-p[1]);
    if(d<12&&(!best||d<best.d))best={c,d};
  }
  for(const c of guideHandles())if(!coveredGuide(c)){
    const q=guidePoint(c),d=Math.hypot(q[0]-p[0],q[1]-p[1]);
    if(d<10&&(!best||d<best.d))best={c,d};
  }
  return best?.c||null;
}
function chooseControl(c) {
  if(c.auto)c=splineGuide(c);
  selectedId=c.id;virtualSelected=c.auto?c:null;const run=c.auto?c.run:runFor(c); selection=run?{run,station:c.station}:null;
  refreshFields();draw();drawSection();
}
function makeControl() {
  if(selectedId){
    const c=currentControl();if(!c)return null;
    if(c.auto&&c.mode==='spline'){const result=insertSpline(c);selectedId=result.id;virtualSelected=null;return result;}
    if(c.auto){const {auto,run,...savedControl}=c;doc.controls.push(savedControl);virtualSelected=null;return savedControl;}
    return c;
  }
  if(!selection)return null;
  const run=selection.run, n=data.routes[run.route].length;
  let s=data.routes[run.route].closed?mod(selection.station,n):clamp(selection.station,0,n-1e-6);
  s=Math.min(Math.round(s*10)/10,n-1e-6);
  const c={id:(globalThis.crypto?.randomUUID?.()||Date.now()+'-'+Math.random()),layer:run.layer,
    route:run.route,side:run.side,part:run.part,station:s,radius:15,inHandle:5,outHandle:5,follow:true,
    lateral:0,elevation:0,height:0,width:0,soil:0,tangent:0,elevationTangent:0};
  const prepared=splineGuide({...c,auto:true,run});
  const result=insertSpline(prepared);selectedId=result.id;selection.station=s;return result;
}
function routeOptions() {
  const options=['all',...Object.keys(data.routes).filter(r=>allowed[r].includes(active))];
  if(!options.includes(route))route='all';
  $('route').replaceChildren(...options.map(r=>new Option(r==='all'?'すべて':routeNames[r],r)));
  $('route').value=route;
}
function fieldList(c,run) {
  const r=c?.route||run?.route, p=c?.part||run?.part, l=c?.layer||active;
  let fields;
  if(l==='asphalt')fields=r==='mc'?['lateral','elevation','width']:['lateral','elevation'];
  else if(l==='kerb')fields=['lateral','height','width'];
  else if(l==='terrain')fields=r==='main'&&p?.startsWith('gravel')?['lateral','elevation','width','soil']:['elevation','soil'];
  else fields=['lateral','elevation','height'];
  if(!bezierMode&&!bendMode&&data&&run){
    const index=curveReference(run,c?.station??selection?.station??0);
    if(index!=null&&index>=0&&(doc.beziers||[]).some(p=>p.run===index))fields=fields.filter(k=>k!=='lateral');
  }
  if(fields.includes('lateral'))fields.push('tangent','inHandle','outHandle');
  if(fields.includes('elevation'))fields.push('elevationTangent');
  return fields;
}
function refreshFields() {
  $('control-panel').hidden=bendMode||bezierMode;$('bend-panel').hidden=!bendMode||bezierMode;
  $('bezier-panel').hidden=!bezierMode;
  $('map-hint').textContent=bezierMode?'線を選択して三次ベジェに変換。白い点と黄色いハンドルをドラッグ。ダブルクリックで分割。':
    bendMode?'線をドラッグして局所的に変形。紫の丸で選択、ひし形で曲率を調整。ホイールで拡大。':
    '制御点を選択して黄色のハンドルをドラッグ。曲線を直接調整すると局所的な曲がりを編集できます。';
  const path=curvePath(),ref=selectedCurveRun!=null?data?.runs[selectedCurveRun]:null;
  $('bezier-convert').disabled=!ref||!!path;$('bezier-fields').hidden=!path;
  $('bezier-info').textContent=ref?`${layers[ref.layer][0]} · ${routeNames[ref.route]} · ${ref.part}`:'地図上の線を選択してください。';
  if(path){
    const i=selectedCurveAnchor,a=path.anchors[i],last=path.anchors.length-1;
    if(a){$('bezier-station').value=Number(a.s.toFixed(2));$('bezier-station').disabled=i===0||i===last;
      $('bezier-delete').disabled=i===0||i===last;}
    $('bezier-follow-row').hidden=ref?.layer!=='wall'||ref?.route!=='main';$('bezier-follow').checked=path.follow;
  }
  const bend=currentBend(),bends=bendsForLayer();
  $('bend-select').replaceChildren(new Option('線をドラッグして追加',''),...bends.map(c=>new Option(
    `${routeNames[c.route]} ${c.side===-1?'左':c.side===1?'右':''} ${c.station.toFixed(1)} m`,c.id)));
  $('bend-select').value=bend?.id||'';$('bend-fields').hidden=!bend;
  if(bend){$('bend-radius').value=bend.radius;$('bend-offset').value=Number((bend.lateral*100).toFixed(2));
    $('bend-curvature').value=Number(((bend.curvature||0)*100).toFixed(3));$('bend-follow').checked=bend.follow;}
  $('bend-follow-row').hidden=!bend||bend.layer!=='wall'||bend.route!=='main';
  const c=currentControl(), run=selection?.run;
  $('focus-control').disabled=!selection;
  const list=doc.controls.filter(c=>c.mode!=='bend'&&c.layer===active&&(route==='all'||c.route===route));
  if(c?.auto)list.push(c);
  $('control').replaceChildren(new Option('地図から選択',''),...list.map(c=>new Option(
    `${routeNames[c.route]} ${c.side===-1?'左':c.side===1?'右':''} ${c.station.toFixed(1)} m`,c.id)));
  $('control').value=c?.id||'';
  $('fields').hidden=!c;$('empty').hidden=!!c;$('add').disabled=!selection||!!c;$('remove').disabled=!c||!!c.auto;
  $('convert-legacy').hidden=!c||c.auto||c.mode==='spline';
  $('follow-row').hidden=!c||c.layer!=='wall'||c.route!=='main';
  const key=run?.rangeKey, meta=key&&data.rangeCatalog[key], span=key&&(doc.ranges?.[key]||meta);
  $('range-fields').hidden=!meta;
  if(meta){$('range-start').value=span.start;$('range-end').value=span.end;
    $('range-reset').disabled=!doc.ranges?.[key];}
  if(c) {
    $('station').value=Number(c.station.toFixed(2));$('radius').value=c.radius;
    $('station').readOnly=false;$('radius-row').hidden=c.mode==='spline';
    $('station').max=data.routes[c.route].length-1e-6;
    for(const k of editableKeys)$(k).value=Number(((c[k]||0)*100).toFixed(2));
    for(const k of ['inHandle','outHandle']){
      const limits=c.mode==='spline'?splineLimits(c):null;
      $(k).value=Number(handleLength(c,k).toFixed(3));
      $(k).min=limits?0:c.radius*.001;$(k).max=limits?limits[k]:c.radius*2/3;
    }
    $('follow').checked=c.follow;
  }
  const fields=fieldList(c,run);
  document.querySelectorAll('[data-field]').forEach(el=>el.hidden=!fields.includes(el.dataset.field));
  $('help').textContent=c?.mode==='spline'?'黄色のハンドルは接線方向と左右の長さを調整します。隣の制御点までの範囲で伸縮できます。':
    active==='terrain'?'芝・土の外縁は壁に連動します。土の境界はグラベル線を選択して移動します。':
    active==='wall'?'壁を動かす際は、付属設備の追従を切り替えられます。':
    '影響範囲の端で補正量と傾きがゼロになります。高さは横断面で確認できます。';
}
function chooseLayer(l) {
  active=l;visible.add(l);$('layer').value=l;selection=null;selectedId=null;virtualSelected=null;selectedBendId=null;
  selectedCurveRun=null;selectedCurveAnchor=0;routeOptions();renderLayers();refreshFields();draw();drawSection();
}
function renderLayers() {
  for(const l of Object.keys(layers))$('show-'+l).checked=visible.has(l);
}
function selectAt(p) {
  const c=nearestHandle(p);if(c){chooseControl(c);return c;}
  const hit=nearest(p);selection=hit;selectedId=null;virtualSelected=null;refreshFields();draw();drawSection();return null;
}
function zoom(f,p=[size.w/2,size.h/2]) {
  const w=world(p),z=clamp(view.z*f,.04,8);view={z,x:p[0]-w[0]*z,y:p[1]-w[1]*z};draw();
}
function focusControl(){
  if(!selection)return;
  const path=bezierMode&&curvePath(),anchor=path?.anchors[selectedCurveAnchor];
  if(anchor){
    const d=Math.max(1,CubicPaths.distance(anchor.p,anchor.in),CubicPaths.distance(anchor.p,anchor.out));
    const z=clamp(Math.min(120,Math.max(45,Math.min(size.w,size.h)*.25))/d,.04,8);
    view={z,x:size.w/2-anchor.p[0]*z,y:size.h/2-anchor.p[1]*z};draw();return;
  }
  const run=selection.run,s=selection.station,pt=basePoint(run,s),p=mapPoint(run,pt);
  const grip=bendMode&&currentBend()?bendGrip(currentBend()):null;
  if(grip){
    const distance=Math.hypot(grip.point[0]-grip.center[0],grip.point[1]-grip.center[1]);
    const z=clamp(view.z*Math.min(160,Math.max(60,Math.min(size.w,size.h)*.35))/Math.max(distance,1),.04,8);
    view={z,x:size.w/2-p[0]*z,y:size.h/2-p[1]*z};draw();return;
  }
  const n=normal(run.route,run.side,s),c=currentControl();
  const h=Math.max(.5,c?Math.min(handleLength(c,'inHandle'),handleLength(c,'outHandle')):5);
  const z=clamp(Math.max(view.z,36/(h*Math.hypot(...n))),.04,8);
  view={z,x:size.w/2-p[0]*z,y:size.h/2-p[1]*z};draw();
}
function local(e,el=canvas) {const r=el.getBoundingClientRect();return [e.clientX-r.left,e.clientY-r.top];}
function rangeError() {
  const groups=new Map();
  for(const [key,meta] of Object.entries(data.rangeCatalog)) {
    const v=doc.ranges?.[key]||meta,n=data.routes[meta.route].length,a=v.start,b=v.end;
    const wrap=meta.route==='main'&&meta.layer==='fence'&&meta.end>n;
    if(a<0||a>=n||b<=a||b>(wrap?2*n:n)||b-a>n)return '経路の範囲内で指定してください';
    const group=[meta.layer,meta.route,meta.side].join('|');
    if(!groups.has(group))groups.set(group,[]);
    groups.get(group).push([a,Math.min(b,n)]);if(b>n)groups.get(group).push([0,b-n]);
  }
  for(const spans of groups.values()) {spans.sort((a,b)=>a[0]-b[0]);
    if(spans.some((v,i)=>i&&spans[i-1][1]>v[0]))return '同じ対象の設置区間が重なっています';}
  const walls=groups.get('wall|main|-1')||[];
  for(const [a,b] of groups.get('screen|main|-1')||[])for(let s=a;s<b;s++)
    if(!walls.some(([x,y])=>s>=x&&s<y))return '遮音板の下に壁が必要です';
  return '';
}
function setRange(key,a,b) {
  const meta=data.rangeCatalog[key];if(!meta)return false;
  const previous=doc.ranges[key];
  if(a===meta.start&&b===meta.end)delete doc.ranges[key];else doc.ranges[key]={start:a,end:b};
  const error=rangeError();
  if(error){if(previous)doc.ranges[key]=previous;else delete doc.ranges[key];status(error);return false;}
  pointCache.clear();cache.clear();return true;
}
function rangeHandle(p) {
  const run=selection?.run;if(!run?.rangeKey)return null;
  const pts=pointsFor(run);
  for(const [which,pt] of [['start',pts[0]],['end',pts.at(-1)]]) {
    const q=screen(mapPoint(run,pt));if(Math.hypot(q[0]-p[0],q[1]-p[1])<9)return which;
  }
  return null;
}
function guideStation(run,p,near) {
  const tpl=templateFor(run);if(!tpl)return near;
  let best=Infinity,station=near,prev=screen(mapPoint(run,tpl[0]));
  for(let i=1;i<tpl.length;i++) {
    const next=screen(mapPoint(run,tpl[i])),dx=next[0]-prev[0],dy=next[1]-prev[1];
    const t=clamp(((p[0]-prev[0])*dx+(p[1]-prev[1])*dy)/(dx*dx+dy*dy||1),0,1);
    const d=Math.hypot(p[0]-prev[0]-t*dx,p[1]-prev[1]-t*dy);
    if(d<best){best=d;station=tpl[i-1][0]+t*(tpl[i][0]-tpl[i-1][0]);}prev=next;
  }
  if(run.route==='main') {const n=data.routes.main.length;station+=Math.round((near-station)/n)*n;}
  return Math.round(station);
}
function selectBend(c){
  selectedBendId=c?.id||null;selectedId=null;virtualSelected=null;
  const run=c&&runFor(c);selection=run?{run,station:c.station}:null;
  refreshFields();draw();drawSection();
}
function bendPointerDown(p){
  const selected=currentBend(),grip=selected&&bendGrip(selected);
  if(grip&&Math.hypot(p[0]-grip.point[0],p[1]-grip.point[1])<9){
    drag={bend:true,curvature:true,start:p,before:clone(doc),initial:selected.curvature||0,
      normal:grip.normal,coefficient:grip.coefficient,moved:false};return;
  }
  let hit=null,d=10;
  for(const c of bendsForLayer()){
    const q=handlePoint(c);if(!q)continue;const dist=Math.hypot(q[0]-p[0],q[1]-p[1]);
    if(dist<d){hit=c;d=dist;}
  }
  const before=clone(doc);let created=false;
  if(!hit){
    const near=nearest(p,true);if(!near)return;
    if(doc.controls.length>=2000){status('調整点が上限に達しました');return;}
    const run=near.run,n=data.routes[run.route].length;
    const station=data.routes[run.route].closed?mod(near.station,n):clamp(near.station,0,n-1e-6);
    hit={id:globalThis.crypto?.randomUUID?.()||'bend-'+Date.now()+'-'+Math.random(),mode:'bend',
      layer:run.layer,route:run.route,side:run.side,part:run.part,station,radius:15,
      lateral:0,curvature:0,follow:true};
    doc.controls.push(hit);created=true;cache.clear();profileIndex=null;
  }
  selectBend(hit);
  const run=runFor(hit),n=run&&lateralVector(run,hit.station);
  if(!n||Math.hypot(...n)<1e-5){if(created){doc.controls.pop();cache.clear();profileIndex=null;selectBend(null);}return;}
  drag={bend:true,curvature:false,start:p,before,initial:hit.lateral,normal:n,moved:created};
  if(created)changed();
}
function curvePointerDown(p){
  const hit=curveHit(p),path=curvePath();
  if(hit&&path){
    selectedCurveAnchor=hit.i;const a=path.anchors[hit.i];
    selection={run:data.runs[path.run],station:a.s};refreshFields();draw();drawSection();
    drag={bezier:true,...hit,start:world(p),initial:(hit.kind==='handle'?a[hit.which]:a.p).slice(),
      linked:$('bezier-link').checked,before:clone(doc),moved:false};return;
  }
  const near=nearest(p,true);
  if(!near){selectCurve(null);return;}
  const index=curveReference(near.run,near.station);
  if(index==null||index<0){selectCurve(null);status('この線には編集できる基準区間がありません');return;}
  selectCurve(index,near.station);
}
function splitSelectedCurve(t=null,point=null){
  const path=curvePath();if(!path)return;
  if(path.anchors.length>=2000||doc.beziers.reduce((n,p)=>n+p.anchors.length,0)>=10000){
    status('制御点が上限に達しました');return;
  }
  const closest=point?CubicPaths.closest(path,point):null;
  const i=closest?closest.i:Math.min(selectedCurveAnchor,path.anchors.length-2),u=closest?closest.t:(t??.5);
  if(u<.001||u>.999)return;
  const before=clone(doc),idx=CubicPaths.split(data,path,i,u);
  if(idx<0){status('この位置では分割できません');return;}
  remember(before);selectedCurveAnchor=idx;selection={run:data.runs[path.run],station:path.anchors[idx].s};
  refreshFields();changed();
}
canvas.addEventListener('wheel',e=>{e.preventDefault();zoom(e.deltaY<0?1.22:1/1.22,local(e));},{passive:false});
canvas.addEventListener('contextmenu',e=>e.preventDefault());
canvas.addEventListener('pointerdown',e=>{
  if(!data)return;const p=local(e);canvas.setPointerCapture(e.pointerId);
  if(e.button===1||e.button===2){drag={pan:true,start:p,view:{...view}};return;}
  if(e.button!==0)return;
  if(bezierMode){curvePointerDown(p);return;}
  if(bendMode){bendPointerDown(p);return;}
  const th=tangentHit(p);
  if(th){drag={tangent:true,sign:th.sign,handle:th.p,run:th.run,station:th.station,
    loop:th.loop,basis:th.basis,startBound:th.start,end:th.end,start:p,before:clone(doc),moved:false};return;}
  const rh=rangeHandle(p);
  if(rh){const run=selection.run,meta=data.rangeCatalog[run.rangeKey],span=doc.ranges[run.rangeKey]||meta;
    drag={range:true,which:rh,run,span:{...span},before:clone(doc),start:p,moved:false};return;}
  const c=selectAt(p);
  if(selection)drag={pan:false,start:p,origin:world(p),before:clone(doc),initial:c?.lateral||0,
    normal:normal(selection.run.route,selection.run.side,selection.station),moved:false};
});
canvas.addEventListener('pointermove',e=>{
  if(!drag)return;const p=local(e);
  if(drag.pan){view.x=drag.view.x+p[0]-drag.start[0];view.y=drag.view.y+p[1]-drag.start[1];draw();return;}
  if(drag.bezier){
    const path=curvePath();if(!path)return;
    const delta=CubicPaths.sub(world(p),drag.start);
    if(Math.hypot(...delta)*view.z<3&&!drag.moved)return;
    const target=CubicPaths.add(drag.initial,delta);
    const before=clone(path.anchors);
    if(drag.kind==='handle')curveHandle(path,drag.i,drag.which,target,drag.linked&&!e.shiftKey);
    else moveCurveAnchor(path,drag.i,target);
    if(!curveValidNear(path,drag.i)){path.anchors=before;status('経路の断面を逆向きに横切る形状にはできません');return;}
    selection={run:data.runs[path.run],station:path.anchors[drag.i].s};
    drag.moved=true;refreshFields();changed();return;
  }
  if(drag.bend){
    const c=currentBend();if(!c)return;
    const dx=p[0]-drag.start[0],dy=p[1]-drag.start[1];
    if(Math.hypot(dx,dy)<3&&!drag.moved)return;
    const n=drag.normal,delta=(dx*n[0]+dy*n[1])/(view.z*(n[0]*n[0]+n[1]*n[1]));
    if(drag.curvature)c.curvature=Number(clamp(drag.initial+delta/drag.coefficient,-.25,.25).toFixed(6));
    else c.lateral=Number(clamp(drag.initial+delta,-5,5).toFixed(4));
    drag.moved=true;refreshFields();changed();return;
  }
  if(drag.tangent){
    const dx=p[0]-drag.start[0],dy=p[1]-drag.start[1];
    if(Math.hypot(dx,dy)<3&&!drag.moved)return;
    const state={...drag,start:drag.startBound},current=currentControl();if(!current)return;
    const q=projectHandle(current,state,[drag.handle[0]+dx,drag.handle[1]+dy]);if(!q)return;
    const c=makeControl();if(!c)return;drag.moved=true;
    const h=c.mode==='spline'?clamp(q.h,1e-5,splineLimits(c)[drag.sign<0?'inHandle':'outHandle']):clamp(q.h,c.radius*.001,c.radius*2/3);
    c[drag.sign<0?'inHandle':'outHandle']=h;
    c.tangent=Number(clamp(q.offset/(drag.sign*h),-3,3).toFixed(4));
    syncFollow(c);
    refreshFields();changed();return;
  }
  if(drag.range) {
    if(Math.hypot(p[0]-drag.start[0],p[1]-drag.start[1])<3&&!drag.moved)return;
    const s=guideStation(drag.run,p,drag.span[drag.which]),a=drag.which==='start'?s:drag.span.start,
      b=drag.which==='end'?s:drag.span.end;
    if(setRange(drag.run.rangeKey,a,b)){drag.moved=true;refreshFields();changed();}return;
  }
  if(Math.hypot(p[0]-drag.start[0],p[1]-drag.start[1])<3&&!drag.moved)return;
  if(!fieldList(currentControl(),selection?.run).includes('lateral'))return;
  const c=makeControl();if(!c)return;drag.moved=true;
  const w=world(p),n=drag.normal,delta=((w[0]-drag.origin[0])*n[0]+(w[1]-drag.origin[1])*n[1])/(n[0]*n[0]+n[1]*n[1]);
  c.lateral=Number(clamp(drag.initial+delta,-5,5).toFixed(3));syncFollow(c);refreshFields();changed();
});
function finishDrag() {
  if(drag?.moved){remember(drag.before);refreshStatus();}drag=null;
}
canvas.addEventListener('pointerup',finishDrag);canvas.addEventListener('pointercancel',finishDrag);
canvas.addEventListener('dblclick',e=>{e.preventDefault();
  if(bezierMode){if(curvePath())splitSelectedCurve(null,world(local(e)));return;}
  if(bendMode)return;selectAt(local(e));if(selection&&!selectedId){remember();makeControl();refreshFields();changed();}});

function sectionRows(m) {
  const mc=m>=data.mcStart&&m<=data.mcStart+data.routes.mc.length;
  return mc?data.mcSections[Math.round(m-data.mcStart)]:data.sections[Math.round(m)%data.routes.main.length];
}
function adjustedSection(m,original=false) {
  const rows=sectionRows(m), isMC=m>=data.mcStart&&m<=data.mcStart+data.routes.mc.length;
  const mcS=m-data.mcStart, mcF=isMC?endFade(mcS,data.routes.mc.length):0;
  const mcA=isMC?profile('asphalt','mc',0,mcS):[0,0,0,0,0];
  const mcK=isMC?profile('kerb','mc',0,mcS):[0,0,0,0,0];
  const mcT=isMC?profile('terrain','mc',0,mcS):[0,0,0,0,0];
  const pitS=mod(m-data.pitStart,data.routes.main.length), inPit=pitS<=data.routes.pit.length;
  const pitP=inPit?profile('asphalt','pit',0,pitS):[0,0,0,0,0];
  return rows.map(([r,y,tag])=>{
    if(original||tag==='center')return [r,y,tag];
    const side=r<0?-1:1, a=profile('asphalt','main',side,m), k=profile('kerb','main',side,m);
    const t=profile('terrain','main',side,m), w=profile('wall','main',side,m), kf=kerbFade(side,m);
    const edge=Math.abs(rows.find(v=>v[2]==='road-edge'&&Math.sign(v[0])===side)?.[0]||8);
    const d=Math.abs(r), fade=d<=edge?smooth(d/edge):1-smooth((d-edge)/6);
    let dr=0,dy=a[1]*fade;
    if(tag==='road-edge'||tag.startsWith('kerb-')||tag.startsWith('gravel-')) {
      if(tag==='road-edge')dr=a[0]+k[0]*kf;
      else if(tag.startsWith('kerb-')) {dr=a[0]+(k[0]+(tag==='kerb-outer'?k[3]:0))*kf;if(tag==='kerb-peak')dy+=k[2]*kf;}
      else {dr=t[0]+(tag==='gravel-outer'?t[3]:0);dy+=t[1];}
    }
    if(tag==='wall')dr=side>0&&inPit?0:w[0];
    if(tag==='pit-outer') {dr=w[0]+(pitP[0]+pitP[3])*endFade(pitS,data.routes.pit.length);dy+=pitP[1]*endFade(pitS,data.routes.pit.length);}
    if(isMC&&side>0&&tag.startsWith('mc-')) {
      dr=(mcA[0]+mcK[0]+((tag==='mc-outer'||tag==='mc-outer-line'||tag==='mc-lip')?mcA[3]-mcK[3]:0))*mcF;
      dy+=mcA[1]*mcF+((tag==='mc-island')?mcT[1]*mcF:0);
      if(tag==='mc-inner'||tag==='mc-outer')dy+=mcK[2]*mcF;
    }
    return [r+side*dr,y+dy,tag];
  }).sort((a,b)=>a[0]-b[0]);
}
function sectionStation() {
  if(!selection)return null;
  const r=selection.run.route;
  if(r==='service-rail'||r==='mc-rail')return null;
  return Math.round(mainStation(r,selection.station));
}
function drawSection() {
  const {w,h}=resizeCanvas(section,sc);sc.clearRect(0,0,w,h);sc.fillStyle='#142029';sc.fillRect(0,0,w,h);
  sectionScale=null;
  if(!data)return;
  const m=sectionStation();
  if(m===null) {
    $('section-label').textContent=selection?'独立経路の断面':'地点を選択';
    if(selection) {
      sectionScale={sx:20,sy:24};
      const run=selection.run,s=selection.station,p=profile('wall',run.route,0,s);
      const cx=w/2+p[0]*20,base=h-32-p[1]*20,top=base-(run.height+p[2])*24;
      sc.fillStyle=layers.wall[1];sc.fillRect(cx-4,top,8,base-top);sc.fillStyle='#a8bac2';sc.fillText('壁断面',cx+12,top+10);
    } else {sc.fillStyle='#a8bac2';sc.fillText('地図上で線を選ぶと断面を表示します',15,30);}
    return;
  }
  $('section-label').textContent=`本コース ${m.toFixed(0)} m · 高さを強調表示`;
  const base=adjustedSection(m,true), points=adjustedSection(m), all=[...base,...points];
  const x0=Math.min(...all.map(p=>p[0]))-1,x1=Math.max(...all.map(p=>p[0]))+1;
  const y0=Math.min(...all.map(p=>p[1]))-.2, y1=Math.max(...all.map(p=>p[1]))+1.5;
  const sx=(w-42)/(x1-x0), sy=Math.min(65,(h-28)/(y1-y0));
  sectionScale={sx,sy};
  const X=x=>21+(x-x0)*sx, Y=y=>h-20-(y-y0)*sy;
  sc.strokeStyle='#334751';sc.lineWidth=1;sc.beginPath();sc.moveTo(0,h-20);sc.lineTo(w,h-20);sc.stroke();
  function line(arr,color,dash) {sc.beginPath();arr.forEach(([r,y],i)=>i?sc.lineTo(X(r),Y(y)):sc.moveTo(X(r),Y(y)));
    sc.strokeStyle=color;sc.lineWidth=2;sc.setLineDash(dash);sc.stroke();sc.setLineDash([]);}
  line(base,'#71858b',[4,3]);line(points,'#56d6c5',[]);
  for(const [r,y,tag] of points)if(tag.includes('kerb')||tag.includes('gravel')||tag.startsWith('mc-')) {
    sc.fillStyle=tag.includes('kerb')?'#ff796b':tag.includes('gravel')?'#9cdb64':'#69b9ff';
    sc.beginPath();sc.arc(X(r),Y(y),2.5,0,Math.PI*2);sc.fill();
  }
  if(selection&&['wall','fence','screen','sponge'].includes(selection.run.layer)&&selection.run.route==='main') {
    const side=selection.run.side, edge=points.find(p=>p[2]==='wall'&&Math.sign(p[0])===side);
    if(edge){const p=profile(selection.run.layer,'main',side,m),r=edge[0]+side*(p[0]-profile('wall','main',side,m)[0]-(selection.run.layer==='sponge'?.45:0));
      const bottom=Y(edge[1]+p[1]),top=Y(edge[1]+p[1]+Math.max(.05,selection.run.height+p[2]));
      sc.fillStyle=layers[selection.run.layer][1];sc.fillRect(X(r)-2,top,4,bottom-top);}
  }
  sc.fillStyle='#a8bac2';sc.font='11px system-ui';sc.fillText('左',8,h-5);sc.fillText('右',w-20,h-5);
  sc.fillText('実線 補正後  /  破線 元の形状',12,13);
}

section.addEventListener('pointerdown',e=>{
  if(bendMode||bezierMode)return;
  if(e.button!==0||!selection||!sectionScale)return;
  section.setPointerCapture(e.pointerId);
  const c=currentControl(), fields=fieldList(c,selection.run);
  const vertical=e.shiftKey&&fields.includes('elevation')?'elevation':
    fields.includes('height')?'height':fields.includes('elevation')?'elevation':null;
  sectionDrag={start:local(e,section),before:clone(doc),scale:{...sectionScale},
    horizontal:fields.includes('lateral'),vertical,side:selection.run.side===-1?-1:1,
    initial:{lateral:c?.lateral||0, height:c?.height||0,elevation:c?.elevation||0},moved:false};
});
section.addEventListener('pointermove',e=>{
  if(!sectionDrag)return;
  const d=sectionDrag,p=local(e,section),dx=p[0]-d.start[0],dy=p[1]-d.start[1];
  if(Math.hypot(dx,dy)<3&&!d.moved)return;
  const c=makeControl();if(!c)return;d.moved=true;
  if(d.horizontal)c.lateral=Number(clamp(d.initial.lateral+dx/d.scale.sx*d.side,-5,5).toFixed(3));
  if(d.vertical){const limit=d.vertical==='height'?3:2;
    c[d.vertical]=Number(clamp(d.initial[d.vertical]-dy/d.scale.sy,-limit,limit).toFixed(3));}
  syncFollow(c);refreshFields();changed();
});
function finishSectionDrag(){if(sectionDrag?.moved){remember(sectionDrag.before);refreshStatus();}sectionDrag=null;}
section.addEventListener('pointerup',finishSectionDrag);section.addEventListener('pointercancel',finishSectionDrag);

function selectLayer(l) { route='all';chooseLayer(l); }
$('layer').addEventListener('change',e=>selectLayer(e.target.value));
$('route').addEventListener('change',e=>{route=e.target.value;selection=null;selectedId=null;virtualSelected=null;selectedBendId=null;selectedCurveRun=null;refreshFields();draw();drawSection();});
$('bezier-mode').onchange=()=>{
  bezierMode=$('bezier-mode').checked;bendMode=false;$('bend-mode').checked=false;
  selectedCurveRun=null;selectedCurveAnchor=0;selectedBendId=null;selectedId=null;virtualSelected=null;selection=null;drag=null;
  refreshFields();draw();drawSection();
};
$('bezier-convert').onclick=()=>{
  if(selectedCurveRun==null||curvePath())return;
  const index=selectedCurveRun,run=data.runs[index];
  let path;
  try{path=CubicPaths.fit(data,index,s=>mapPoint(run,basePoint(run,s)),Number($('bezier-tolerance').value||10)/100);}
  catch(e){status('変換できません · '+e.message);return;}
  if((doc.beziers||[]).reduce((n,p)=>n+p.anchors.length,0)+path.anchors.length>10000){
    status('制御点が上限に達しました。許容ずれを大きくしてください');return;
  }
  remember();doc.beziers??=[];doc.beziers.push(path);
  const station=selection?.station??path.anchors[0].s;
  selectCurve(index,station);changed();focusControl();
};
$('bezier-convert-all').onclick=async()=>{
  const pending=CubicPaths.references(data).filter(i=>!(doc.beziers||[]).some(p=>p.run===i));
  if(!pending.length){status('すべて変換済みです');return;}
  if(!confirm('未変換の全対象を三次ベジェで近似します。変換後の設備は個別編集になります。続けますか？'))return;
  const before=clone(doc),signature=JSON.stringify(doc),created=[];
  const tolerance=Number($('bezier-tolerance').value||10)/100,button=$('bezier-convert-all');
  button.disabled=true;
  try{
    for(const index of pending){
      status(`三次ベジェに変換中 ${created.length+1} / ${pending.length}`);
      await new Promise(resolve=>setTimeout(resolve,0));
      if(JSON.stringify(doc)!==signature)throw Error('編集中のデータが変わりました');
      const run=data.runs[index];
      created.push(CubicPaths.fit(data,index,s=>mapPoint(run,basePoint(run,s)),tolerance));
      const count=[...(doc.beziers||[]),...created].reduce((n,p)=>n+p.anchors.length,0);
      if(count>10000)throw Error('制御点が上限に達しました。許容ずれを大きくしてください');
    }
    if(JSON.stringify(doc)!==signature)throw Error('編集中のデータが変わりました');
    remember(before);doc.beziers=[...(doc.beziers||[]),...created];changed();
    status('全対象を変換しました。保存前にプレビューを確認してください');
  }catch(e){status('一括変換を中止しました · '+e.message);}
  finally{button.disabled=false;}
};
$('bezier-add').onclick=()=>splitSelectedCurve();
$('bezier-delete').onclick=()=>{
  const path=curvePath(),i=selectedCurveAnchor;if(!path||i<=0||i>=path.anchors.length-1)return;
  const before=clone(doc);path.anchors.splice(i,1);CubicPaths.repair(path.anchors[i-1],path.anchors[i]);
  if(!curveValidNear(path,i-1)){doc=before;status('この点は削除できません');return;}
  remember(before);
  syncCurveEnds(path);selectedCurveAnchor=i-1;selection={run:data.runs[path.run],station:path.anchors[i-1].s};
  refreshFields();changed();
};
$('bezier-remove').onclick=()=>{
  if(!curvePath())return;remember();doc.beziers=doc.beziers.filter(p=>p.run!==selectedCurveRun);
  refreshFields();changed();
};
$('bezier-station').onchange=()=>{
  const path=curvePath(),i=selectedCurveAnchor,v=Number($('bezier-station').value);
  if(!path||!Number.isFinite(v)||i<=0||i>=path.anchors.length-1)return refreshFields();
  const before=clone(doc);moveCurveAnchor(path,i,path.anchors[i].p,v);
  if(!curveValidNear(path,i)){doc=before;refreshFields();status('この位置には移動できません');return;}
  remember(before);
  selection={run:data.runs[path.run],station:path.anchors[i].s};refreshFields();changed();
};
$('bezier-follow').onchange=()=>{const path=curvePath();if(path){remember();path.follow=$('bezier-follow').checked;changed();}};
$('bend-mode').onchange=()=>{
  bendMode=$('bend-mode').checked;bezierMode=false;$('bezier-mode').checked=false;
  selectedCurveRun=null;selectedBendId=null;selectedId=null;virtualSelected=null;selection=null;drag=null;
  refreshFields();draw();drawSection();
};
$('bend-select').onchange=e=>selectBend(bendsForLayer().find(c=>c.id===e.target.value)||null);
for(const [id,key,scale,lo,hi] of [['bend-radius','radius',1,2,100],['bend-offset','lateral',100,-5,5],['bend-curvature','curvature',100,-.25,.25]]){
  $(id).addEventListener('change',()=>{
    const c=currentBend(),v=Number($(id).value)/scale;if(!c||!Number.isFinite(v))return refreshFields();
    remember();c[key]=clamp(v,lo,hi);refreshFields();changed();
  });
}
$('bend-follow').onchange=()=>{const c=currentBend();if(c){remember();c.follow=$('bend-follow').checked;changed();}};
$('bend-remove').onclick=()=>{const c=currentBend();if(c){remember();doc.controls=doc.controls.filter(p=>p.id!==c.id);
  selectBend(null);changed();}};
$('control').addEventListener('change',e=>{
  const c=doc.controls.find(x=>x.id===e.target.value)||(virtualSelected?.id===e.target.value?virtualSelected:null);
  if(c)chooseControl(c);else {selectedId=null;virtualSelected=null;selection=null;refreshFields();draw();drawSection();}
});
$('add').onclick=()=>{if(selection&&!selectedId){remember();makeControl();refreshFields();changed();}};
$('remove').onclick=()=>{if(!selectedId)return;remember();const removed=currentControl();doc.controls=doc.controls.filter(c=>c.id!==selectedId);
  if(removed?.mode==='spline')repairSplineHandles(removed.layer,removed.route,removed.side);
  selectedId=null;virtualSelected=null;refreshFields();changed();};
$('convert-legacy').onclick=()=>{
  const c=currentControl();if(!c||c.auto||c.mode==='spline')return;
  if(!confirm('この対象と経路の旧補正を連結曲線に変換します。変換後は元に戻せます。'))return;
  try{
    const {group,converted}=convertLegacyGroup(c);remember();
    const ids=new Set(group.map(p=>p.id));doc.controls=doc.controls.filter(p=>!ids.has(p.id)).concat(converted);
    splineCache.clear();cache.clear();profileIndex=null;chooseControl(converted.find(p=>p.id===c.id)||converted[0]);changed();
  }catch(e){status('変換できません · '+e.message);}
};
for(const k of editableKeys)$(k).addEventListener('change',()=>{
  if(!currentControl())return;
  const v=Number($(k).value)/100, limits={lateral:5,elevation:2,height:3,width:4,soil:1,tangent:3,elevationTangent:1};
  if(!Number.isFinite(v))return refreshFields();
  remember();const c=makeControl();c[k]=clamp(v,-limits[k],limits[k]);
  if(['lateral','elevation','tangent','elevationTangent'].includes(k))syncFollow(c);
  refreshFields();changed();
});
$('station').addEventListener('change',()=>{
  const current=currentControl();if(!current)return;
  const n=data.routes[current.route].length,v=Number($('station').value);
  if(!Number.isFinite(v))return refreshFields();
  if(Math.abs(v-current.station)<1e-6)return refreshFields();
  remember();const c=makeControl();
  if(c.mode==='spline')moveSplineStation(c,v);else c.station=clamp(v,0,n-1e-6);
  const run=runFor(c);
  selection=run?{run,station:c.station}:null;refreshFields();changed();
});
$('radius').addEventListener('change',()=>{
  if(!currentControl())return;
  const v=Number($('radius').value);if(!Number.isFinite(v))return refreshFields();
  remember();const c=makeControl(),old=c.radius,next=clamp(v,.5,300);
  for(const k of ['inHandle','outHandle'])c[k]=(c[k]??old/3)*next/old;
  c.radius=next;refreshFields();changed();
});
for(const k of ['inHandle','outHandle'])$(k).addEventListener('change',()=>{
  if(!currentControl())return;
  const v=Number($(k).value);if(!Number.isFinite(v))return refreshFields();
  remember();const c=makeControl(),limits=c.mode==='spline'?splineLimits(c):null;
  c[k]=limits?clamp(v,0,limits[k]):clamp(v,c.radius*.001,c.radius*2/3);refreshFields();changed();
});
$('follow').onchange=()=>{if(currentControl()){remember();const c=makeControl();c.follow=$('follow').checked;syncFollow(c,true);changed();}};
for(const id of ['range-start','range-end'])$(id).addEventListener('change',()=>{
  const key=selection?.run.rangeKey;if(!key)return;
  const a=Math.round(Number($('range-start').value)),b=Math.round(Number($('range-end').value));
  const before=clone(doc);
  if(Number.isFinite(a)&&Number.isFinite(b)&&setRange(key,a,b)){remember(before);changed();}
  refreshFields();
});
$('range-reset').onclick=()=>{
  const key=selection?.run.rangeKey;if(!key||!doc.ranges[key])return;
  const before=clone(doc),m=data.rangeCatalog[key];
  if(setRange(key,m.start,m.end)){remember(before);changed();refreshFields();}
};
function historyMove(from,to) {
  if(!from.length)return;to.push(clone(doc));doc=from.pop();selectedId=null;virtualSelected=null;selectedBendId=null;selectedCurveRun=null;selection=null;
  refreshFields();changed();
}
$('undo').onclick=()=>historyMove(undo,redo);$('redo').onclick=()=>historyMove(redo,undo);
async function api(path,body) {
  const response=await fetch(path,body===undefined?{}:{method:'POST',headers:{'Content-Type':'application/json','X-Editor-Token':token},body:JSON.stringify(body)});
  const result=await response.json();if(!response.ok)throw Error(result.error||response.statusText);return result;
}
async function save() {
  if(!doc)return false;
  try {const result=await api('/api/edits',{document:doc,revision});revision=result.revision;doc=result.document;
    saved=JSON.stringify(doc);refreshFields();changed();return true;
  }catch(e){status('保存失敗 · '+e.message);return false;}
}
$('save').onclick=save;
async function pollGeneration() {
  try {const r=await api('/api/generation');
    generationMode=r.mode||generationMode;
    if(r.status==='running'){generationActive=true;refreshStatus(generationMode==='apply'?'実行用に反映中':'メッシュを生成中');setTimeout(pollGeneration,2000);return;}
    generationActive=false;refreshStatus();
    if(r.status==='done')status(generationMode==='apply'?'実行用への反映が完了しました':'生成完了 · .codex-debug/course-preview/Tsukuba');
    else if(r.status==='failed'){status('処理に失敗しました');alert('処理ログ\n'+r.log);}
  }catch(e){generationActive=false;refreshStatus();status('生成状態を取得できません · '+e.message);}
}
async function startGeneration(mode){
  if(dirty()||generationActive)return;
  try{await api(mode==='apply'?'/api/apply':'/api/generate',{revision});
    generationActive=true;generationMode=mode;refreshStatus();pollGeneration();}
  catch(e){status('処理を開始できません · '+e.message);}
}
$('generate').onclick=()=>startGeneration('preview');
$('apply').onclick=()=>{
  if(dirty()||generationActive)return;
  if(confirm('保存済みの編集を実行用アセットに反映します。既存ファイルはバックアップされます。続けますか？'))startGeneration('apply');
};
$('fit').onclick=fit;$('zoom-in').onclick=()=>zoom(1.5);$('zoom-out').onclick=()=>zoom(1/1.5);
$('focus-control').onclick=focusControl;
$('photo').onchange=()=>{showPhoto=$('photo').checked;draw();};
$('guides').onchange=()=>{
  showGuides=$('guides').checked;
  if(!showGuides&&virtualSelected){virtualSelected=null;selectedId=null;selection=null;refreshFields();drawSection();}
  draw();
};
$('tangents').onchange=()=>{showTangents=$('tangents').checked;draw();};
$('original').onchange=()=>{showOriginal=$('original').checked;draw();};
window.addEventListener('keydown',e=>{
  if((e.ctrlKey||e.metaKey)&&e.key.toLowerCase()==='s'){e.preventDefault();save();}
  if((e.ctrlKey||e.metaKey)&&e.key.toLowerCase()==='z'){e.preventDefault();e.shiftKey?historyMove(redo,undo):historyMove(undo,redo);}
  if((e.ctrlKey||e.metaKey)&&e.key.toLowerCase()==='y'){e.preventDefault();historyMove(redo,undo);}
  if(e.key==='Delete'&&!['INPUT','SELECT','TEXTAREA'].includes(document.activeElement.tagName))$(bezierMode?'bezier-delete':bendMode?'bend-remove':'remove').click();
});
window.addEventListener('beforeunload',e=>{if(doc&&dirty()){e.preventDefault();e.returnValue='';}});
async function init() {
  try {
    const [b,state]=await Promise.all([fetch('/baseline.json').then(r=>r.json()),api('/api/state')]);
    if(state.editorProtocol!==5){
      const message='起動中のサーバーが旧版です。PowerShell で Ctrl+C を押し、Start.cmd から再起動してください。';
      status(message);$('help').textContent=message;return;
    }
    data=b;doc=state.document;doc.beziers??=[];revision=state.revision;token=state.token;saved=JSON.stringify(doc);
    $('layer').replaceChildren(...Object.entries(layers).map(([k,v])=>new Option(v[0],k)));
    $('layer').value=active;
    $('layers').replaceChildren();
    for(const [l,[label,color]] of Object.entries(layers)) {
      const el=document.createElement('label'),input=document.createElement('input'),sw=document.createElement('span');
      input.type='checkbox';input.id='show-'+l;input.checked=true;sw.className='swatch';sw.style.background=color;
      input.onchange=()=>{input.checked?visible.add(l):visible.delete(l);draw();};
      el.append(input,sw,document.createTextNode(label));$('layers').append(el);
    }
    routeOptions();refreshFields();refreshStatus();fit();drawSection();
    if(state.aerialAvailable){image=new Image();image.onload=draw;image.src='/aerial.jpg';}
    else {$('photo').checked=false;showPhoto=false;status('航空写真が見つかりません。起動時に --aerial を指定してください');}
    if(state.generation==='running'){generationActive=true;generationMode=state.generationMode;pollGeneration();}
    new ResizeObserver(()=>{draw();drawSection();}).observe(canvas);
    new ResizeObserver(drawSection).observe(section);
  }catch(e){status('読み込み失敗 · '+e.message);}
}
init();
