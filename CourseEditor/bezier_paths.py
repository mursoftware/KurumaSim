"""Cartesian cubic Bézier paths, stored in the registered aerial image coordinates.

The image registration is a similarity transform, so cubic curves in image
coordinates are also cubic curves in the simulator's horizontal plane.
"""
from functools import lru_cache
import bisect
import json
import math
from pathlib import Path


@lru_cache(maxsize=1)
def baseline():
    return json.loads((Path(__file__).parent/'baseline.json').read_text(encoding='utf8'))


def reference(run):
    return (run['layer'] in ('asphalt','wall','sponge','fence','screen') or
            (run['layer']=='terrain' and run['route']=='main' and run['part']=='gravel-inner')) and not (
                run['layer']=='asphalt' and run['route']=='mc' and run['part']!='inner')


def cubic(p0,p1,p2,p3,t):
    q=1-t
    return [q**3*a+3*q*q*t*b+3*q*t*t*c+t**3*d for a,b,c,d in zip(p0,p1,p2,p3)]


def cross(a,b):
    return a[0]*b[1]-a[1]*b[0]


def sub(a,b):
    return [a[0]-b[0],a[1]-b[1]]


def dot(a,b):
    return a[0]*b[0]+a[1]*b[1]


def base_point(run,s):
    pts=run['points']
    i=max(0,min(len(pts)-2,bisect.bisect_right(pts,s,key=lambda p:p[0])-1))
    a,b=pts[i:i+2]; t=min(1.,max(0.,(s-a[0])/(b[0]-a[0] or 1)))
    return [a[1]+t*(b[1]-a[1]),a[2]+t*(b[2]-a[2])]


def normal(data,run,s):
    route=data['routes'][run['route']]; frames=route['frames']; n=len(frames)
    u=(s % route['length'])/route['length']*n if route['closed'] else min(1.,max(0.,s/route['length']))*(n-1)
    i=math.floor(u); t=u-i
    a,b=frames[i%n],frames[(i+1)%n] if route['closed'] else frames[min(i+1,n-1)]
    side=run['side'] if run['route']=='main' else 1
    return [(a[k]+(b[k]-a[k])*t)*side for k in (2,3)]


def monotone(data,run,a,b):
    """Each sample must cross the route's sections in station order."""
    prev=a['s'];end=b['s']
    for j in range(1,8):
        p=cubic(a['p'],a['out'],b['in'],b['p'],j/8)
        def f(s): return cross(sub(p,base_point(run,s)),normal(data,run,s))
        lo,hi=a['s'],end;f0,f1=f(lo),f(hi)
        if f0*f1>0: return False
        for _ in range(24):
            s=(lo+hi)/2
            if (f(s)>0)==(f0>0): lo=s
            else: hi=s
        s=(lo+hi)/2
        if s<=prev+1e-5 or s>=end-1e-5: return False
        prev=s
    return True


def validate(paths):
    if not isinstance(paths,list) or len(paths)>300: raise ValueError('Invalid Bézier paths')
    data=baseline(); runs=data['runs']; result=[]; seen=set(); total=0
    def point(p):
        if not isinstance(p,list) or len(p)!=2 or any(type(v) not in (int,float) or not math.isfinite(v) or abs(v)>100000 for v in p):
            raise ValueError('Invalid Bézier point')
        return [float(v) for v in p]
    for path in paths:
        if not isinstance(path,dict) or type(path.get('run')) is not int: raise ValueError('Invalid Bézier reference')
        idx=path['run']
        if idx<0 or idx>=len(runs) or idx in seen or not reference(runs[idx]): raise ValueError('Invalid or duplicate Bézier reference')
        seen.add(idx); run=runs[idx]; lo,hi=run['points'][0][0],run['points'][-1][0]
        anchors=path.get('anchors')
        if not isinstance(anchors,list) or not 2<=len(anchors)<=2000: raise ValueError('Invalid Bézier anchors')
        total+=len(anchors)
        if total>10000: raise ValueError('Too many Bézier anchors')
        clean=[]
        for a in anchors:
            if not isinstance(a,dict) or type(a.get('s')) not in (int,float) or not math.isfinite(a['s']): raise ValueError('Invalid Bézier station')
            s=float(a['s'])
            if not lo-1e-6<=s<=hi+1e-6 or (clean and s-clean[-1]['s']<.01): raise ValueError('Unordered Bézier stations')
            p=point(a.get('p')); n=normal(data,run,s); origin=base_point(run,s)
            if abs(cross(sub(p,origin),n))/max(1e-9,math.hypot(*n))>.05:
                raise ValueError('Bézier anchor is outside its cross-section')
            clean.append(dict(s=s,p=p,**{'in':point(a.get('in')),'out':point(a.get('out'))}))
        if abs(clean[0]['s']-lo)>1e-5 or abs(clean[-1]['s']-hi)>1e-5: raise ValueError('Bézier path must cover its reference run')
        for a,b in zip(clean,clean[1:]):
            chord=sub(b['p'],a['p']); norm=dot(chord,chord)
            if norm<1e-8: raise ValueError('Degenerate Bézier segment')
            u=dot(sub(a['out'],a['p']),chord)/norm
            v=dot(sub(b['in'],a['p']),chord)/norm
            if u < -1e-5 or v > 1.00001 or u>v+1e-5: raise ValueError('Bézier handles reverse along the segment')
            if not monotone(data,run,a,b): raise ValueError('Bézier path reverses across route sections')
        if run['route']=='main' and abs(hi-lo-data['routes']['main']['length'])<1e-5:
            if math.dist(clean[0]['p'],clean[-1]['p'])>.05: raise ValueError('Closed Bézier path must join')
        result.append(dict(run=idx,anchors=clean,follow=bool(path.get('follow',True))))
    return result


class Paths:
    def __init__(self,paths):
        self.data=baseline() if paths else None
        self.groups={}
        for path in paths:
            run=self.data['runs'][path['run']]
            key=(run['layer'],run['route'],run['side'])
            self.groups.setdefault(key,[]).append((run,path,[a['s'] for a in path['anchors']]))

    def find(self,layer,route,side,s):
        for run,path,stations in self.groups.get((layer,route,side),[]):
            lo,hi=stations[0],stations[-1]
            if route=='main':
                length=self.data['routes'][route]['length']; s=(s-lo)%length+lo
            if lo-1e-6<=s<=hi+1e-6: return run,path,stations,min(hi,max(lo,s))
        return None

    def offset(self,found):
        run,path,stations,s=found; anchors=path['anchors']
        i=max(0,min(len(anchors)-2,bisect.bisect_right(stations,s)-1))
        a,b=anchors[i:i+2]; origin=base_point(run,s); n=normal(self.data,run,s)
        def at(t): return cubic(a['p'],a['out'],b['in'],b['p'],t)
        f0=cross(sub(a['p'],origin),n); f1=cross(sub(b['p'],origin),n)
        if abs(f0)<1e-8: p=a['p']
        elif abs(f1)<1e-8: p=b['p']
        else:
            fa=cross(sub(a['out'],origin),n); fb=cross(sub(b['in'],origin),n)
            lo,hi=0.,1.; t=min(1.,max(0.,f0/(f0-f1)))
            for _ in range(24):
                q=1-t; f=q**3*f0+3*q*q*t*fa+3*q*t*t*fb+t**3*f1
                if abs(f)<1e-9: break
                if (f>0)==(f0>0): lo=t
                else: hi=t
                d=3*(q*q*(fa-f0)+2*q*t*(fb-fa)+t*t*(f1-fb))
                candidate=t-f/d if abs(d)>1e-12 else -1
                t=candidate if lo<candidate<hi else (lo+hi)/2
            p=at(t)
        return dot(sub(p,origin),n)/max(1e-12,dot(n,n))
