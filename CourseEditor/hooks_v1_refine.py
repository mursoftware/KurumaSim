from pathlib import Path
p=Path('Tools/Tsukuba.py')
b=p.read_bytes()
nl='\r\n' if b'\r\n' in b else '\n'
s=b.decode('utf8').replace('\r\n','\n')
def change(a,b):
    global s
    assert s.count(a)==1, a[:80]
    s=s.replace(a,b)
change("    mc_lip[mc_slice] += mc_shift+mc_profile_ed['asphalt'][:,3]", "    mc_lip[mc_slice] += mc_shift+mc_profile_ed['asphalt'][:,3]-mc_profile_ed['kerb'][:,3]")
change("    mc_outer_band[mc_slice] += mc_profile_ed['kerb'][:,3]", "    mc_outer_band[mc_slice] += mc_profile_ed['kerb'][:,3]\n    if np.any(mc_inner[mc_slice]-mc_inner_band[mc_slice]<=mc_main[mc_slice]) or np.any(mc_lip[mc_slice]<=mc_inner[mc_slice]+mc_inner_line[mc_slice]):\n        raise ValueError('MC adjustment crosses an adjacent boundary')")
change("    mc_main[mc_lo:mc_hi+1] += edit_profiles['asphalt',1][mc_lo:mc_hi+1,0]", """    for side,gap in ((-1,left),(1,rightgap)):
        active,lo,hi=gravel[side]
        hi=np.minimum(hi,gap-.025)
        lo=np.minimum(lo,hi-.025)
        if np.any((lo<curb_bounds[side][1]) & (active>0)):
            raise ValueError('Wall leaves insufficient room for the verge')
        gravel[side]=(active,lo,hi)
    mc_main[mc_lo:mc_hi+1] += edit_profiles['asphalt',1][mc_lo:mc_hi+1,0]""")
change("""    cushions={-1:[(185,383),(461,536),(704,825),(825,864),(876,952),
                  (980,1280),(1296,1385),(1608,1850),(1850,1964)],
               1:[(302,480),(550,800),(962,1152),(1494,join_start)]}""", "    cushions=CUSHION_RUNS")
change('def barriers():\n', '''CUSHION_RUNS={-1:[(185,383),(461,536),(704,825),(825,864),(876,952),
                  (980,1280),(1296,1385),(1608,1850),(1850,1964)],
               1:[(302,480),(550,800),(962,1152),(1494,join_start)]}

def barriers():
''')
p.write_bytes(s.replace('\n',nl).encode('utf8'))
