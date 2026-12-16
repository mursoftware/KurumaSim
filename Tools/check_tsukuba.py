"""Check generated OBJ faces, simulator quantization and driveable loop."""
import numpy as np
import struct
import shutil
import subprocess
import tempfile
from pathlib import Path
from Tsukuba import out, L, center, lengths, height, mc_lo, mc_hi
from PIL import Image

maps={}
for row in (out/'Tsukuba.mtl').read_text().splitlines():
    if row.startswith('newmtl '): mat=row.split()[1]
    if row.startswith('map_Kd '):
        path=out/row.split()[1]
        assert path.parent==out and path.name==mat+'.dds'
        with path.open('rb') as stream:
            header=struct.unpack('<4s31I',stream.read(128))
            dx10=struct.unpack('<5I',stream.read(20))
        magic=header[0]
        h,w,mips=header[3],header[4],header[7]
        assert magic==b'DDS ' and header[1]==124 and header[21]==int.from_bytes(b'DX10','little')
        assert dx10[0]==98 and dx10[1]==3 and dx10[3]==1 # BC7_UNORM, TEXTURE2D, one array slice
        assert mips==max(w,h).bit_length()
        expected=148+sum(max(1,((w>>k)+3)//4)*max(1,((h>>k)+3)//4)*16 for k in range(mips))
        assert path.stat().st_size==expected
        maps[mat]=(w,h)

points=[]
road=[]
others=[]
branch=[]
uv=normals=faces=cameras=0
for row in (out/'Tsukuba.obj').read_text().splitlines():
    k,*v=row.split()
    if k=='v': points.append(list(map(float,v)))
    if k=='vt': uv+=1
    if k=='vn': normals+=1
    if k=='o':
        name=v[0]
        cameras+=name.startswith('@')
    if k=='usemtl': assert v[0] in maps
    if k=='f':
        assert len(v)==3
        ids=[]
        for ref in v:
            a,b,c=map(int,ref.split('/'))
            assert a==b==c and 0<a<=min(len(points),uv,normals)
            ids.append(a-1)
        if name.startswith('#Road'): road.append(ids)
        elif name.startswith('#MC'): branch.append(ids)
        elif name.startswith('#Barrier') or name.startswith('#Divider'): others.extend(ids)
        faces+=1
p=np.array(points,dtype=np.float32)
size=np.abs(p).max()
p=np.trunc(p/size*32767)*size/32767
t=p[road]
n=np.cross(t[:,1]-t[:,0],t[:,2]-t[:,0])
assert (n[:,1]>0).all()
edges=t.reshape(L,4,2,3,3)
assert np.array_equal(edges[:,:,1,2],np.roll(edges[:,:,0,0],-1,axis=0))
assert np.array_equal(edges[:,:,0,2],np.roll(edges[:,:,0,1],-1,axis=0))
assert np.array_equal(edges[:,:-1,0,1],edges[:,1:,0,0])
mid=edges[:,2,0,0].astype(float)
length=lengths(np.vstack([mid,mid[0]]))[-1]
assert abs(length-L)<.2 and np.max(abs(mid[:,1]-height))<.015
assert np.linalg.norm(mid[-36])<.02
barriers=np.unique(p[others][:,[0,2]],axis=0)
clearance=min(np.linalg.norm(barriers-x,axis=1).min() for x in center-center[-36])
assert clearance>7 and cameras==17
assert np.allclose(np.linalg.norm(np.diff(np.vstack([center,center[0]]),axis=0),axis=1),1)
# Verify the motorcycle split at the same quantization used by the game.
# Faces are grouped by material, so reconstruct the internal edge pairs.
from collections import Counter
mc_tri=p[branch]
mn=np.cross(mc_tri[:,1]-mc_tri[:,0],mc_tri[:,2]-mc_tri[:,0])
assert len(mc_tri)==(mc_hi-mc_lo)*18 and (mn[:,1]>0).all()
seams=Counter()
for tri in mc_tri:
    for k in range(3):
        seams[tuple(sorted((tuple(tri[k]),tuple(tri[(k+1)%3]))))]+=1
assert max(seams.values())==2
assert sum(v==1 for v in seams.values())==2*(mc_hi-mc_lo)+18
for seg in edges[mc_lo:mc_hi,-1,0]:
    assert seams[tuple(sorted((tuple(seg[1]),tuple(seg[2]))))]==1
assert maps['Asphalt']==(4096,4096) and maps['Gantry']==(4096,256)
assert all(maps[m]==(1024,1024) for m in ('Net','Wall','Cement','Glass','Armco'))
assert all(maps[m]==(2048,512) for m in ('Bridge','M100','M150','Advan','Potenza'))
assert maps['Grass']==(4096,4096)
assert all(maps[m]==(2048,2048) for m in ('Kerb','Chalk','KerbRubber','ChalkRubber','Stone','Mint','Paint','Lane'))
assert len(maps)==41 and set(maps)=={p.stem for p in out.glob('*.dds')}
texconv=shutil.which('texconv')
assert texconv, 'Install Microsoft DirectXTex texconv to inspect BC7 alpha.'
with tempfile.TemporaryDirectory(prefix='tsukuba_alpha_') as temp:
    alpha_maps=[out/(m+'.dds') for m in ('Tree2','Tree3','Tree4','Net','Braking')]
    subprocess.run([texconv,'-nologo','-f','R8G8B8A8_UNORM','-m','1','--ignore-mips','-y','-o',temp,
                    *map(str,alpha_maps)],check=True)
    for path in alpha_maps:
        with Image.open(Path(temp)/(path.stem+'.dds')) as im:
            lo,hi=im.getchannel('A').getextrema()
            assert lo==0 and hi>150
print(len(points),faces,cameras,len(maps),'length',length,'height',np.ptp(mid[:,1]),'barrier clearance',clearance)
