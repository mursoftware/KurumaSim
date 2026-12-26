"""Apply final integration hooks to the local generator."""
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

change("""    if has_course_edits and name=='#Pit':
        # Hold the inner seam fixed while moving the outer pit edge vertically.
        def pit_lift(k,r):
            return pit_profile_ed[k%L,1]*np.clip((r-width[k%L]-rightgap[k%L])/pit_depth[k%L],0,1)
        y=np.asarray(y)+(pit_lift(i,a),pit_lift(i,b),pit_lift(j,d),pit_lift(j,c))
""", '')
change("""        lift=edit_profiles['asphalt',side][j,1]*t
""", """        lift=edit_profiles['asphalt',side][j,1]*t
        if r>0 and (j>=join_start or j<pit_exit):
            # Preserve the inner pit seam and carry the outer-edge grade into its attachments.
            u=max(0,min(1,(r-width[j]-rightgap[j])/pit_depth[j]))
            lift+=pit_profile_ed[j,1]*u
""")
change("""wear+soil_delta(xz,center,lateral,width,{-1:left,1:rightgap},edit_profiles)""",
       """wear+soil_delta(xz,center,lateral,width,{-1:left,1:rightgap},edit_profiles,
                                mc_profile_ed,mc_lo,mc_inner-mc_inner_band,mc_inner)""")
p.write_bytes(s.replace('\n',nl).encode('utf8'))
