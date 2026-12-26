"""Portable adjustment format and compact cubic Hermite influence functions.

Distances are metres. Main-course stations wrap at the timing line. A control
point adds a displacement that reaches zero with zero slope at its radius.
"""
import json
import math
from pathlib import Path
from . import splines, bezier_paths

HERE = Path(__file__).resolve().parent
DEFAULT_FILE = HERE / 'adjustments.json'
LAYERS = ('asphalt', 'kerb', 'terrain', 'sponge', 'wall', 'fence', 'screen')
VALUES = ('lateral', 'elevation', 'height', 'width', 'soil')
LIMITS = (5., 2., 3., 4., 1.)
FACILITIES = ('sponge', 'fence', 'screen')


def validate(document, routes=None):
    if not isinstance(document, dict) or document.get('version') != 1:
        raise ValueError('Unsupported adjustment version')
    controls = document.get('controls')
    if not isinstance(controls, list) or len(controls) > 2000:
        raise ValueError('Invalid control list')
    ids = set()
    clean = []
    for c in controls:
        if not isinstance(c, dict) or c.get('layer') not in LAYERS:
            raise ValueError('Invalid layer')
        ident = c.get('id')
        if not isinstance(ident, str) or not ident or len(ident) > 100 or ident in ids:
            raise ValueError('Invalid or duplicate control id')
        ids.add(ident)
        route = c.get('route', 'main')
        side = c.get('side')
        if not isinstance(route, str) or (routes is not None and route not in routes):
            raise ValueError('Unknown route')
        if type(side) is not int or side not in ((-1, 1) if route == 'main' else (0,)):
            raise ValueError('Invalid side')
        def number(key, default, low, high):
            value = c.get(key, default)
            if type(value) not in (int, float) or not math.isfinite(value) or not low <= value <= high:
                raise ValueError('Invalid ' + key)
            return float(value)
        length = routes[route] if routes is not None else 100000.
        item = dict(id=ident, layer=c['layer'], route=route, side=side,
                    station=number('station', 0, 0, max(0, length-1e-7)),
                    radius=number('radius', 15, .5, 300), follow=bool(c.get('follow', True)))
        part = c.get('part', '')
        if not isinstance(part, str) or len(part) > 40:
            raise ValueError('Invalid curve part')
        item['part'] = part
        mode=c.get('mode','legacy')
        if mode not in ('legacy','spline','bend'):
            raise ValueError('Invalid curve mode')
        item['mode']=mode
        if mode=='bend':
            if not 2<=item['radius']<=100: raise ValueError('Invalid bend radius')
            item['curvature']=number('curvature',0,-.25,.25)
        for key, limit in zip(VALUES, LIMITS):
            item[key] = number(key, 0, -limit, limit)
        # Derivatives are metres of displacement per metre along the route.
        item['tangent'] = number('tangent', 0, -3, 3)
        item['elevationTangent'] = number('elevationTangent', 0, -1, 1)
        for key in ('inHandle', 'outHandle'):
            if mode=='bend':
                item[key]=item['radius']/3
            elif mode=='spline' and c.get(key) is None:
                item[key]=None
            elif mode=='spline':
                item[key]=number(key,0,0,100000)
            else:
                item[key] = number(key, item['radius']/3, item['radius']*.001, item['radius']*2/3)
        if mode=='spline':
            for key in splines.SLOPES[2:]: item[key]=number(key,0,-100,100)
            if c.get('originGrid') is not None:
                origin=number('originGrid',0,0,max(0.,length-1e-7))
                if origin % splines.SPACING != 0: raise ValueError('Invalid original spline grid station')
                item['originGrid']=origin
            for key in ('followValues','followSlopes'):
                if key in c:
                    v=c[key]
                    if not isinstance(v,list) or len(v)!=2 or any(type(x) not in (int,float) or not math.isfinite(x) or abs(x)>10000 for x in v):
                        raise ValueError('Invalid '+key)
                    item[key]=[float(x) for x in v]
        clean.append(item)
    ranges = document.get('ranges', {})
    if not isinstance(ranges, dict) or len(ranges) > 500:
        raise ValueError('Invalid range list')
    spans = {}
    for key, value in ranges.items():
        if (not isinstance(key, str) or len(key)>100 or not isinstance(value, dict) or
                type(value.get('start')) is not int or type(value.get('end')) is not int or
                not 0 <= value['start'] < value['end'] <= 100000):
            raise ValueError('Invalid placement range')
        spans[key] = {'start':value['start'], 'end':value['end']}
    paths=document.get('beziers',[])
    if not isinstance(paths,list): raise ValueError('Invalid Bézier paths')
    paths=bezier_paths.validate(paths) if paths else []
    return {'version': 1, 'controls': clean, 'ranges': spans, 'beziers':paths}


def weight(distance, radius):
    t = min(1., abs(distance)/radius)
    return 1.-t*t*(3.-2.*t)


def bend_basis(distance, radius):
    """C2 compact support for displacement and its second derivative at the center."""
    u=abs(distance)/radius
    if u>=1: return 0.,0.
    q=1-u
    return q**3*(1+3*u+6*u*u), .5*distance*distance*q**3


def bezier_basis(signed, radius, in_handle, out_handle):
    """Value and slope coefficients for a cubic Bezier support.

    The station handles lie at 0, h, 2r/3, r. Inverting the station
    coordinate lets each side have its own handle length. At h=r/3 this
    is exactly the original cubic Hermite basis.
    """
    distance = abs(signed)
    if distance >= radius:
        return 0., 0.
    h = out_handle if signed >= 0 else in_handle
    u = distance/radius
    if abs(h-radius/3) < 1e-10:
        t = u
    else:
        a = h/radius
        lo, hi, t = 0., 1., u
        for _ in range(24):
            q = 1.-t
            x = 3*q*q*t*a + 2*q*t*t + t*t*t
            if abs(x-u) < 1e-12:
                break
            if x < u: lo = t
            else: hi = t
            derivative = 3*q*q*a + 6*q*t*(2/3-a) + t*t
            candidate = t-(x-u)/derivative if derivative > 1e-12 else -1
            t = candidate if lo < candidate < hi else (lo+hi)/2
    q = 1.-t
    b1 = 3*q*q*t
    return q*q*q+b1, b1*h*(1 if signed >= 0 else -1)


def control_contribution(c, signed):
    w, g = bezier_basis(signed, c['radius'], c['inHandle'], c['outHandle'])
    row = [w*c[key] for key in VALUES]
    row[0] += g*c['tangent']
    row[1] += g*c['elevationTangent']
    return row


def validate_placements(document, catalog, routes):
    """Validate edits against the exported installation intervals."""
    for key in document['ranges']:
        if key not in catalog:
            raise ValueError('Unknown placement interval')
    groups = {}
    for key, meta in catalog.items():
        span = document['ranges'].get(key, meta)
        a,b = span['start'],span['end']
        length = routes[meta['route']]
        wrap = meta['route']=='main' and meta['layer']=='fence' and meta['end']>length
        if a<0 or a>=length or b>(2*length if wrap else length) or b-a>length:
            raise ValueError('Placement interval is outside its route')
        group = (meta['layer'],meta['route'],meta['side'])
        pieces = [(a,min(b,length))]
        if b>length:
            pieces.append((0,b-length))
        groups.setdefault(group,[]).extend(pieces)
    for pieces in groups.values():
        pieces.sort()
        if any(a[1]>b[0] for a,b in zip(pieces,pieces[1:])):
            raise ValueError('Placement intervals overlap')
    # Screens are generated on the wall boundary.
    walls=groups.get(('wall','main',-1),[])
    for a,b in groups.get(('screen','main',-1),[]):
        if not all(any(x<=k<y for x,y in walls) for k in range(a,b)):
            raise ValueError('Screen interval requires a wall underneath')
    return document


def validate_editor(document, catalog, routes):
    doc=validate(document,routes)
    allowed={'main':set(LAYERS),'pit':{'asphalt'},'mc':{'asphalt','kerb','terrain'},
             'service-rail':{'wall'},'mc-rail':{'wall'}}
    for c in doc['controls']:
        if c['layer'] not in allowed.get(c['route'],set()):
            raise ValueError('Layer is unavailable on this route')
    groups={}
    for c in doc['controls']:
        if c['mode']=='spline': groups.setdefault((c['layer'],c['route'],c['side']),[]).append(c)
    for (_,route,_),controls in groups.items():
        splines.make_nodes(controls,routes[route],route=='main')
    if any(bezier_paths.baseline()['runs'][p['run']]['layer']=='asphalt' and
           (bezier_paths.baseline()['runs'][p['run']]['route']=='mc' or
            (bezier_paths.baseline()['runs'][p['run']]['route']=='main' and
             bezier_paths.baseline()['runs'][p['run']]['side']==1)) for p in doc['beziers']):
        # The MC branch starts beside the main road, with very narrow strips.
        # Check the same cross-sections used by the mesh before accepting a save.
        data=bezier_paths.baseline(); n=routes['mc']; edits=Adjustments(doc)
        main=edits.profile('asphalt',1,range(int(data['mcStart']),int(data['mcStart'])+int(n)+1))
        asphalt=edits.profile('asphalt',0,range(int(n)+1),'mc',n)
        kerb=edits.profile('kerb',0,range(int(n)+1),'mc',n)
        for i,section in enumerate(data['mcSections']):
            r={tag:x for x,_,tag in section}
            t=min(1.,max(0.,min(i,n-i)/5)); fade=t*t*(3-2*t)
            band=r['mc-inner']-r['mc-island']+kerb[i][3]*fade
            gap=r['mc-island']+(asphalt[i][0]+kerb[i][0]-kerb[i][3])*fade-r['road-edge']-main[i][0]-min(.16,band)
            if gap<.002:
                raise ValueError(f'MC シケインの共有境界が交差します。距離 {i} m 付近の本コースまたは MC のベジェを調整してください')
    return validate_placements(doc,catalog,routes)


class Adjustments:
    def __init__(self, document=None):
        self.document = validate(document or {'version': 1, 'controls': []})
        self.controls = self.document['controls']
        self.ranges = self.document['ranges']
        self._spline_cache={}
        self.paths=bezier_paths.Paths(self.document['beziers'])

    @classmethod
    def load(cls, path=DEFAULT_FILE):
        path = Path(path)
        return cls(json.loads(path.read_text(encoding='utf-8'))) if path.exists() else cls()

    def profile(self, layer, side, stations, route='main', length=2045.):
        """Return rows in VALUES order. Wall translation can follow into equipment."""
        relevant = [c for c in self.controls if c['mode']=='legacy' and c['route'] == route and c['side'] == side
                    and (c['layer'] == layer or
                         (layer in FACILITIES and c['layer'] == 'wall' and c['follow']))]
        bends = [c for c in self.controls if c['mode']=='bend' and c['route']==route and c['side']==side
                 and (c['layer']==layer or (layer in FACILITIES and c['layer']=='wall' and c['follow']))]
        curves=[]
        for group in ([layer,'wall'] if layer in FACILITIES else [layer]):
            key=(group,route,side,length)
            if key not in self._spline_cache:
                cs=[c for c in self.controls if c['mode']=='spline' and c['layer']==group and c['route']==route and c['side']==side]
                ns=splines.make_nodes(cs,length,route=='main') if cs else []
                self._spline_cache[key]=(ns,[n['station'] for n in ns])
            ns,ss=self._spline_cache[key]
            if ns: curves.append((group,ns,ss))
        rows = []
        for station in stations:
            row = [0.] * len(VALUES)
            linked_lateral=0.
            for c in relevant:
                signed = station-c['station']
                if route == 'main':
                    signed = (signed+length/2) % length-length/2
                distance = abs(signed)
                if distance >= c['radius']:
                    continue
                contribution = control_contribution(c, signed)
                if layer in FACILITIES and c['layer']=='wall': linked_lateral+=contribution[0]
                for i, value in enumerate(contribution):
                    # Equipment inherits the wall's translation only.
                    if c['layer'] == layer or i < 2:
                        row[i] += value
            for group,ns,ss in curves:
                v=splines.evaluate(ns,ss,station,length,route=='main')
                if group==layer:
                    for i in range(5): row[i]+=v[i]
                else:
                    row[0]+=v[5];row[1]+=v[6]
                    linked_lateral+=v[5]
            for c in bends:
                d=station-c['station']
                if route=='main': d=(d+length/2)%length-length/2
                w,k=bend_basis(d,c['radius'])
                row[0]+=w*c['lateral']+k*c['curvature']
                if layer in FACILITIES and c['layer']=='wall': linked_lateral+=w*c['lateral']+k*c['curvature']
            # Horizontal Bézier paths replace the old lateral adjustment.
            # Asphalt and kerbs share the road edge.
            road=self.paths.find('asphalt',route,side,station) if layer in ('asphalt','kerb') else None
            own=self.paths.find(layer,route,side,station)
            wall=self.paths.find('wall',route,side,station) if layer in FACILITIES else None
            if road:
                value=self.paths.offset(road)
                if route in ('pit','mc'):
                    length_=self.paths.data['routes'][route]['length']
                    t=min(1.,max(0.,min(station,length_-station)/5))
                    fade=t*t*(3-2*t)
                    if route=='pit':
                        data=self.paths.data; main_length=data['routes']['main']['length']
                        m=(data['pitStart']+station)%main_length
                        value-=self.profile('wall',1,[m],'main',main_length)[0][0]
                    value=value/fade if fade>1e-6 else 0.
                row[0]=value if layer=='asphalt' else 0.
            elif own:
                row[0]=self.paths.offset(own)
            elif wall:
                row[0]+=(self.paths.offset(wall) if wall[1]['follow'] else 0.)-linked_lateral
            rows.append(row)
        return rows

    def has(self, *layers):
        return (any(c['layer'] in layers for c in self.controls) or
                any(self.paths.data['runs'][p['run']]['layer'] in layers for p in self.document['beziers']))

    def span(self, layer, side, start, end):
        key = f'{layer}:{side}:{start}:{end}'
        value = self.ranges.get(key)
        return (value['start'],value['end']) if value else (start,end)

    def runs(self, layer, side, runs):
        return [(*self.span(layer,side,row[0],row[1]), *row[2:]) for row in runs]

    def mask(self, layer, side, original):
        if not self.ranges:
            return original
        n=len(original)
        spans=[]
        start=None
        for i, enabled in enumerate([*original,False]):
            if enabled and start is None:
                start=i
            elif not enabled and start is not None:
                spans.append(self.span(layer,side,start,i))
                start=None
        result=[False]*n
        for a,b in spans:
            if not 0<=a<b<=n:
                raise ValueError(f'Invalid {layer} range: {a}–{b}')
            if any(result[a:b]):
                raise ValueError(f'Overlapping {layer} ranges')
            result[a:b]=[True]*(b-a)
        return result


def adjust_editor_verges(bounds, gravel, gaps, width, profiles):
    """Keep shared road/kerb boundaries consistent and reject invalid sections."""
    import numpy as np
    result, stones = {}, {}
    for side in (-1, 1):
        asphalt = profiles['asphalt', side]
        kerb = profiles['kerb', side]
        terrain = profiles['terrain', side]
        inner, outer = bounds[side]
        shift = asphalt[:, 0] + kerb[:, 0]
        inner = inner + shift
        outer = outer + shift + kerb[:, 3]
        if np.any(outer-inner < .12) or np.any(width+inner-.16 < .5) or np.any(outer+.05 >= gaps[side]):
            raise ValueError(f'Invalid asphalt/kerb section on side {side}; reduce the adjustment')
        active, lo, hi = gravel[side]
        lo = lo + terrain[:, 0]*active
        hi = hi + (terrain[:, 0]+terrain[:, 3])*active
        lo = np.maximum(lo, outer+.025)
        hi = np.minimum(hi, gaps[side]-.025)
        if np.any((hi-lo < .01) & (active>0)):
            raise ValueError(f'No room for the verge on side {side}; reduce the adjustment')
        result[side] = inner, outer
        stones[side] = active, lo, hi
    return result, stones


def soil_delta(xz, center, lateral, width, gaps, profiles, mc_profiles=None,
               mc_start=0, mc_inner=None, mc_outer=None):
    """Sample terrain colour edits on the nearest main-course cross section."""
    import numpy as np
    import shapely as sh
    segments = sh.linestrings(np.stack((center, np.roll(center, -1, axis=0)), axis=1))
    indices = sh.STRtree(segments).nearest(sh.points(xz))
    r = ((xz-center[indices])*lateral[indices]).sum(axis=1)
    result = np.zeros(len(xz))
    for side in (-1, 1):
        mask = ((r*side > width[indices]) & (r*side < width[indices]+gaps[side][indices]+2))
        result[mask] = profiles['terrain', side][indices[mask], 4]
    if mc_profiles is not None:
        mc = mc_profiles['terrain']
        local = indices-mc_start
        valid = (local>=0) & (local<len(mc))
        valid &= (r>=mc_inner[indices]) & (r<=mc_outer[indices])
        result[valid] += mc[local[valid], 4]
    return result
