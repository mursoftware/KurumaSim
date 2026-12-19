"""Check generated OBJ faces, simulator quantization and driveable loop."""
import numpy as np
import struct
import shutil
import subprocess
import tempfile
from pathlib import Path
from Tsukuba import out, L, center, lengths, height, mc_lo, mc_hi, kerbs, pos, width


from tsukuba_materials import CUTOUTS

import shapely as geo

ground=[]
edge_panels=[]
maps={}
tuft_ground=False
for row in (out/'Tsukuba.mtl').read_text().splitlines():
    if row.startswith('newmtl '): mat=row.split()[1]
    if row.startswith(('map_Kd ','map_Ns ')):
        if row.startswith('map_Ns ') and mat=='Tuft':
            assert row=='map_Ns Grass.dds'
            tuft_ground=True
            continue
        if row.startswith('map_Ns '): mat='TC_Detail'
        path=out/row.split()[1]
        assert path.parent==out and path.name==mat+'.dds'
        with path.open('rb') as stream:
            header=struct.unpack('<4s31I',stream.read(128))
            dx10=struct.unpack('<5I',stream.read(20))
        magic=header[0]
        h,w,mips=header[3],header[4],header[7]
        assert magic==b'DDS ' and header[1]==124 and header[21]==int.from_bytes(b'DX10','little')
        assert dx10[0]==(71 if mat in CUTOUTS else 98) and dx10[1]==3 and dx10[3]==1 # BC1 or BC7, TEXTURE2D, one array slice
        assert mips==max(w,h).bit_length()
        expected=148+sum(max(1,((w>>k)+3)//4)*max(1,((h>>k)+3)//4)*(8 if mat in CUTOUTS else 16) for k in range(mips))
        assert path.stat().st_size==expected
        maps[mat]=(w,h)

assert tuft_ground and maps["Grass"]==(4096,4096)
points=[]
road=[]
others=[]
branch=[]
pit=[]
ribs=[]
shoulder=[]
rail_faces=[]
rail_proxy=[]
tuft_faces=0
vc=uv=normals=faces=cameras=0
for row in (out/'Tsukuba.obj').read_text().splitlines():
    k,*v=row.split()
    if k=='v': points.append(list(map(float,v)))
    if k=='vt': uv+=1
    if k=='vn': normals+=1
    if k=='vc': vc+=1
    if k=='o':
        name=v[0]
        cameras+=name.startswith('@')
    if k=='usemtl': assert v[0] in maps
    if k=='f':
        assert len(v)==3
        ids=[]
        for ref in v:
            a,b,c,*color=map(int,ref.split('/'))
            assert not color or len(color)==1 and 1<=color[0]<=vc
            assert a==b==c and 0<a<=min(len(points),uv,normals)
            ids.append(a-1)
        if name.startswith(('#MC_','#Kerb_')) and name.split('_')[1] in ('Kerb','Chalk','KerbRubber','ChalkRubber'):
            ribs.append(ids)
        if name.startswith(('#Kerb_','#Edge_','#Runoff_','#MC_')):
            shoulder.append(ids)
        if name=='GuardBeam_Armco': rail_faces.append(ids)
        if name=='#BarrierProxy_Armco': rail_proxy.append(ids)
        if name=='Verge_Tuft':
            if tuft_faces%4==0: front0=ids
            if tuft_faces%4==1: front1=ids
            if tuft_faces%4==2: assert ids==front0[::-1]
            if tuft_faces%4==3: assert ids==front1[::-1]
            tuft_faces+=1
        if name in ('Terrain_Grass','Terrain_Cement','Scenery_Lane','Scenery_Water'):
            ground.append(ids)
        if name=='Skirt_Cement': edge_panels.append(ids)
        if name.startswith('#Pit_'): pit.append(ids)
        if name.startswith('#Road'): road.append(ids)
        elif name.startswith('#MC'): branch.append(ids)
        elif name.startswith('#Barrier') or name.startswith('#Divider'): others.extend(ids)
        faces+=1
assert tuft_faces==4*22480*10
print('grass clumps',tuft_faces//4)
p=np.array(points,dtype=np.float32)
size=np.abs(p).max()
grid=np.trunc(p[:,[0,2]]/size*32767).astype('int64')
# Two faces per skirt, left and right in station order. Winding changes
# across the track, so select the two horizontal endpoints of each panel.
sides=grid[edge_panels].reshape(L,2,2,3,2)
left_edge=sides[:,0,0,[0,1]]
right_edge=sides[:,1,0,[2,1]]
sections=geo.polygons(np.concatenate((left_edge,right_edge[:,::-1]),axis=1))
track=geo.union_all(sections,grid_size=1)
ground_tris=grid[ground]
a,b,c=ground_tris.transpose(1,0,2)
assert np.all((b[:,1]-a[:,1])*(c[:,0]-a[:,0])>(b[:,0]-a[:,0])*(c[:,1]-a[:,1]))
patches=geo.polygons(ground_tris)
covered=geo.union_all([track,*patches])
overlap=track.area+geo.area(patches).sum()-covered.area
gap=covered.envelope.area-covered.area
print('ground overlap / gap (m2)',overlap*(size/32767)**2,gap*(size/32767)**2)
assert overlap<.01 and gap<.01
p=np.trunc(p/size*32767)*size/32767
bays=p[pit].reshape(-1,4,3,3)
assert np.array_equal(bays[:,0,1],bays[:,2,0])
assert np.array_equal(bays[:,0,2],bays[:,3,2])
assert np.all(bays[4:130,2,1,2]>20)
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
assert clearance>7 and cameras==6
assert np.allclose(np.linalg.norm(np.diff(np.vstack([center,center[0]]),axis=0),axis=1),1)
# Verify the motorcycle split at the same quantization used by the game.
# Faces are grouped by material, so reconstruct the internal edge pairs.
from collections import Counter
mc_tri=p[branch]
mn=np.cross(mc_tri[:,1]-mc_tri[:,0],mc_tri[:,2]-mc_tri[:,0])
# Per metre 42 faces replace two, with four fewer at each terminal fan.
assert len(mc_tri)==(mc_hi-mc_lo)*18+40*(22+27+28)-8*3 and (mn[:,1]>0).all()
rib=p[ribs]
assert len(rib)==42*(sum(b-a for spans in kerbs.values() for a,b in spans)+77)-8*15
rn=np.cross(rib[:,1]-rib[:,0],rib[:,2]-rib[:,0])
ny=rn[:,1]/np.linalg.norm(rn,axis=1)
assert ny.min()>.70,ny.min()
def pairs(tris):
    for tri in tris:
        a,b,c=map(tuple,tri)
        for x,y in ((a,b),(b,c),(c,a)):
            yield (x,y) if x<y else (y,x)
adjacent=Counter(pairs(p[shoulder]))
assert all(adjacent[e]==2 for e in pairs(rib))
# Measure the crest and joint in the exported collision mesh above the banked base.
heights_by_xz={tuple(x[[0,2]]):x[1] for x in rib.reshape(-1,3)}
def sample(i,t):
    a,b=[pos(j,-width[j]-.16-.89*.62)-pos(-36) for j in (i,i+1)]
    base=a*(1-t)+b*t
    xz=np.trunc(base[[0,2]].round(5).astype('f')/size*32767)*size/32767
    return heights_by_xz[tuple(xz)]-base[1]
heights=np.array([[sample(i,t) for t in (0,.64)] for i in range(615,652)])
assert np.all(heights[:,1]-heights[:,0]>.015)
print('First hairpin joint / crest (mm)',np.round(1000*heights.mean(axis=0)), 'min normal Y',ny.min())
seams=Counter()
for tri in mc_tri:
    for k in range(3):
        seams[tuple(sorted((tuple(tri[k]),tuple(tri[(k+1)%3]))))]+=1
assert max(seams.values())==2
assert sum(v==1 for v in seams.values())==2*(mc_hi-mc_lo)+18
for seg in edges[mc_lo:mc_hi,-1,0]:
    assert seams[tuple(sorted((tuple(seg[1]),tuple(seg[2]))))]==1
assert maps['Asphalt']==(4096,4096) and maps['Gantry']==(4096,256)
assert all(maps[m]==(1024,1024) for m in ('Net','Wall','Cement'))
assert maps['Armco']==(4096,1024)
assert len(rail_faces)==34*len(rail_proxy)>0
beams=p[rail_faces].reshape(-1,34,2,3,3)
flat=p[rail_proxy].reshape(-1,2,3,3)
# Test six raised crests and both folded lips after vertex packing.
tri=beams.reshape(-1,3,3)
assert np.all(np.linalg.norm(np.cross(tri[:,1]-tri[:,0],tri[:,2]-tri[:,0]),axis=1)>1e-6)
midpoints=beams[:,:,0].mean(axis=2)
crest=midpoints[:,[3,8,13,18,23,28]]
valley=midpoints[:,[1,6,11,16,21,26]]
delta=np.linalg.norm((crest-valley)[:,:,[0,2]],axis=2)
assert np.all(delta>.022)
print('guardrail sections',len(flat),'crest offset',np.median(delta))
assert all(maps[m]==(2048,512) for m in ('Bridge','M100','M150','Advan','Potenza'))
assert maps['Glass']==(2048,2048) and maps['Garage']==(4096,2048) and maps['Bay']==(2048,1024)
assert maps['TreeCrown']==(2048,2048) and maps['Bark']==(1024,1024)
assert maps['Grass']==(4096,4096)
assert all(maps[m]==(2048,2048) for m in ('Kerb','Chalk','KerbRubber','ChalkRubber','Stone','Mint','Paint','Lane'))
assert maps['TC_Detail']==(2048,2048) and maps['Tuft']==(2048,256) and len(maps)==46
assert 'Braking' not in maps and set(maps)=={p.stem for p in out.glob('*.dds') if p.stem!='Braking'}
texconv=shutil.which('texconv')
assert texconv, 'Install Microsoft DirectXTex texconv to inspect BC7 alpha.'
with tempfile.TemporaryDirectory(prefix='tsukuba_alpha_') as temp:
    # Decode every mip, including the 1x1 tail, and reject any partial alpha.
    for name,(w,h) in maps.items():
        path=out/(name+'.dds')
        subprocess.run([texconv,'-nologo','-f','R8G8B8A8_UNORM','-dx10','-y','-o',temp,
                        str(path)],check=True,stdout=subprocess.DEVNULL)
        raw=Path(temp)/path.name
        with raw.open('rb') as stream:
            header=struct.unpack('<4s31I',stream.read(128))
            stream.read(20)
            assert header[7]==max(w,h).bit_length()
            for level in range(header[7]):
                count=max(1,w>>level)*max(1,h>>level)
                alpha=np.frombuffer(stream.read(4*count),dtype='u1')[3::4]
                assert len(alpha)==count
                if name in CUTOUTS:
                    assert np.all((alpha==0)|(alpha==255)), (name,level)
                    if name=='Net': assert alpha.mean()<128, (name,level)
                    if level==0: assert alpha.min()==0 and alpha.max()==255, name
                else:
                    assert alpha.min()==255, (name,level,alpha.min())
        raw.unlink()
print(len(points),faces,cameras,len(maps),'length',length,'height',np.ptp(mid[:,1]),'barrier clearance',clearance)
