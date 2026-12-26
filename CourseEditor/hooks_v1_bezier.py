"""Enable Cartesian Bézier paths and keep unused verge strips ordered."""
from pathlib import Path

p=Path('Tools/Tsukuba.py')
raw=p.read_bytes()
nl='\r\n' if b'\r\n' in raw else '\n'
s=raw.decode('utf8').replace('\r\n','\n')
old='has_course_edits = bool(course_edits.controls)'
new="has_course_edits = bool(course_edits.controls or course_edits.document.get('beziers'))"
if new not in s:
    if s.count(old)!=1: raise RuntimeError('Unexpected course editor generator layout')
    s=s.replace(old,new)
old='''        lo=np.minimum(lo,hi-.025)
        if '''
new='''        lo=np.minimum(lo,hi-.025)
        # Keep inactive verge strips ordered even when the road moves slightly.
        inner_bound=curb_bounds[side][1]
        available=gap-inner_bound
        lo=np.where(active>0,lo,np.clip(lo,inner_bound+.2*available,inner_bound+.6*available))
        hi=np.where(active>0,hi,np.clip(hi,inner_bound+.65*available,inner_bound+.85*available))
        if '''
if '# Keep inactive verge strips ordered' not in s:
    if s.count(old)!=1: raise RuntimeError('Unexpected verge validation layout')
    s=s.replace(old,new)
p.write_bytes(s.replace('\n',nl).encode('utf8'))
