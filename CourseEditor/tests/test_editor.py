import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import threading
import unittest
from unittest.mock import patch, MagicMock
from urllib.error import HTTPError
from urllib.request import Request, urlopen

from CourseEditor.adjustments import Adjustments, validate, validate_placements, weight, bezier_basis, bend_basis, adjust_editor_verges
from CourseEditor import server
from CourseEditor import generate
from CourseEditor import bezier_paths


class AdjustmentTests(unittest.TestCase):
    def test_cartesian_curve_rejects_crossed_mc_shared_boundary(self):
        data=bezier_paths.baseline()
        idx=next(i for i,r in enumerate(data['runs']) if r['layer']=='asphalt' and r['route']=='main' and r['side']==1)
        run=data['runs'][idx]; anchors=[]
        for s in [*range(0,2045,5),2045]:
            p=bezier_paths.base_point(run,s);n=bezier_paths.normal(data,run,s)
            shift=.5*max(0,1-abs(s-900)/20)
            p=[p[j]+n[j]*shift for j in range(2)]
            anchors.append({'s':s,'p':p,'in':p[:],'out':p[:]})
        anchors[-1]['p']=anchors[0]['p'][:]
        for a,b in zip(anchors,anchors[1:]):
            d=[(b['p'][j]-a['p'][j])/3 for j in range(2)]
            a['out']=[a['p'][j]+d[j] for j in range(2)]
            b['in']=[b['p'][j]-d[j] for j in range(2)]
        doc={'version':1,'controls':[],'beziers':[{'run':idx,'anchors':anchors}]}
        with self.assertRaisesRegex(ValueError,'MC シケイン'):
            server.validate_routes(doc)

    def test_inactive_gravel_does_not_reject_a_curve(self):
        try:
            import numpy as np
        except ImportError:
            self.skipTest('NumPy is required for mesh generation')
        z=np.zeros((2,5))
        bounds={s:(np.array([1.,1.]),np.array([2.,2.])) for s in (-1,1)}
        gravel={s:(np.array([0.,1.]),np.array([2.,2.5]),np.array([2.01,3.])) for s in (-1,1)}
        gaps={s:np.array([2.06,4.]) for s in (-1,1)}
        profiles={(layer,s):z.copy() for layer in ('asphalt','kerb','terrain') for s in (-1,1)}
        _,result=adjust_editor_verges(bounds,gravel,gaps,np.array([8.,8.]),profiles)
        self.assertAlmostEqual(result[1][2][1],3.)

    def test_local_bend_controls_displacement_and_curvature_independently(self):
        c=dict(id='bend',mode='bend',layer='wall',route='main',side=1,station=2,
               radius=15,lateral=.4,curvature=.02,follow=True)
        a=Adjustments({'version':1,'controls':[c]})
        def value(s,layer='wall'):
            return a.profile(layer,1,[s])[0][0]
        self.assertAlmostEqual(value(2),.4)
        self.assertAlmostEqual(value(2045),value(0))  # wrapped station
        self.assertAlmostEqual(value(17),0)
        self.assertAlmostEqual(value(17.01),0)
        h=.0001
        self.assertAlmostEqual((value(2+h)-value(2-h))/(2*h),0,places=7)
        self.assertAlmostEqual((value(2+h)-2*value(2)+value(2-h))/h**2,.02,places=5)
        self.assertAlmostEqual(value(8,'fence'),value(8))
        b=Adjustments({'version':1,'controls':[dict(c,follow=False)]})
        self.assertEqual(b.profile('fence',1,[8])[0],[0]*5)
        # Both the displacement and curvature basis vanish to second order at the edge.
        self.assertEqual(bend_basis(15,15),(0.,0.))
        self.assertLess(abs(bend_basis(15-h,15)[0]),1e-10)
        with self.assertRaises(ValueError): validate({'version':1,'controls':[dict(c,curvature=.3)]})
        with self.assertRaises(ValueError): validate({'version':1,'controls':[dict(c,radius=1)]})
        saved=validate({'version':1,'controls':[c]})['controls'][0]
        self.assertEqual(validate({'version':1,'controls':[dict(saved,radius=2)]})['controls'][0]['radius'],2)

    def test_connected_spline_uses_both_endpoint_handles(self):
        c=dict(id='s',mode='spline',layer='wall',route='main',side=1,station=25,
               radius=25,lateral=1,tangent=.1,inHandle=8,outHandle=5,follow=True)
        a=Adjustments({'version':1,'controls':[c]})
        # At t=1/2, x is the weighted mean of the four station coordinates.
        x=(25+3*(25+5)+3*(50-25/3)+50)/8
        self.assertAlmostEqual(a.profile('wall',1,[x])[0][0],.6875)
        b=Adjustments({'version':1,'controls':[dict(c,outHandle=10)]})
        self.assertAlmostEqual(a.profile('wall',1,[12])[0][0],b.profile('wall',1,[12])[0][0])
        self.assertNotAlmostEqual(a.profile('wall',1,[36])[0][0],b.profile('wall',1,[36])[0][0])
        self.assertAlmostEqual(a.profile('wall',1,[25])[0][0],1)
        self.assertAlmostEqual(a.profile('fence',1,[x])[0][0],.6875)
        with self.assertRaises(ValueError):
            Adjustments({'version':1,'controls':[dict(c,outHandle=26)]}).profile('wall',1,[30])

    def test_bezier_handles_change_only_their_side(self):
        r=30
        for d in (-29,-15,-1,0,1,15,29):
            w,g=bezier_basis(d,r,10,10)
            self.assertAlmostEqual(w,weight(d,r),places=9)
            self.assertAlmostEqual(g,d*(1-abs(d)/r)**2,places=9)
        left=bezier_basis(-12,r,10,10)
        self.assertEqual(left,bezier_basis(-12,r,10,18))
        self.assertNotAlmostEqual(bezier_basis(12,r,10,10)[0],bezier_basis(12,r,10,18)[0],places=4)
        self.assertEqual(bezier_basis(30,r,10,18),(0.,0.))
        # The handle ordinate is v + h*slope in station/displacement space.
        w,g=bezier_basis(.0001,r,10,18)
        self.assertAlmostEqual(g/.0001,1,places=4)
        self.assertAlmostEqual((w-1)/.0001,0,places=4)

    def test_tangent_changes_shape_without_moving_anchor(self):
        edits=Adjustments({'version':1,'controls':[dict(id='t',layer='wall',route='main',side=1,
            station=2,radius=30,tangent=.2,elevationTangent=-.1,follow=True)]})
        values=edits.profile('wall',1,[2,17,2045,32])
        self.assertEqual(values[0],[0]*5)
        self.assertAlmostEqual(values[1][0],.75)
        self.assertAlmostEqual(values[1][1],-.375)
        self.assertLess(values[2][0],0)  # signed distance across the start line
        self.assertEqual(values[3],[0]*5)
        self.assertEqual(edits.profile('fence',1,[17])[0][:2],values[1][:2])
        with self.assertRaises(ValueError):
            validate({'version':1,'controls':[dict(id='x',layer='wall',side=1,tangent=4)]})

    def test_hermite_and_wrapping(self):
        self.assertEqual(weight(0, 15), 1)
        self.assertEqual(weight(15, 15), 0)
        self.assertAlmostEqual(weight(7.5, 15), .5)
        edits=Adjustments({'version':1,'controls':[
            dict(id='a',layer='wall',route='main',side=1,station=2,radius=10,
                 lateral=.4,elevation=.1,height=.2,follow=True)]})
        wall=edits.profile('wall',1,[2,2044,50])
        fence=edits.profile('fence',1,[2,2044,50])
        self.assertAlmostEqual(wall[0][0],.4)
        self.assertGreater(wall[1][0],0)
        self.assertEqual(wall[2],[0]*5)
        self.assertEqual(fence[0][:2],wall[0][:2])
        self.assertEqual(fence[0][2],0)
        self.assertEqual(edits.profile('wall',-1,[2])[0],[0]*5)

    def test_invalid_and_overlapping_intervals(self):
        with self.assertRaises(ValueError):
            validate({'version':1,'controls':[dict(id='x',layer='wall',side=1,station=2,radius=0)]})
        doc=validate({'version':1,'controls':[],'ranges':{'kerb:1:10:20':{'start':10,'end':25}}})
        catalog={'kerb:1:10:20':dict(layer='kerb',route='main',side=1,start=10,end=20),
                 'kerb:1:22:30':dict(layer='kerb',route='main',side=1,start=22,end=30)}
        with self.assertRaises(ValueError):
            validate_placements(doc,catalog,{'main':2045})

    def test_real_catalog(self):
        self.assertEqual(server.validate_routes({'version':1,'controls':[]})['ranges'],{})
        good={'version':1,'controls':[],'ranges':{'kerb:-1:299:361':{'start':297,'end':365}}}
        self.assertEqual(server.validate_routes(good)['ranges'],good['ranges'])
        with self.assertRaises(ValueError):
            server.validate_routes({'version':1,'controls':[],'ranges':{'unknown':{'start':1,'end':2}}})

    def test_install_keeps_backup_and_invalidates_cache(self):
        with tempfile.TemporaryDirectory() as folder:
            root=Path(folder); stage=root/'stage'; asset=root/'asset'
            stage.mkdir();asset.mkdir()
            for name in ('Tsukuba.obj','Tsukuba.mtl'):
                (stage/name).write_text('new');(asset/name).write_text('old')
            (asset/'Tsukuba.objbin').write_bytes(b'cache')
            with patch.object(generate,'ROOT',root),patch.object(generate,'STAGE',stage),patch.object(generate,'ASSET',asset):
                generate.install()
            self.assertEqual((asset/'Tsukuba.obj').read_text(),'new')
            self.assertFalse((asset/'Tsukuba.objbin').exists())
            backup=next((root/'.codex-debug'/'course-backups').iterdir())
            self.assertEqual((backup/'Tsukuba.obj').read_text(),'old')
            self.assertEqual((backup/'Tsukuba.objbin').read_bytes(),b'cache')


class HttpTests(unittest.TestCase):
    def test_apply_requires_saved_revision_and_requests_backup_install(self):
        with tempfile.TemporaryDirectory() as folder:
            root=Path(folder)
            with patch.object(server,'DEFAULT_FILE',root/'edits.json'), \
                 patch.object(server,'LOG',root/'generation.log'), \
                 patch.object(server,'SNAPSHOT',root/'snapshot.json'), \
                 patch.object(server,'PROCESS',None), patch.object(server,'PROCESS_MODE','preview'), \
                 patch.object(server.subprocess,'Popen',return_value=MagicMock()) as launch:
                http=server.ThreadingHTTPServer(('127.0.0.1',0),server.Handler)
                http.aerial=root/'missing.jpg'
                thread=threading.Thread(target=http.serve_forever,daemon=True);thread.start()
                base=f'http://127.0.0.1:{http.server_port}'
                try:
                    state=json.load(urlopen(base+'/api/state'))
                    def apply(revision):
                        return urlopen(Request(base+'/api/apply',json.dumps({'revision':revision}).encode(),
                            headers={'Content-Type':'application/json','X-Editor-Token':state['token']},method='POST'))
                    with self.assertRaises(HTTPError): apply('stale')
                    self.assertEqual(json.load(apply(state['revision']))['mode'],'apply')
                    self.assertIn('--apply',launch.call_args.args[0])
                    snapshot=Path(launch.call_args.args[0][3])
                    self.assertTrue(snapshot.is_file())
                finally:
                    http.shutdown();http.server_close();thread.join()

    @unittest.skipUnless(os.name=='nt' and shutil.which('powershell.exe'), 'Windows PowerShell required')
    def test_windows_powershell_launcher_syntax(self):
        root=Path(__file__).resolve().parents[2]
        command=('$tokens=$null; $errors=$null; '
                 '[System.Management.Automation.Language.Parser]::ParseFile('
                 '$env:COURSE_LAUNCHER,[ref]$tokens,[ref]$errors) | Out-Null; '
                 'if ($errors.Count) { $errors | Out-String | Write-Output; exit 1 }')
        result=subprocess.run(['powershell.exe','-NoProfile','-NonInteractive','-Command',command],
            env=dict(os.environ,COURSE_LAUNCHER=str(root/'CourseEditor'/'Start.ps1')),
            capture_output=True,timeout=15,creationflags=getattr(subprocess,'CREATE_NO_WINDOW',0))
        self.assertEqual(result.returncode,0,result.stdout+result.stderr)

    def test_server_process(self):
        root=Path(__file__).resolve().parents[2]
        process=subprocess.Popen([sys.executable,str(root/'CourseEditor'/'server.py'),'--port','0'],
            cwd=root,stdout=subprocess.PIPE,stderr=subprocess.DEVNULL,text=True,encoding='utf8',
            creationflags=getattr(subprocess,'CREATE_NO_WINDOW',0))
        try:
            url=process.stdout.readline().strip().split(' ')[-1]
            self.assertTrue(url.startswith('http://127.0.0.1:'))
            with urlopen(url,timeout=10) as response:
                self.assertIn('筑波 コース微調整',response.read().decode('utf8'))
            with urlopen(url+'baseline.json',timeout=10) as response:
                self.assertEqual(json.load(response)['routes']['main']['length'],2045)
        finally:
            process.terminate();process.wait(timeout=10);process.stdout.close()

    def test_save_and_conflict(self):
        with tempfile.TemporaryDirectory() as folder, patch.object(server,'DEFAULT_FILE',Path(folder)/'edits.json'):
            http=server.ThreadingHTTPServer(('127.0.0.1',0),server.Handler)
            http.aerial=Path(folder)/'missing.jpg'
            thread=threading.Thread(target=http.serve_forever,daemon=True)
            thread.start()
            base=f'http://127.0.0.1:{http.server_port}'
            try:
                state=json.load(urlopen(base+'/api/state'))
                body=json.dumps({'revision':state['revision'],'document':{
                    'version':1,'controls':[dict(id='x',layer='asphalt',route='main',side=1,
                                                station=250,radius=15,lateral=.2)],'ranges':{}}}).encode()
                def post(token):
                    return urlopen(Request(base+'/api/edits',body,headers={
                        'Content-Type':'application/json','X-Editor-Token':token},method='POST'))
                with self.assertRaises(HTTPError) as forbidden: post('wrong')
                self.assertEqual(forbidden.exception.code,403)
                saved=json.load(post(state['token']))
                self.assertEqual(saved['document']['controls'][0]['lateral'],.2)
                with self.assertRaises(HTTPError) as conflict: post(state['token'])
                self.assertEqual(conflict.exception.code,409)
            finally:
                http.shutdown();http.server_close();thread.join()


if __name__=='__main__':
    unittest.main()
