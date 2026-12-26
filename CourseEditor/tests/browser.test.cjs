// Real, isolated Chromium smoke test. No browser extensions or npm packages required.
const {test}=require('node:test');
const assert=require('node:assert/strict');
const fs=require('node:fs');
const path=require('node:path');
const {spawn,spawnSync}=require('node:child_process');
const {once}=require('node:events');
const root=path.resolve(__dirname,'../..');
const sleep=ms=>new Promise(resolve=>setTimeout(resolve,ms));
const browser=process.env.COURSE_TEST_BROWSER||[
  'C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe',
  'C:/Program Files/Microsoft/Edge/Application/msedge.exe',
  'C:/Program Files/Google/Chrome/Application/chrome.exe'
].find(p=>fs.existsSync(p));
const python=process.env.COURSE_TEST_PYTHON||path.join(root,'.codex-debug/course-venv/Scripts/python.exe');

async function until(fn,description,ms=20000){
  const end=Date.now()+ms;let last;
  while(Date.now()<end){try{const result=await fn();if(result)return result;}catch(e){last=e;}await sleep(100);}
  throw Error(`Timed out: ${description}${last?' · '+last.message:''}`);
}
function connect(url){
  return new Promise((resolve,reject)=>{
    const ws=new WebSocket(url), pending=new Map(), errors=[];let id=0;
    ws.onerror=reject;
    ws.onmessage=e=>{const m=JSON.parse(e.data);
      if(m.id){const p=pending.get(m.id);if(!p)return;pending.delete(m.id);m.error?p.reject(Error(m.error.message)):p.resolve(m.result);}
      else if(m.method==='Runtime.exceptionThrown')errors.push(m.params.exceptionDetails);
      else if(m.method==='Network.loadingFailed'&&!m.params.canceled)errors.push(m.params.errorText);
    };
    const send=(method,params={})=>new Promise((resolve,reject)=>{const n=++id;pending.set(n,{resolve,reject});ws.send(JSON.stringify({id:n,method,params}));});
    ws.onopen=()=>resolve({send,errors,close:()=>ws.close()});
  });
}

test('Chromium loads the editor and saves a mouse edit', {skip:!browser||!fs.existsSync(python),timeout:120000},async()=>{
  const parent=path.join(root,'.codex-debug');fs.mkdirSync(parent,{recursive:true});
  const tmp=fs.mkdtempSync(path.join(parent,'course-browser-test-'));
  let server,chrome,cdp,serverLog='',chromeLog='';
  try{
    const editor=path.join(tmp,'CourseEditor');fs.mkdirSync(editor);
  for(const f of ['server.py','adjustments.py','splines.py','bezier_paths.py','__init__.py','index.html','app.js','bezier-paths.js','style.css','baseline.json','registration.json','adjustments.json'])
      fs.copyFileSync(path.join(root,'CourseEditor',f),path.join(editor,f));
    // Each run gets a private state file, so the test never changes the user's edits.
    fs.writeFileSync(path.join(editor,'adjustments.json'),'{"version":1,"controls":[],"ranges":{}}');
    const aerial=path.join(root,'Validation/TsukubaAerial/aerial.jpg');
    server=spawn(python,[path.join(editor,'server.py'),'--port','0','--aerial',aerial],{windowsHide:true});
    server.stdout.on('data',b=>serverLog+=b);server.stderr.on('data',b=>serverLog+=b);
    const url=await until(()=>serverLog.match(/http:\/\/127\.0\.0\.1:\d+\//)?.[0],'server: '+serverLog);
    const profile=path.join(tmp,'profile');fs.mkdirSync(profile);
    chrome=spawn(browser,['--headless=new','--disable-gpu','--no-first-run','--no-default-browser-check','--window-size=1440,900',
      '--disable-background-networking','--disable-extensions','--remote-debugging-port=0',
      '--user-data-dir='+profile,'about:blank'],{windowsHide:true});
    chrome.stdout.on('data',b=>chromeLog+=b);chrome.stderr.on('data',b=>chromeLog+=b);
    const port=await until(()=>{
      const f=path.join(profile,'DevToolsActivePort');return fs.existsSync(f)&&Number(fs.readFileSync(f,'utf8').split(/\r?\n/)[0]);
    },'Chromium startup');
    const page=await (await fetch(`http://127.0.0.1:${port}/json/new?about:blank`,{method:'PUT'})).json();
    cdp=await connect(page.webSocketDebuggerUrl);
    await cdp.send('Runtime.enable');await cdp.send('Network.enable');await cdp.send('Page.enable');
    const evaluate=async expression=>{
      const r=await cdp.send('Runtime.evaluate',{expression,returnByValue:true,awaitPromise:true});
      if(r.exceptionDetails)throw Error(r.exceptionDetails.text);return r.result.value;
    };
    await cdp.send('Page.navigate',{url});
    await until(()=>evaluate("typeof doc !== 'undefined' && !!doc && !!image && image.complete && image.naturalWidth > 0"),'editor initialization');
    assert.equal(await evaluate("document.getElementById('status').textContent"),'保存済み');
    assert.ok(await evaluate('guideHandles().length>100'),'pre-displayed asphalt controls');
    assert.equal(await evaluate('doc.controls.length'),0);
    assert.equal(await evaluate('bezierMode'),true,'Cartesian Bézier editing is the default');
    await evaluate(`(()=>{const e=document.getElementById('bezier-mode');e.checked=false;e.dispatchEvent(new Event('change'));})()`);
    if(process.env.COURSE_TEST_SCREENSHOT){
      const shot=await cdp.send('Page.captureScreenshot',{format:'png'});
      fs.writeFileSync(process.env.COURSE_TEST_SCREENSHOT,Buffer.from(shot.data,'base64'));
    }
    const p=await evaluate(`(()=>{const r=canvas.getBoundingClientRect();
      const run=data.runs.find(x=>x.layer==='asphalt'&&x.side===-1&&x.route==='main');
      const q=screen(mapPoint(run,basePoint(run,300)));return {x:q[0]+r.left,y:q[1]+r.top,n:normal('main',-1,300)};})()`);
    await cdp.send('Input.dispatchMouseEvent',{type:'mousePressed',x:p.x,y:p.y,button:'left',clickCount:1});
    await cdp.send('Input.dispatchMouseEvent',{type:'mouseMoved',x:p.x+p.n[0],y:p.y+p.n[1],button:'left',buttons:1});
    await cdp.send('Input.dispatchMouseEvent',{type:'mouseReleased',x:p.x+p.n[0],y:p.y+p.n[1],button:'left',clickCount:1});
    assert.equal(await evaluate('doc.controls.length'),1);
    assert.equal(await evaluate('save()'),true);
    const saved=JSON.parse(fs.readFileSync(path.join(editor,'adjustments.json'),'utf8'));
    assert.equal(saved.controls.length,1);assert.ok(saved.controls[0].lateral>0);
    const mouseDrag=async(x,y,dx,dy)=>{
      await cdp.send('Input.dispatchMouseEvent',{type:'mousePressed',x,y,button:'left',clickCount:1});
      await cdp.send('Input.dispatchMouseEvent',{type:'mouseMoved',x:x+dx,y:y+dy,button:'left',buttons:1});
      await cdp.send('Input.dispatchMouseEvent',{type:'mouseReleased',x:x+dx,y:y+dy,button:'left',clickCount:1});
    };
    for(const layer of ['kerb','terrain','sponge','wall','fence','screen']){
      const target=await evaluate(`(()=>{
        const l=document.getElementById('layer');l.value='${layer}';l.dispatchEvent(new Event('change'));
        const r=canvas.getBoundingClientRect();
        for(const run of data.runs.filter(v=>v.layer==='${layer}'&&v.route==='main'&&('${layer}'!=='terrain'||v.part==='gravel-inner'))){
          for(const f of [.5,.25,.75]){
            const s=run.points[0][0]+f*(run.points.at(-1)[0]-run.points[0][0]);
            const q=screen(mapPoint(run,basePoint(run,s))),x=q[0]+r.left,y=q[1]+r.top;
            if(document.elementFromPoint(x,y)!==canvas||nearest(q)?.run.layer!=='${layer}')continue;
            return {x,y,n:normal(run.route,run.side,s)};
          }
        }
        return null;
      })()`);
      assert.ok(target,`No selectable ${layer} point`);
      const count=await evaluate('doc.controls.length');
      await mouseDrag(target.x,target.y,target.n[0],target.n[1]);
      assert.ok(await evaluate(`doc.controls.length>${count}`),`${layer} drag`);
      assert.equal(await evaluate('currentControl().layer'),layer);
      if(layer==='wall'){
        const section=await evaluate(`(()=>{const r=document.getElementById('section').getBoundingClientRect();return {x:r.left+r.width/2,y:r.top+r.height/2};})()`);
        await mouseDrag(section.x,section.y,0,-12);
        assert.ok(await evaluate('currentControl().height>0'),'section height drag');
      }
      if(layer==='kerb'){
        assert.ok(await evaluate("!document.getElementById('range-fields').hidden"),'kerb interval controls');
      }
    }
    assert.equal(await evaluate('save()'),true);
    const all=JSON.parse(fs.readFileSync(path.join(editor,'adjustments.json'),'utf8'));
    const beforeGuide=all.controls.length;assert.ok(beforeGuide>=7);
    const guide=await evaluate(`(()=>{
      chooseLayer('asphalt');const r=canvas.getBoundingClientRect();
      for(const c of guideHandles().filter(c=>!coveredGuide(c))){
        const p=guidePoint(c),x=p[0]+r.left,y=p[1]+r.top;
        if(document.elementFromPoint(x,y)===canvas)return {x,y};
      }return null;
    })()`);
    assert.ok(guide,'selectable predefined control');
    await cdp.send('Input.dispatchMouseEvent',{type:'mousePressed',...guide,button:'left',clickCount:1});
    await cdp.send('Input.dispatchMouseEvent',{type:'mouseReleased',...guide,button:'left',clickCount:1});
    assert.equal(await evaluate('!!currentControl()?.auto'),true);
    assert.equal(await evaluate('doc.controls.length'),beforeGuide,'selection does not edit');
    const handle=await evaluate(`(()=>{const g=tangentGeometry(),r=canvas.getBoundingClientRect(),p=g.handles[1].p;
      const c=currentControl(),n=normal(c.route,c.side,c.station),k=10/Math.hypot(...n);
      return {x:p[0]+r.left,y:p[1]+r.top,dx:n[0]*k,dy:n[1]*k};})()`);
    await mouseDrag(handle.x,handle.y,handle.dx,handle.dy);
    assert.ok(await evaluate(`doc.controls.length>${beforeGuide}`),'tangent materializes the control');
    assert.ok(await evaluate('Math.abs(currentControl().tangent)>0.001'),'tangent drag changes slope');
    const afterHandle=await evaluate(`(()=>{const p=tangentGeometry().handles.find(h=>h.sign===1).p,r=canvas.getBoundingClientRect();
      return {x:p[0]+r.left,y:p[1]+r.top};})()`);
    assert.ok(Math.hypot(afterHandle.x-handle.x-handle.dx,afterHandle.y-handle.y-handle.dy)<1.5,
      'the displayed handle follows the pointer');
    assert.equal(await evaluate('save()'),true);
    const tangentSave=JSON.parse(fs.readFileSync(path.join(editor,'adjustments.json'),'utf8'));
    assert.ok(Math.abs(tangentSave.controls.at(-1).tangent)>0.001,'tangent is persisted');
    const stretch=await evaluate(`(()=>{const g=tangentGeometry(),r=canvas.getBoundingClientRect(),p=g.handles.find(h=>h.sign===1).p;
      const dx=p[0]-g.center[0],dy=p[1]-g.center[1],k=10/Math.hypot(dx,dy);
      const c=currentControl();return {x:p[0]+r.left,y:p[1]+r.top,dx:dx*k,dy:dy*k,
        radius:c.radius,out:c.outHandle,in:c.inHandle};})()`);
    await mouseDrag(stretch.x,stretch.y,stretch.dx,stretch.dy);
    assert.ok(await evaluate(`currentControl().outHandle>${stretch.out}`),'outgoing handle length changes');
    assert.equal(await evaluate('currentControl().inHandle'),stretch.in,'incoming handle is independent');
    assert.equal(await evaluate('currentControl().radius'),stretch.radius,'support remains fixed');
    const afterStretch=await evaluate(`(()=>{const p=tangentGeometry().handles.find(h=>h.sign===1).p,r=canvas.getBoundingClientRect();
      return {x:p[0]+r.left,y:p[1]+r.top};})()`);
    assert.ok(Math.hypot(afterStretch.x-stretch.x-stretch.dx,afterStretch.y-stretch.y-stretch.dy)<1.5,
      'the stretched handle follows the pointer');
    assert.equal(await evaluate('save()'),true,'custom handles pass server validation');
    await evaluate(`(()=>{const e=document.getElementById('elevation');e.value='5';e.dispatchEvent(new Event('change'));})()`);
    assert.equal(await evaluate('currentControl().elevation'),.05);
    await evaluate('historyMove(undo,redo)');
    await evaluate('historyMove(undo,redo)');
    await evaluate('historyMove(undo,redo)');
    assert.equal(await evaluate('doc.controls.length'),beforeGuide);
    const splitError=await evaluate(`(()=>{
      const args=['asphalt','main',-1],route=data.routes.main,stations=Array.from({length:101},(_,i)=>280+i*.5);
      const values=()=>stations.map(s=>splineValue(splineNodes(...args),s,route));
      const before=values(),run=data.runs.find(r=>r.layer==='asphalt'&&r.route==='main'&&r.side===-1);
      const c=splineGuide({id:'split-test',layer:args[0],route:args[1],side:args[2],part:run.part,
        station:312.345,auto:true,run});
      insertSpline(c);const after=values();
      return Math.max(...before.flatMap((row,i)=>row.map((v,j)=>Math.abs(v-after[i][j]))));
    })()`);
    assert.ok(splitError<1e-8,`inserting a knot preserves the curve: ${splitError}`);
    assert.equal(await evaluate('save()'),true,'split knots pass server validation');
    const moved=await evaluate(`(()=>{
      const c=doc.controls.find(p=>p.mode==='spline'&&p.layer==='asphalt'&&p.route==='main'&&p.side===-1&&Math.abs(p.station-300)<1e-5);
      chooseControl(c);const e=document.getElementById('station');e.value='300.1';e.dispatchEvent(new Event('change'));
      return {station:currentControl().station,origin:currentControl().originGrid};
    })()`);
    assert.equal(moved.origin,300);assert.ok(moved.station>300,'grid knot can move');
    assert.equal(await evaluate('save()'),true,'moved knot passes server validation');
    const conversionError=await evaluate(`(()=>{
      const c={id:'legacy-test',mode:'legacy',layer:'asphalt',route:'main',side:1,part:'edge',station:400,
        radius:20,inHandle:20/3,outHandle:20/3,lateral:.3,elevation:.1,tangent:.02,elevationTangent:0,follow:true};
      doc.controls.push(c);changed();const ss=Array.from({length:81},(_,i)=>380+i*.5);
      const before=ss.map(s=>profile('asphalt','main',1,s).slice());
      const {group,converted}=convertLegacyGroup(c),ids=new Set(group.map(p=>p.id));
      doc.controls=doc.controls.filter(p=>!ids.has(p.id)).concat(converted);changed();
      return Math.max(...ss.flatMap((s,i)=>profile('asphalt','main',1,s).map((v,j)=>Math.abs(v-before[i][j]))));
    })()`);
    assert.ok(conversionError<3e-4,`legacy conversion preserves shape: ${conversionError}`);
    assert.equal(await evaluate('save()'),true,'converted knots pass server validation');
    const bendTarget=await evaluate(`(()=>{
      chooseLayer('wall');const e=document.getElementById('bend-mode');e.checked=true;e.dispatchEvent(new Event('change'));
      const run=data.runs.find(r=>r.layer==='wall'&&r.route==='main'&&r.side===-1&&r.points[0][0]<310&&r.points.at(-1)[0]>310);
      const r=canvas.getBoundingClientRect(),p=mapPoint(run,basePoint(run,310.123));
      view={z:1,x:r.width/2-p[0],y:r.height/2-p[1]};draw();
      const q=screen(p),n=normal(run.route,run.side,310.123);return {x:q[0]+r.left,y:q[1]+r.top,n};
    })()`);
    await mouseDrag(bendTarget.x,bendTarget.y,bendTarget.n[0]*.6,bendTarget.n[1]*.6);
    assert.ok(await evaluate('currentBend()?.lateral>0.5'),'direct curve drag moves the line');
    await evaluate(`(()=>{const e=document.getElementById('bend-radius');e.value='25';e.dispatchEvent(new Event('change'));})()`);
    const grip=await evaluate(`(()=>{const g=bendGrip(currentBend()),r=canvas.getBoundingClientRect();
      const x=g.point[0]+r.left,y=g.point[1]+r.top;
      return {x,y,n:g.normal,offset:currentBend().lateral,element:document.elementFromPoint(x,y)?.outerHTML.slice(0,100)};})()`);
    await cdp.send('Input.dispatchMouseEvent',{type:'mousePressed',x:grip.x,y:grip.y,button:'left',clickCount:1});
    const captured=await evaluate('({bendMode,drag,selectedBendId})');
    assert.ok(captured.drag?.bend&&captured.drag.curvature,`curvature grip captures the pointer: ${JSON.stringify({grip,captured})}`);
    await cdp.send('Input.dispatchMouseEvent',{type:'mouseMoved',x:grip.x+grip.n[0]*.6,y:grip.y+grip.n[1]*.6,button:'left',buttons:1});
    await cdp.send('Input.dispatchMouseEvent',{type:'mouseReleased',x:grip.x+grip.n[0]*.6,y:grip.y+grip.n[1]*.6,button:'left',clickCount:1});
    const curvature=await evaluate('currentBend().curvature');
    assert.ok(curvature>0.03,`curvature grip changes curvature: ${curvature}`);
    assert.equal(await evaluate('currentBend().lateral'),grip.offset,'curvature grip preserves center displacement');
    const movedGrip=await evaluate(`(()=>{const g=bendGrip(currentBend()),r=canvas.getBoundingClientRect();
      return [g.point[0]+r.left,g.point[1]+r.top];})()`);
    assert.ok(Math.hypot(movedGrip[0]-grip.x-grip.n[0]*.6,movedGrip[1]-grip.y-grip.n[1]*.6)<1.5,
      'curvature grip follows the pointer');
    assert.equal(await evaluate('save()'),true,'local bend passes server validation');
    const bendSave=JSON.parse(fs.readFileSync(path.join(editor,'adjustments.json'),'utf8'));
    assert.ok(bendSave.controls.some(c=>c.mode==='bend'&&c.curvature>0.03));
    const curveTarget=await evaluate(`(()=>{
      const e=document.getElementById('bezier-mode');e.checked=true;e.dispatchEvent(new Event('change'));
      chooseLayer('wall');const run=data.runs.find(r=>r.layer==='wall'&&r.route==='main'&&r.side===-1&&
        r.points[0][0]<330&&r.points.at(-1)[0]>330);
      const p=screen(mapPoint(run,basePoint(run,330))),r=canvas.getBoundingClientRect();
      return {x:p[0]+r.left,y:p[1]+r.top};})()`);
    await cdp.send('Input.dispatchMouseEvent',{type:'mousePressed',...curveTarget,button:'left',clickCount:1});
    await cdp.send('Input.dispatchMouseEvent',{type:'mouseReleased',...curveTarget,button:'left',clickCount:1});
    assert.ok(await evaluate('selectedCurveRun!=null'),'select a reference line');
    await evaluate("document.getElementById('bezier-convert').click()");
    assert.ok(await evaluate('!!curvePath()'),'convert to Cartesian cubic segments');
    assert.equal(await evaluate('save()'),true,'Cartesian curve passes server validation');
    const handleTarget=await evaluate(`(()=>{
      const path=curvePath();selectCurve(path.run,330);focusControl();
      const a=path.anchors[selectedCurveAnchor],p=screen(a.out),c=screen(a.p),r=canvas.getBoundingClientRect();
      const dx=p[0]-c[0],dy=p[1]-c[1],n=Math.hypot(dx,dy);
      return {x:p[0]+r.left,y:p[1]+r.top,dx:-dy/n*8,dy:dx/n*8,anchor:a.p.slice(),out:a.out.slice()};})()`);
    await mouseDrag(handleTarget.x,handleTarget.y,handleTarget.dx,handleTarget.dy);
    const movedHandle=await evaluate(`(()=>{const a=curvePath().anchors[selectedCurveAnchor],p=screen(a.out),r=canvas.getBoundingClientRect();
      return {x:p[0]+r.left,y:p[1]+r.top,anchor:a.p,out:a.out};})()`);
    assert.deepEqual(movedHandle.anchor,handleTarget.anchor,'handle preserves the anchor');
    assert.ok(Math.hypot(movedHandle.x-handleTarget.x-handleTarget.dx,movedHandle.y-handleTarget.y-handleTarget.dy)<1.5,
      'Cartesian handle tracks the pointer');
    const splitError2=await evaluate(`(()=>{
      const path=curvePath(),i=selectedCurveAnchor,a=clone(path.anchors[i]),b=clone(path.anchors[i+1]);
      const idx=CubicPaths.split(data,path,i,.5);if(idx<0)return Infinity;
      const m=path.anchors[idx],aa=path.anchors[i],bb=path.anchors[idx+1];
      return Math.max(...Array.from({length:21},(_,k)=>{const t=k/20;
        return CubicPaths.distance(CubicPaths.cubic(a,b,t),t<=.5?CubicPaths.cubic(aa,m,t*2):CubicPaths.cubic(m,bb,t*2-1));}));
    })()`);
    assert.ok(splitError2<1e-8,`splitting preserves the cubic: ${splitError2}`);
    await evaluate('changed()');
    assert.equal(await evaluate('save()'),true,'split Cartesian curve passes validation');
    const stations=[0,1,12,24,25,37,50,299,300,301,305,312.345,400,405,419,2044];
    const groups=['asphalt','kerb','terrain','sponge','wall','fence','screen'].flatMap(l=>[-1,1].map(s=>[l,s]));
    const js=await evaluate(`(${JSON.stringify(groups)}).map(([layer,side])=>(${JSON.stringify(stations)}).map(s=>profile(layer,'main',side,s)))`);
    const script=`import json\nfrom CourseEditor.adjustments import Adjustments\na=Adjustments.load()\ngroups=json.loads(${JSON.stringify(JSON.stringify(groups))})\nstations=json.loads(${JSON.stringify(JSON.stringify(stations))})\nprint(json.dumps([a.profile(l,s,stations) for l,s in groups]))`;
    const py=spawnSync(python,['-c',script],{cwd:tmp,encoding:'utf8',windowsHide:true});
    assert.equal(py.status,0,py.stderr);
    const backend=JSON.parse(py.stdout);
    const parity=Math.max(...js.flat(2).map((v,i)=>Math.abs(v-backend.flat(2)[i])));
    assert.ok(parity<1e-8,`browser/mesh profile parity: ${parity}`);
    const bulk=await evaluate(`(async()=>{
      doc={version:1,controls:[],ranges:{},beziers:[]};selectedCurveRun=null;selection=null;changed();
      const confirmOriginal=window.confirm;window.confirm=()=>true;
      try{await document.getElementById('bezier-convert-all').onclick();}
      finally{window.confirm=confirmOriginal;}
      return {count:doc.beziers.length,expected:CubicPaths.references(data).length,status:document.getElementById('status').textContent};
    })()`);
    assert.equal(bulk.count,bulk.expected,bulk.status);
    assert.equal(await evaluate('save()'),true,'all Cartesian curves pass server validation');
    assert.deepEqual(cdp.errors,[]);
  }catch(e){throw Error(`${e.stack}\nServer: ${serverLog.slice(-2000)}\nChromium: ${chromeLog.slice(-2000)}\nBrowser errors: ${JSON.stringify(cdp?.errors||[])}`);}
  finally{
    if(cdp){await Promise.race([cdp.send('Browser.close').catch(()=>{}),sleep(1500)]);cdp.close();await sleep(500);}
    for(const child of [chrome,server])if(child&&child.exitCode===null){child.kill();await Promise.race([once(child,'exit').catch(()=>{}),sleep(2000)]);}
    // The directory was created by mkdtemp beneath the workspace's test output root.
    if(path.dirname(tmp)===parent&&path.basename(tmp).startsWith('course-browser-test-')){
      try{
        if(process.platform==='win32'){
          const cleanup=spawnSync('powershell.exe',['-NoProfile','-NonInteractive','-Command',
            "$base=(Resolve-Path -LiteralPath $env:COURSE_TEST_PARENT).Path; $target=(Resolve-Path -LiteralPath $env:COURSE_TEST_TARGET).Path; if ((Split-Path -Parent $target) -ne $base -or -not (Split-Path -Leaf $target).StartsWith('course-browser-test-')) { throw 'Unexpected cleanup path' }; Remove-Item -LiteralPath $target -Recurse -Force -ErrorAction Stop"],
            {windowsHide:true,env:{...process.env,COURSE_TEST_PARENT:parent,COURSE_TEST_TARGET:tmp}});
          if(cleanup.status!==0)throw Error(cleanup.stderr.toString());
        }else fs.rmSync(tmp,{recursive:true,force:true,maxRetries:8,retryDelay:200});
      }
      catch(e){console.warn('Temporary browser profile could not be removed:',tmp,e.message);}
    }
  }
});
