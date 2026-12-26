"""Export editor geometry from the same unmodified Tsukuba generator.

Requires the generator's NumPy and Pillow dependencies. The editor itself can
use the exported file without those dependencies.
"""
import argparse
import json
import os
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(ROOT))


def export():
    from CourseEditor.install_hooks import ensure_hooks
    ensure_hooks()
    os.environ['KURUMA_COURSE_BASELINE'] = '1'
    os.environ.setdefault('OPENBLAS_NUM_THREADS', '1')
    from Tools import Tsukuba as q
    import numpy as np

    reg = json.loads((HERE/'registration.json').read_text(encoding='utf8'))
    c, o = (complex(*v) for v in reg['transform'])
    origin = complex(q.model_origin[0], q.model_origin[2])

    def photo(x, z):
        p = c*(complex(float(x), float(z))-origin)+o
        return round(p.real, 3), round(p.imag, 3)

    def vector(x, z):
        p = c*complex(float(x), float(z))
        return round(p.real, 5), round(p.imag, 5)

    def frame(k):
        k %= q.L
        return [*photo(*q.center[k]), *vector(*q.lateral[k])]

    routes = {'main': {'length': q.L, 'closed': True,
                       'frames': [frame(k) for k in range(q.L)]}}
    pit_length = (q.pit_exit-q.join_start) % q.L
    routes['pit'] = {'length': pit_length, 'closed': False,
                     'frames': [frame(q.join_start+k) for k in range(pit_length+1)]}
    routes['mc'] = {'length': q.mc_hi-q.mc_lo, 'closed': False,
                    'frames': [frame(q.mc_lo+k) for k in range(q.mc_hi-q.mc_lo+1)]}
    runs, catalog, templates = [], {}, {}

    def point(k, r, lift=0):
        p = q.pos(k, r, lift)
        return [*photo(p[0], p[2]), round(float(p[1]), 4)]

    def add(layer, route, side, part, start, end, fn, height=0):
        if end <= start:
            return
        stations = list(range(int(start), int(end), 2)) + [int(end)]
        points = [[k, *fn(k % q.L if route == 'main' else k)] for k in stations]
        run=dict(layer=layer, route=route, side=side, part=part, height=height, points=points)
        if (route=='main' and layer in ('kerb','sponge','wall','fence','screen')) or (route=='mc' and layer=='kerb'):
            kind='mc-kerb' if route=='mc' else layer
            key=f'{kind}:{side}:{int(start)}:{int(end)}'
            run['rangeKey']=key
            catalog[key]=dict(layer=layer,route=route,side=side,start=int(start),end=int(end))
        runs.append(run)

    def verge(k, side, r):
        return point(k, side*r, q.verge_lift(k, side*r))

    def wall_radius(k, side):
        gap = q.left[k] if side < 0 else q.rightgap[k]
        return q.width[k]+gap+(q.pit_depth[k] if side > 0 and
                               (k >= q.join_start or k < q.pit_exit) else 0)

    def contiguous(mask):
        a = None
        for k, active in enumerate([*mask, False]):
            if active and a is None:
                a = k
            elif not active and a is not None:
                yield a, k
                a = None

    for side in (-1, 1):
        add('asphalt', 'main', side, 'edge', 0, q.L,
            lambda k, d=side: point(k, d*q.road_width[d][k]))
        for a, b in q.kerbs[side]:
            for index, part in ((0, 'inner'), (1, 'outer')):
                add('kerb', 'main', side, part, a, b,
                    lambda k, d=side, n=index: verge(k, d, q.width[k]+q.curb_bounds[d][n][k]), .08)
        gap = q.left if side < 0 else q.rightgap
        add('terrain', 'main', side, 'outer', 0, q.L,
            lambda k, d=side, g=gap: verge(k, d, q.width[k]+g[k]))
        active, lo, hi = q.gravel[side]
        for a, b in contiguous(active > 0):
            for values, part in ((lo, 'gravel-inner'), (hi, 'gravel-outer')):
                add('terrain', 'main', side, part, a, b,
                    lambda k, d=side, v=values: verge(k, d, q.width[k]+v[k]))
        for a, b in q.CUSHION_RUNS[side]:
            add('sponge', 'main', side, 'row', a, b,
                lambda k, d=side: point(k, d*(wall_radius(k, d)-.45)), .94)
        wall_mask = [q.has_barrier(side, k) and
                     not (side > 0 and (q.exit_start <= k < q.exit_end or q.join_start <= k < q.join_end)) and
                     not (side < 0 and q.GATE_LO <= k < q.GATE_HI) for k in range(q.L)]
        for a, b in contiguous(wall_mask):
            add('wall', 'main', side, 'rail', a, b,
                lambda k, d=side: point(k % q.L, d*wall_radius(k % q.L, d)), 1.)
        for a, b, h, kick in q.FENCE_RUNS[side]:
            add('fence', 'main', side, 'mesh', a, b,
                lambda k, d=side: point(k % q.L, d*(q.width[k % q.L]+
                  (q.left[k % q.L] if d < 0 else q.rightgap[k % q.L])+
                  (q.pit_depth[k % q.L] if d > 0 and k % q.L < q.pit_exit else 0)-.21)), h+kick)
    screen_runs = [(160,190,3.85),(195,299,4.13),(881,1124,2.13),
                   (1144,1240,3.95),(1243,1272,3.28),(1304,1524,2.69)]
    for a, b, h in screen_runs:
        add('screen', 'main', -1, 'panel', a, b,
            lambda k: point(k, -(wall_radius(k, -1)+.13)), h)

    for part, values in (('inner', q.mc_inner+q.mc_inner_line), ('outer', q.mc_lip)):
        add('asphalt', 'mc', 0, part, 0, q.mc_hi-q.mc_lo,
            lambda k, v=values: point(k+q.mc_lo, v[k+q.mc_lo]))
    for a, b in (*q.mc_outer_kerbs, q.mc_inner_kerb):
        inner = (a, b) == q.mc_inner_kerb
        add('kerb', 'mc', 0, 'inner' if inner else 'outer', a-q.mc_lo, b-q.mc_lo,
            lambda k, v=(q.mc_inner if inner else q.mc_outer): point(k+q.mc_lo, v[k+q.mc_lo]), .055)
    add('terrain', 'mc', 0, 'island', max(0,907-q.mc_lo), min(q.mc_hi-q.mc_lo,946-q.mc_lo),
        lambda k: point(k+q.mc_lo, q.mc_inner[k+q.mc_lo]-q.mc_inner_band[k+q.mc_lo]))
    add('asphalt', 'pit', 0, 'outer', 0, pit_length,
        lambda k: point((q.join_start+k) % q.L,
                        q.width[(q.join_start+k) % q.L]+q.rightgap[(q.join_start+k) % q.L]+
                        q.pit_depth[(q.join_start+k) % q.L]))

    for route, knots, change in (('service-rail',q.SERVICE_RAIL,None),('mc-rail',q.MC_RAIL,11)):
        xz, _ = q.trace_rail(knots, change)
        # Rail heights are only used for the schematic cross-section. The
        # generator samples the exact site surface when building the rail.
        nearest = np.argmin(np.sum((xz[:,None,:]-q.center[None,:,:])**2,axis=2),axis=1)
        ground = np.array([q.pos(int(k))[1] for k in nearest])
        distance = np.r_[0, np.cumsum(np.linalg.norm(np.diff(xz,axis=0),axis=1))]
        along = np.gradient(xz,axis=0)
        normal = np.column_stack([-along[:,1],along[:,0]])
        normal /= np.linalg.norm(normal,axis=1)[:,None]
        length = float(distance[-1])
        n = max(1, int(round(length)))
        stations = np.linspace(0,length,n+1)
        frames = []
        pts = []
        for j, d in enumerate(stations):
            x,z = (np.interp(d,distance,v) for v in xz.T)
            nx,nz = (np.interp(d,distance,v) for v in normal.T)
            norm = (nx*nx+nz*nz)**.5
            nx,nz = nx/norm,nz/norm
            px,py = photo(x,z)
            frames.append([px,py,*vector(nx,nz)])
            pts.append([round(float(d),4),px,py,round(float(np.interp(d,distance,ground)),4)])
        routes[route] = {'length': length, 'closed': False, 'frames': frames}
        runs.append(dict(layer='wall',route=route,side=0,part='rail',height=.89,points=pts))

    # Full-length guide curves allow an existing installation to be extended.
    for side in (-1,1):
        def guide(key,fn,length=q.L):
            stations=list(range(0,int(length),2))+[int(length)]
            templates[key]=[[k,*fn(k % q.L if length==q.L else k)] for k in stations]
        for part,index in (('inner',0),('outer',1)):
            guide(f'main:kerb:{side}:{part}',
                  lambda k,d=side,n=index: verge(k,d,q.width[k]+q.curb_bounds[d][n][k]))
        guide(f'main:wall:{side}:rail',lambda k,d=side: point(k,d*wall_radius(k,d)))
        guide(f'main:sponge:{side}:row',lambda k,d=side: point(k,d*(wall_radius(k,d)-.45)))
        guide(f'main:fence:{side}:mesh',lambda k,d=side: point(k,d*(q.width[k]+
              (q.left[k] if d<0 else q.rightgap[k])+(q.pit_depth[k] if d>0 and k<q.pit_exit else 0)-.21)))
    guide('main:screen:-1:panel',lambda k: point(k,-(wall_radius(k,-1)+.13)))
    for part,values in (('inner',q.mc_inner),('outer',q.mc_outer)):
        guide(f'mc:kerb:0:{part}',lambda k,v=values: point(k+q.mc_lo,v[k+q.mc_lo]),q.mc_hi-q.mc_lo)

    def section(k):
        result = [[0, round(float(q.pos(k)[1]),4), 'center']]
        for side in (-1,1):
            gap = q.left if side < 0 else q.rightgap
            inner,outer = q.curb_bounds[side]
            _,lo,hi = q.gravel[side]
            radii = [(q.road_width[side][k], 'road-edge'),
                     (q.width[k]+inner[k], 'kerb-inner'),
                     (q.width[k]+(inner[k]+outer[k])/2, 'kerb-peak'),
                     (q.width[k]+outer[k], 'kerb-outer'),
                     (q.width[k]+lo[k], 'gravel-inner'),(q.width[k]+hi[k], 'gravel-outer'),
                     (q.width[k]+gap[k], 'wall')]
            if side > 0 and (k>=q.join_start or k<q.pit_exit):
                radii.append((q.width[k]+gap[k]+q.pit_depth[k], 'pit-outer'))
            for r,tag in radii:
                y=q.pos(k,side*r,q.verge_lift(k,side*r))[1]
                if tag=='kerb-peak' and any(a<=k<b for a,b in q.kerbs[side]): y+=.075
                result.append([round(float(side*r),4),round(float(y),4),tag])
        return result

    sections = [section(k) for k in range(q.L)]
    mc_sections=[]
    for k in range(q.mc_lo,q.mc_hi+1):
        a,b=q.mc_inner[k],q.mc_outer[k]
        lip=q.mc_lip[k]
        radii=[q.mc_main[k],q.mc_main[k]+min(.16,q.mc_inner_band[k]),
               a-q.mc_inner_band[k],a,a+q.mc_inner_line[k],
               (a+q.mc_inner_line[k]+lip)/2,lip,lip+q.mc_edge_line[k],b,q.width[k]+q.rightgap[k]]
        tags=['road-edge','mc-line','mc-island','mc-inner','mc-inner-line','mc-road',
              'mc-lip','mc-outer-line','mc-outer','wall']
        levels=q.chicane_levels(k)
        row=[[0,round(float(q.pos(k)[1]),4),'center']]
        row += [p for p in sections[k] if p[0]<0]
        row += [[round(float(r),4),round(float(q.pos(k,r,y)[1]),4),tag]
                for r,y,tag in zip(radii,levels,tags)]
        mc_sections.append(row)
    return {'version':1,'routes':routes,'runs':runs,'sections':sections,'mcSections':mc_sections,
            'rangeCatalog':catalog,'templates':templates,
            'pitStart':q.join_start,'mcStart':q.mc_lo}


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output',type=Path,default=HERE/'baseline.json')
    args=parser.parse_args()
    data=export()
    args.output.write_text(json.dumps(data,ensure_ascii=False,separators=(',',':')),encoding='utf8')
    print(f'{args.output}: {len(data["runs"])} runs')


if __name__=='__main__':
    main()
