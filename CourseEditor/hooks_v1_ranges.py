"""Add editable placement intervals to the local generator."""
from pathlib import Path

p=Path('Tools/Tsukuba.py')
b=p.read_bytes()
nl='\r\n' if b'\r\n' in b else '\n'
s=b.decode('utf8').replace('\r\n','\n')
def change(old,new):
    global s
    if s.count(old)!=1:
        raise RuntimeError('Unexpected generator layout: '+old[:70])
    s=s.replace(old,new)

change('has_course_edits = bool(course_edits.controls)', '''# Placement intervals are independent of the displacement controls.
for side in (-1,1):
    kerbs[side]=course_edits.runs('kerb',side,kerbs[side])
def mc_kerb_span(span):
    a,b=span
    lo,hi=course_edits.span('mc-kerb',0,a-mc_lo,b-mc_lo)
    if not 0<=lo<hi<=mc_hi-mc_lo:
        raise ValueError('Invalid MC kerb interval')
    return lo+mc_lo,hi+mc_lo
mc_outer_kerbs=tuple(mc_kerb_span(x) for x in mc_outer_kerbs)
mc_inner_kerb=mc_kerb_span(mc_inner_kerb)
has_course_edits = bool(course_edits.controls)''')
change('''        for start,end,post,kick in FENCE_RUNS[side]:''',
       '''        for start,end,post,kick in course_edits.runs('fence',side,FENCE_RUNS[side]):''')
change('''        for start,end in cushions[side]:''',
       '''        for start,end in course_edits.runs('sponge',side,cushions[side]):''')
change('''def barriers():
''', '''def screen_in(a,b,i):
    lo,hi=course_edits.span('screen',-1,a,b)
    return lo<=i<hi

def barriers():
''')
change('''        for i in range(L):
            if not has_barrier(side,i):
                continue
            if side==1 and (exit_start<=i<exit_end or join_start<=i<join_end):
                continue
            if side<0 and GATE_LO<=i<GATE_HI:
                continue''', '''        original_wall=[has_barrier(side,k) and
                       not (side==1 and (exit_start<=k<exit_end or join_start<=k<join_end)) and
                       not (side<0 and GATE_LO<=k<GATE_HI) for k in range(L)]
        wall_mask=course_edits.mask('wall',side,original_wall)
        if any(wall_mask[k] and not original_wall[k] and
               ((side==1 and (exit_start<=k<exit_end or join_start<=k<join_end)) or
                (side<0 and GATE_LO<=k<GATE_HI)) for k in range(L)):
            raise ValueError('Wall interval crosses a pit or service opening')
        for i in range(L):
            if not wall_mask[i]:
                continue''')
change('''if side<0 and (HOME_SCREEN<=i<190 or 195<=i<299):''',
       '''if side<0 and (screen_in(160,190,i) or screen_in(195,299,i)):''')
change('''cap=screen_point(min(190,i-i%4+4),-.13,3.85)[1] if i<190 else None''',
       '''cap=screen_point(min(course_edits.span('screen',-1,160,190)[1],i-i%4+4),-.13,3.85)[1] if screen_in(160,190,i) else None''')
change('''if i<190 and i%4==0:''','''if screen_in(160,190,i) and i%4==0:''')
change('''if side<0 and (1144<=i<1240 or 1243<=i<1272):''',
       '''if side<0 and (screen_in(1144,1240,i) or screen_in(1243,1272,i)):''')
change('''top=3.95 if i<1240 else 3.28''','''top=3.95 if screen_in(1144,1240,i) else 3.28''')
change('''if i<1240:
                    u=(i-1144)%4/4''','''if screen_in(1144,1240,i):
                    u=(i-course_edits.span('screen',-1,1144,1240)[0])%4/4''')
change('''start=1144 if i<1240 else 1243''',
       '''start=course_edits.span('screen',-1,1144,1240)[0] if screen_in(1144,1240,i) else course_edits.span('screen',-1,1243,1272)[0]''')
change('''if side<0 and 881<=i<1124:''','''if side<0 and screen_in(881,1124,i):''')
change('''if side<0 and 1304<=i<1524:''','''if side<0 and screen_in(1304,1524,i):''')
p.write_bytes(s.replace('\n',nl).encode('utf8'))
