"""Station/offset cubic Beziers used by both the editor and mesh generator.

Unedited stations are fixed zero knots every 25 m. Explicit knots replace or
split those segments. Handles are distances along the station axis.
"""
from bisect import bisect_right
import math

SPACING = 25.
VALUES = ('lateral','elevation','height','width','soil')
SLOPES = ('tangent','elevationTangent','heightTangent','widthTangent','soilTangent')


def make_nodes(controls, length, closed):
    end = length if closed else max(0., length-1e-6)
    stations = [i*SPACING for i in range(math.ceil(end/SPACING))]
    if not closed:
        stations.append(end)
    removed={c['originGrid'] for c in controls if c.get('originGrid') is not None}
    if len(removed)!=sum(c.get('originGrid') is not None for c in controls):
        raise ValueError('Duplicate original spline grid station')
    if not closed and 0 in removed:
        raise ValueError('The start of an open spline cannot be moved')
    nodes = {s: {'station':s, 'values':[0.]*7, 'slopes':[0.]*7,
                 'inHandle':None, 'outHandle':None, 'control':None} for s in stations}
    for s in removed: nodes.pop(s,None)
    for c in controls:
        s = c['station']
        if not closed and abs(s-end)<1e-5: s=end
        near = round(s/SPACING)*SPACING
        if abs(s-near)<1e-5 and near in nodes: s=near
        if s in nodes and nodes[s]['control'] is not None:
            raise ValueError('Duplicate spline station')
        values=[c[k] for k in VALUES]
        slopes=[c[k] for k in SLOPES]
        fv=c.get('followValues')
        fs=c.get('followSlopes')
        values += fv if fv is not None else (values[:2] if c['follow'] else [0.,0.])
        slopes += fs if fs is not None else (slopes[:2] if c['follow'] else [0.,0.])
        nodes[s]={'station':s,'values':values,'slopes':slopes,'inHandle':c.get('inHandle'),
                  'outHandle':c.get('outHandle'),'control':c}
    result=sorted(nodes.values(),key=lambda n:n['station'])
    for i,node in enumerate(result):
        prev=result[i-1] if i else (result[-1] if closed else None)
        nxt=result[(i+1)%len(result)] if i+1<len(result) or closed else None
        left=(node['station']-prev['station']) % length if prev else 0.
        right=(nxt['station']-node['station']) % length if nxt else 0.
        if node['inHandle'] is None: node['inHandle']=left/3
        if node['outHandle'] is None: node['outHandle']=right/3
        if node['inHandle']>left+1e-5 or node['outHandle']>right+1e-5:
            raise ValueError('Spline handle exceeds its segment')
    for i in range(len(result) if closed else len(result)-1):
        a,b=result[i],result[(i+1)%len(result)]
        gap=(b['station']-a['station']) % length
        if a['outHandle']+b['inHandle']>gap+1e-5:
            raise ValueError('Spline handles overlap in station')
    return result


def parameter(x, h0, h1, gap):
    if gap<=0: return 0.
    u=min(1.,max(0.,x/gap)); a=h0/gap; b=1-h1/gap
    if abs(a-1/3)<1e-12 and abs(b-2/3)<1e-12: return u
    lo,hi,t=0.,1.,u
    for _ in range(32):
        q=1-t
        value=3*q*q*t*a+3*q*t*t*b+t*t*t
        if abs(value-u)<1e-12: break
        if value<u: lo=t
        else: hi=t
        derivative=3*q*q*a+6*q*t*(b-a)+3*t*t*(1-b)
        candidate=t-(value-u)/derivative if derivative>1e-12 else -1
        t=candidate if lo<candidate<hi else (lo+hi)/2
    return t


def evaluate(nodes, stations, station, length, closed):
    s=station % length if closed else min(nodes[-1]['station'],max(nodes[0]['station'],station))
    i=bisect_right(stations,s)-1
    if i<0: i=len(nodes)-1
    a=nodes[i];b=nodes[(i+1)%len(nodes)]
    x0=a['station'];x1=b['station']
    if x1<=x0:
        if not closed: return a['values'][:]
        x1+=length
        if s<x0: s+=length
    gap=x1-x0
    t=parameter(s-x0,a['outHandle'],b['inHandle'],gap);q=1-t
    b0,b1,b2,b3=q*q*q,3*q*q*t,3*q*t*t,t*t*t
    return [b0*v0+b1*(v0+a['outHandle']*m0)+b2*(v1-b['inHandle']*m1)+b3*v1
            for v0,m0,v1,m1 in zip(a['values'],a['slopes'],b['values'],b['slopes'])]
