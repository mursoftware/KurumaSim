// Cartesian cubic Bézier geometry in registered aerial-image coordinates.
const CubicPaths=(()=>{
  const add=(a,b)=>[a[0]+b[0],a[1]+b[1]],sub=(a,b)=>[a[0]-b[0],a[1]-b[1]];
  const mul=(a,k)=>[a[0]*k,a[1]*k],dot=(a,b)=>a[0]*b[0]+a[1]*b[1];
  const cross=(a,b)=>a[0]*b[1]-a[1]*b[0],mix=(a,b,t)=>add(a,mul(sub(b,a),t));
  const clamp=(x,a,b)=>Math.max(a,Math.min(b,x)),mod=(x,n)=>((x%n)+n)%n;
  const distance=(a,b)=>Math.hypot(...sub(a,b));
  const indices=new WeakMap();
  function base(run,s){
    const p=run.points;let lo=0,hi=p.length-1;
    while(hi-lo>1){const m=(lo+hi)>>1;if(p[m][0]<=s)lo=m;else hi=m;}
    const a=p[lo],b=p[hi],t=clamp((s-a[0])/(b[0]-a[0]||1),0,1);
    return mix(a.slice(1,3),b.slice(1,3),t);
  }
  function normal(data,run,s){
    const r=data.routes[run.route],f=r.frames,n=f.length;
    const u=r.closed?mod(s,r.length)/r.length*n:clamp(s/r.length,0,1)*(n-1);
    const i=Math.floor(u),t=u-i,a=f[i%n],b=f[r.closed?(i+1)%n:Math.min(i+1,n-1)];
    const d=run.route==='main'?run.side:1;
    return [(a[2]+t*(b[2]-a[2]))*d,(a[3]+t*(b[3]-a[3]))*d];
  }
  function offsetPoint(data,run,s,d){return add(base(run,s),mul(normal(data,run,s),d));}
  function references(data){
    return data.runs.flatMap((r,i)=>{
      const ok=['asphalt','wall','sponge','fence','screen'].includes(r.layer)||
        (r.layer==='terrain'&&r.route==='main'&&r.part==='gravel-inner');
      return ok&&!(r.layer==='asphalt'&&r.route==='mc'&&r.part!=='inner')?[i]:[];
    });
  }
  function cubic(a,b,t){
    const q=1-t;
    return add(add(mul(a.p,q*q*q),mul(a.out,3*q*q*t)),add(mul(b.in,3*q*t*t),mul(b.p,t*t*t)));
  }
  function locate(data,paths,layer,route,side,s){
    if(!paths?.length)return null;
    let index=indices.get(paths);
    if(!index||index.length!==paths.length||index.data!==data){
      const groups=new Map();
      for(const path of paths){
        const r=data.runs[path.run];if(!r)continue;
        const key=[r.layer,r.route,r.side].join('|');
        if(!groups.has(key))groups.set(key,[]);groups.get(key).push(path);
      }
      index={length:paths.length,data,groups};indices.set(paths,index);
    }
    for(const path of index.groups.get([layer,route,side].join('|'))||[]){
      const run=data.runs[path.run];
      const a=path.anchors,lo=a[0].s,hi=a.at(-1).s;
      const t=route==='main'?mod(s-lo,data.routes.main.length)+lo:s;
      if(t>=lo-1e-6&&t<=hi+1e-6)return {path,run,s:clamp(t,lo,hi)};
    }return null;
  }
  function segment(anchors,s){
    let lo=0,hi=anchors.length-1;
    while(hi-lo>1){const m=(lo+hi)>>1;if(anchors[m].s<=s)lo=m;else hi=m;}
    return lo;
  }
  function offset(data,found){
    const {run,path,s}=found,as=path.anchors,i=segment(as,s),a=as[i],b=as[i+1];
    const o=base(run,s),n=normal(data,run,s);
    const f=p=>cross(sub(p,o),n),f0=f(a.p),f1=f(b.p);
    let p;
    if(Math.abs(f0)<1e-8)p=a.p;
    else if(Math.abs(f1)<1e-8)p=b.p;
    else {
      const fA=f(a.out),fB=f(b.in);
      let lo=0,hi=1,t=clamp(f0/(f0-f1),0,1);
      for(let j=0;j<24;j++){
        const q=1-t,v=q*q*q*f0+3*q*q*t*fA+3*q*t*t*fB+t*t*t*f1;
        if(Math.abs(v)<1e-9)break;
        if((v>0)===(f0>0))lo=t;else hi=t;
        const d=3*(q*q*(fA-f0)+2*q*t*(fB-fA)+t*t*(f1-fB));
        const next=Math.abs(d)>1e-12?t-v/d:-1;t=next>lo&&next<hi?next:(lo+hi)/2;
      }
      p=cubic(a,b,t);
    }
    return dot(sub(p,o),n)/Math.max(1e-12,dot(n,n));
  }
  function project(data,run,p,lo,hi){
    // Find a nearby station, then solve for the normal cross-section.
    let s=lo,best=Infinity;
    const pts=run.points;let left=0,right=pts.length-1;
    while(right-left>1){const m=(left+right)>>1;if(pts[m][0]<=lo)left=m;else right=m;}
    for(let i=left+1;i<pts.length&&pts[i-1][0]<=hi;i++){
      const a=pts[i-1],b=pts[i];if(b[0]<lo||a[0]>hi)continue;
      const x=Math.max(lo,a[0]),y=Math.min(hi,b[0]),u=base(run,x),v=base(run,y),d=sub(v,u);
      const t=clamp(dot(sub(p,u),d)/(dot(d,d)||1),0,1),q=mix(u,v,t),e=distance(p,q);
      if(e<best){best=e;s=x+t*(y-x);}
    }
    const f=t=>cross(sub(p,base(run,t)),normal(data,run,t));
    for(let k=0;k<12;k++){
      const h=.01,a=Math.max(lo,s-h),b=Math.min(hi,s+h),d=(f(b)-f(a))/(b-a||1);
      if(Math.abs(d)<1e-8)break;
      const next=clamp(s-f(s)/d,lo,hi);if(Math.abs(next-s)<1e-9){s=next;break;}s=next;
    }
    const n=normal(data,run,s),o=base(run,s),d=dot(sub(p,o),n)/Math.max(1e-12,dot(n,n));
    return {s,p:add(o,mul(n,d))};
  }
  function limit(a,b,which,p){
    const chord=sub(b.p,a.p),len=dot(chord,chord);if(len<1e-10)return which==='out'?a.p.slice():b.p.slice();
    const u=dot(sub(p,a.p),chord)/len;
    const other=which==='out'?dot(sub(b.in,a.p),chord)/len:dot(sub(a.out,a.p),chord)/len;
    const v=which==='out'?clamp(u,0,Math.min(1,Math.max(0,other))):clamp(u,Math.max(0,Math.min(1,other)),1);
    return add(p,mul(chord,v-u));
  }
  function repair(a,b){
    a.out=limit(a,b,'out',a.out);b.in=limit(a,b,'in',b.in);
  }
  function monotone(data,run,a,b){
    let prev=a.s;
    for(let j=1;j<8;j++){
      const p=cubic(a,b,j/8),f=s=>cross(sub(p,base(run,s)),normal(data,run,s));
      let lo=a.s,hi=b.s,f0=f(lo),f1=f(hi);if(f0*f1>0)return false;
      for(let k=0;k<24;k++){const s=(lo+hi)/2;if((f(s)>0)===(f0>0))lo=s;else hi=s;}
      const s=(lo+hi)/2;if(s<=prev+1e-5||s>=b.s-1e-5)return false;prev=s;
    }return true;
  }
  function fit(data,runIndex,position,tolerance=.1){
    const run=data.runs[runIndex],pts=run.points,lo=pts[0][0],hi=pts.at(-1)[0];
    const count=Math.max(1,Math.ceil((hi-lo)/16));
    let stations=Array.from({length:count+1},(_,i)=>lo+(hi-lo)*i/count),anchors=[];
    const closed=run.route==='main'&&Math.abs(hi-lo-data.routes.main.length)<1e-5;
    function toleranceAt(s){
      // The MC throat has narrow strips shared with the main road.
      if(run.layer==='asphalt'&&(run.route==='mc'||(run.route==='main'&&run.side===1&&
        s>=data.mcStart-10&&s<=data.mcStart+data.routes.mc.length+10)))return Math.min(tolerance,.001);
      return tolerance;
    }
    function build(){
    anchors=stations.map(s=>{const p=position(s);return {s,p,in:p.slice(),out:p.slice()};});
    for(let i=0;i<anchors.length;i++){
      const a=anchors[i],prev=i?anchors[i-1]:(closed?anchors.at(-2):null);
      const next=anchors[i+1]||(closed?anchors[1]:null);
      const ps=prev?(i?prev.s:prev.s-(hi-lo)):a.s,ns=next?(i+1<anchors.length?next.s:next.s+(hi-lo)):a.s;
      const d=mul(sub(next?.p||a.p,prev?.p||a.p),1/(ns-ps||1));
      if(prev)a.in=sub(a.p,mul(d,(a.s-ps)/3));
      if(next)a.out=add(a.p,mul(d,(ns-a.s)/3));
    }
    if(closed){anchors.at(-1).p=anchors[0].p.slice();anchors.at(-1).out=anchors[0].out.slice();}
    for(let i=1;i<anchors.length;i++)repair(anchors[i-1],anchors[i]);
    if(closed)anchors[0].in=anchors.at(-1).in.slice();
    }
    for(let pass=0;pass<10;pass++){
      build();const extra=[];
      for(let i=1;i<anchors.length;i++){
        const a=anchors[i-1],b=anchors[i];if(b.s-a.s<.08)continue;
        let refine=!monotone(data,run,a,b);
        for(const t of [.25,.5,.75]){
          const p=cubic(a,b,t),x=project(data,run,p,a.s,b.s);
          const scale=Math.max(1,Math.hypot(...normal(data,run,x.s)));
          if(distance(p,position(x.s))/scale>toleranceAt(x.s)){refine=true;break;}
        }
        if(refine)extra.push((a.s+b.s)/2);
      }
      if(!extra.length)break;
      if(stations.length+extra.length>2000)throw Error('近似に必要な制御点が多すぎます');
      stations=[...stations,...extra].sort((a,b)=>a-b);
    }
    build();
    return {run:runIndex,anchors,follow:true};
  }
  function split(data,path,i,t){
    const run=data.runs[path.run],a=path.anchors[i],b=path.anchors[i+1];
    t=clamp(t,0,1);
    const q0=mix(a.p,a.out,t),q1=mix(a.out,b.in,t),q2=mix(b.in,b.p,t);
    const r0=mix(q0,q1,t),r1=mix(q1,q2,t),p=mix(r0,r1,t);
    const x=project(data,run,p,a.s+.01,b.s-.01);
    if(distance(x.p,p)>.05||x.s-a.s<.01||b.s-x.s<.01)return -1;
    a.out=q0;b.in=q2;path.anchors.splice(i+1,0,{s:x.s,p,in:r0,out:r1});return i+1;
  }
  function closest(path,p){
    let result={i:0,t:0,d:Infinity};
    for(let i=0;i<path.anchors.length-1;i++){
      const a=path.anchors[i],b=path.anchors[i+1];
      for(let k=0;k<=32;k++){const t=k/32,d=distance(cubic(a,b,t),p);if(d<result.d)result={i,t,d};}
    }
    let lo=clamp(result.t-1/32,0,1),hi=clamp(result.t+1/32,0,1);
    const a=path.anchors[result.i],b=path.anchors[result.i+1];
    for(let k=0;k<20;k++){const x=lo+(hi-lo)/3,y=hi-(hi-lo)/3;
      if(distance(cubic(a,b,x),p)<distance(cubic(a,b,y),p))hi=y;else lo=x;}
    result.t=(lo+hi)/2;return result;
  }
  return {add,sub,mul,dot,cross,mix,clamp,mod,distance,base,normal,offsetPoint,references,cubic,locate,segment,
    offset,project,limit,repair,monotone,fit,split,closest};
})();
