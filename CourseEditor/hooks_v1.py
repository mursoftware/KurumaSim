"""One-time local insertion of editor hooks, preserving the generator's CRLF."""
from pathlib import Path

p = Path('Tools/Tsukuba.py')
raw = p.read_bytes()
newline = b'\r\n' if b'\r\n' in raw else b'\n'
source = raw.decode('utf-8').replace('\r\n', '\n')


def replace(old, new, count=1):
    global source
    if source.count(old) != count:
        raise RuntimeError(f'Expected {count} occurrences, found {source.count(old)}: {old[:70]}')
    source = source.replace(old, new)


replace('from pathlib import Path\n', '''from pathlib import Path
import os
import sys
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from CourseEditor.adjustments import Adjustments, adjust_editor_verges, soil_delta
''')
replace("out = Path(__file__).resolve().parents[1]/'Asset/Road/Tsukuba'\nout.mkdir(exist_ok=True)",
        "out = Path(os.environ.get('KURUMA_TSUKUBA_OUTPUT', Path(__file__).resolve().parents[1]/'Asset/Road/Tsukuba'))\nout.mkdir(parents=True, exist_ok=True)")
replace('road_width={side:width+curb_bounds[side][0]-.16 for side in (-1,1)}', '''# Apply local editor controls after the photographic alignment.
course_edits = Adjustments() if os.environ.get('KURUMA_COURSE_BASELINE') else Adjustments.load(os.environ.get('KURUMA_COURSE_EDITS', Path(__file__).resolve().parents[1]/'CourseEditor/adjustments.json'))
has_course_edits = bool(course_edits.controls)
edit_profiles = {}
if has_course_edits:
    edit_profiles = {(layer, side): np.asarray(course_edits.profile(layer, side, s))
                     for layer in ('asphalt','kerb','terrain','sponge','wall','fence','screen')
                     for side in (-1,1)}
    # Kerb controls fade at the ends of each actual kerb run.
    for side in (-1,1):
        mask=np.zeros(L)
        for a,b in kerbs[side]:
            t=np.clip(np.minimum(s-a,b-s)/2,0,1)
            mask=np.maximum(mask,t*t*(3-2*t))
        edit_profiles['kerb',side] *= mask[:,None]
    curb_bounds,gravel=adjust_editor_verges(curb_bounds,gravel,{-1:left,1:rightgap},width,edit_profiles)
    left=left+edit_profiles['wall',-1][:,0]
    pit_active=(s>=join_start)|(s<pit_exit)
    wall_move=edit_profiles['wall',1][:,0]
    rightgap=rightgap+np.where(pit_active,0,wall_move)
    pit_depth=pit_depth+np.where(pit_active,wall_move,0)
    if np.any(left<curb_bounds[-1][1]+.05) or np.any(rightgap<curb_bounds[1][1]+.05) or np.any(pit_depth[pit_active]<=.1):
        raise ValueError('Wall adjustment intersects the verge or pit lane')
    mc_main[mc_lo:mc_hi+1] += edit_profiles['asphalt',1][mc_lo:mc_hi+1,0]
    # The pit and motorcycle cut-through have their own distance origins.
    pit_distance=(s-join_start)%L
    pit_length=(pit_exit-join_start)%L
    pit_profile_ed=np.asarray(course_edits.profile('asphalt',0,pit_distance,'pit',pit_length))
    pit_t=np.clip(np.minimum(pit_distance,pit_length-pit_distance)/5,0,1)
    pit_profile_ed *= (pit_t*pit_t*(3-2*pit_t))[:,None]
    pit_depth += pit_profile_ed[:,0]+pit_profile_ed[:,3]
    if np.any(pit_depth[pit_active]<=.1):
        raise ValueError('Pit adjustment collapses the lane')
    mc_distance=np.arange(mc_hi-mc_lo+1,dtype=float)
    mc_profile_ed={layer:np.asarray(course_edits.profile(layer,0,mc_distance,'mc',mc_hi-mc_lo))
                   for layer in ('asphalt','kerb','terrain')}
    mc_t=np.clip(np.minimum(mc_distance,mc_hi-mc_lo-mc_distance)/5,0,1)
    for value in mc_profile_ed.values():
        value *= (mc_t*mc_t*(3-2*mc_t))[:,None]
    mc_slice=slice(mc_lo,mc_hi+1)
    mc_shift=mc_profile_ed['asphalt'][:,0]+mc_profile_ed['kerb'][:,0]
    mc_inner[mc_slice] += mc_shift
    mc_outer[mc_slice] += mc_shift+mc_profile_ed['asphalt'][:,3]
    mc_lip[mc_slice] += mc_shift+mc_profile_ed['asphalt'][:,3]
    mc_inner_band[mc_slice] += mc_profile_ed['kerb'][:,3]
    mc_outer_band[mc_slice] += mc_profile_ed['kerb'][:,3]
    if np.any(mc_inner_band[mc_slice]<=.02) or np.any(mc_outer_band[mc_slice]<=.02):
        raise ValueError('MC kerb width is too small')
road_width={side:width+curb_bounds[side][0]-.16 for side in (-1,1)}''')
replace('''    return np.array([x,height[j]-bank[j]*r+y,z])

def verge_lift''', '''    lift=0.
    if has_course_edits:
        side=1 if r>=0 else -1
        edge=road_width[side][j]
        d=abs(r)
        t=min(1,d/max(.1,edge)) if d<=edge else max(0,1-(d-edge)/6)
        t=t*t*(3-2*t)
        lift=edit_profiles['asphalt',side][j,1]*t
    return np.array([x,height[j]-bank[j]*r+y+lift,z])

def facility_position(kind,k,side,offset,h):
    if not has_course_edits:
        return pos(k,side*offset,h)
    k=k%L
    profile=edit_profiles[kind,side][k]
    wall=edit_profiles['wall',side][k]
    # The wall translation already moved the outer boundary above.
    dx=0 if kind=='wall' else profile[0]-wall[0]
    nominal={'wall':1.,'fence':3.,'screen':4.,'sponge':.94}[kind]
    h=h+profile[1]+profile[2]*max(0,min(1,h/nominal))
    return pos(k,side*(offset+dx),h)

def verge_lift''')
replace('''    return (t*(VERGE_RISE+bank[k]*side*span)+crossfall+roll)*(verge_strength[k] if side>0 else 1)''', '''    lift=(t*(VERGE_RISE+bank[k]*side*span)+crossfall+roll)*(verge_strength[k] if side>0 else 1)
    if has_course_edits:
        gap=rightgap[k] if side>0 else left[k]
        fade=min(1,max(0,distance-span),max(0,gap-(abs(r)-width[k])))
        fade=fade*fade*(3-2*fade)
        lift+=edit_profiles['terrain',side][k,1]*fade
    return lift''')
replace('''    wear=soil_coverage(xz,signed,distance,PhotoField())''', '''    wear=soil_coverage(xz,signed,distance,PhotoField())
    if has_course_edits and course_edits.has('terrain'):
        wear=np.clip(wear+soil_delta(xz,center,lateral,width,{-1:left,1:rightgap},edit_profiles),0,1)''')
replace('''            q[1]+=peak*rise*fade*width_scale''', '''            k=(i+u)%L
            extra=0
            if has_course_edits:
                if name=='#MC':
                    extra=mc_profile_ed['kerb'][max(0,min(mc_hi-mc_lo,k-mc_lo)),2]
                else:
                    side=1 if (a[[0,2]]-center[k])@lateral[k]>0 else -1
                    extra=edit_profiles['kerb',side][k,2]
            q[1]+=max(0,peak+extra)*rise*fade*width_scale''')
replace('''    return [0,0,island_y,0,0,0,0,0,outer_y,outer_y]''', '''    levels=[0,0,island_y,0,0,0,0,0,outer_y,outer_y]
    if has_course_edits and mc_lo<=k<=mc_hi:
        e=mc_profile_ed['asphalt'][k-mc_lo,1]
        g=mc_profile_ed['terrain'][k-mc_lo,1]
        for j in range(1,9): levels[j]+=e
        levels[2]+=g
    return levels''')
replace('''    if name in ('#Kerb','#Runoff'):
        h=verge_heights''', '''    if has_course_edits and name=='#Pit':
        # Hold the inner seam fixed while moving the outer pit edge vertically.
        def pit_lift(k,r):
            return pit_profile_ed[k%L,1]*np.clip((r-width[k%L]-rightgap[k%L])/pit_depth[k%L],0,1)
        y=np.asarray(y)+(pit_lift(i,a),pit_lift(i,b),pit_lift(j,d),pit_lift(j,c))
    if name in ('#Kerb','#Runoff'):
        h=verge_heights''')
replace('''            return pos(k,side*offsets[k],h)+inward*(reach-.21)''', '''            return facility_position('fence',k,side,offsets[k],h)+inward*(reach-.21)''')
replace('''            return pos(k,side*offsets[k])''', '''            return facility_position('sponge',k,side,offsets[k],0)''')
replace('''                return pos(k,side*offsets[k],h)-side*d*xyz(lateral[k,0],0,lateral[k,1])''', '''                return facility_position('wall',k,side,offsets[k],h)-side*d*xyz(lateral[k,0],0,lateral[k,1])
            def screen_point(k,d,h):
                return facility_position('screen',k,side,offsets[k],h)-side*d*xyz(lateral[k,0],0,lateral[k,1])''')
replace('''                    quad(mat,[point(i,d,h),point(j,d,h),point(j,e,y),point(i,e,y)],''', '''                    vertex=screen_point if name in ('SoundWall','Windbreak') else point
                    quad(mat,[vertex(i,d,h),vertex(j,d,h),vertex(j,e,y),vertex(i,e,y)],''')
start=source.index('            # R35 2:40–2:44.')
end=source.index('            # R35 3:04–3:08.',start)
part=source[start:end].replace('point(', 'screen_point(')
source=source[:start]+part+source[end:]
replace('''            for d,h,_ in section:
                depth=d+thickness*(d-.15)/.61
                top=h*(scale+tilt*(u-.5))''', '''            for d,h,_ in section:
                depth=d+thickness*(d-.15)/.61
                extra=edit_profiles['sponge',side][k,2]/.94 if has_course_edits else 0
                top=h*(scale+tilt*(u-.5)+extra)''')
replace('''        normal/=np.linalg.norm(normal,axis=1)[:,None]
        ring=[]''', '''        normal/=np.linalg.norm(normal,axis=1)[:,None]
        rail_profile=None
        if has_course_edits:
            route='service-rail' if name=='#ServiceBarrier' else 'mc-rail'
            distance=np.r_[0,np.cumsum(np.linalg.norm(np.diff(xz,axis=0),axis=1))]
            rail_profile=np.asarray(course_edits.profile('wall',0,distance,route,float(distance[-1])))
            xz=xz+normal*rail_profile[:,0,None]
            ground=ground+rail_profile[:,1]
        ring=[]''')
replace('''            ring.append(np.column_stack([xy[:,0],ground+y,xy[:,1]]))''', '''            dy=y if rail_profile is None else y+rail_profile[:,2]*max(0,min(1,y/.89))
            ring.append(np.column_stack([xy[:,0],ground+dy,xy[:,1]]))''')
p.write_bytes(source.replace('\n',newline.decode()).encode('utf-8'))
