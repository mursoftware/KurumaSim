"""Check generated OBJ faces, simulator quantization and driveable loop."""
import numpy as np
import struct
import shutil
import subprocess
import tempfile
from pathlib import Path
from Tsukuba import out, L, center, lengths, height, mc_lo, mc_hi, kerbs, pos, width


from tsukuba_materials import CUTOUTS


maps={}
grass_users=set()
for row in (out/'Tsukuba.mtl').read_text().splitlines():
    if row.startswith('newmtl '): mat=row.split()[1]
    if row.startswith(('map_Kd ','map_Ns ')):
        if row.startswith('map_Ns ') and mat=='Grass':
            assert row=='map_Ns Stone.dds'
            grass_users.add(mat)
            continue
        if row.startswith('map_Ns ') and mat in ('Tuft','Stone'):
            assert row=='map_Ns Grass.dds'
            grass_users.add(mat)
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

assert grass_users=={'Tuft','Stone','Grass'} and maps["Grass"]==(4096,4096)
points=[]
road=[]
branch=[]
pit=[]
ribs=[]
shoulder=[]
sponge=[]
tuft_faces=0
tree_faces=0
advert_uv=[]
advert_faces={}
landmarks={}
vc=uv=normals=faces=cameras=0
for row in (out/'Tsukuba.obj').read_text().splitlines():
    k,*v=row.split()
    if k=='v': points.append(list(map(float,v)))
    if k=='vt':
        if name.startswith('Advert_'):
            advert_uv.append(tuple(map(float,v)))
        uv+=1
    if k=='vn': normals+=1
    if k=='vc': vc+=1
    if k=='o':
        name=v[0]
        if name.startswith('Advert_'):
            advert_start=uv
            advert_uv=[]
            advert_faces[name]=0
        assert not name.startswith(('Skirt_', 'Terrain','#Garage','GarageTrim','Branch','Leaves','Scenery_Tree','Scenery_Water','Scenery_Lane'))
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
        if name.startswith('Advert_'):
            a,b,c=[advert_uv[q-advert_start] for q in ids]
            assert (b[0]-a[0])*(c[1]-a[1])>(b[1]-a[1])*(c[0]-a[0]),name
            advert_faces[name]+=1
        if name.startswith(('#MC_','#Kerb_')) and name.split('_')[1] in ('Kerb','Chalk','KerbRubber','ChalkRubber'):
            ribs.append(ids)
        if name.startswith(('#Kerb_','#Edge_','#Runoff_','#MC_')):
            shoulder.append(ids)
        if name=='Verge_Tuft' or name.startswith('Woodland_Tree'):
            face=tuft_faces if name=='Verge_Tuft' else tree_faces
            if face%4==0: front0=ids
            if face%4==1: front1=ids
            if face%4==2: assert ids==front0[::-1]
            if face%4==3: assert ids==front1[::-1]
            if name=='Verge_Tuft': tuft_faces+=1
            else: tree_faces+=1

        if name.startswith('#Pit_'): pit.append(ids)
        if name.startswith('Sponge_'): sponge.append(ids)
        if name.startswith(('Gate_','StartSignal_','DunlopArch_','Streetlight_',
                            'BrakeBoard_','TrackSign_','ArchFoot_')):
            landmarks.setdefault(name,[]).append(ids)
        if name.startswith('#Road'): road.append(ids)
        elif name.startswith('#MC'): branch.append(ids)
        faces+=1
assert tuft_faces==4*22480*10
assert tree_faces>0 and tree_faces%8==0
print('crossed tree cards (trees)',tree_faces//8)
print('grass clumps',tuft_faces//4)
p=np.array(points,dtype=np.float32)
size=np.abs(p).max()
p=np.trunc(p/size*32767)*size/32767
bays=p[pit].reshape(-1,4,3,3)
assert np.array_equal(bays[:,0,1],bays[:,2,0])
assert np.array_equal(bays[:,0,2],bays[:,3,2])
from Tsukuba import join_start, pit_exit, pit_entry
# Pit faces start at the timing line, then resume at the back straight.
assert len(bays)==pit_exit+L-join_start
assert np.all(bays[12:110,2,1,2]>20)
ordered=np.roll(bays,-pit_exit,axis=0)
assert np.array_equal(ordered[:-1,::2,2],ordered[1:,::2,1])
assert np.array_equal(ordered[:-1,1::2,2],ordered[1:,::2,0])
depth=np.linalg.norm(ordered[:,2,1]-ordered[:,0,0],axis=1)
assert depth[pit_entry-join_start:1965-join_start].min()>4
assert depth[-1]<.5 and np.all(np.diff(depth[-32:])<.025)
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
assert cameras==6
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
blocks=p[sponge]
block_edges=Counter(pairs(blocks))
assert all(a!=b and count==2 for (a,b),count in block_edges.items())
# Each closed sponge has Euler characteristic 2 after vertex packing.
corners=set(map(tuple,blocks.reshape(-1,3)))
assert len(corners)-len(block_edges)+len(blocks)==2*553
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
assert maps['Asphalt']==(4096,4096)
assert maps['Cement']==(1024,1024)
assert {'Net','Wall','Armco','Steel'} <= maps.keys()
assert maps['SpongeGold']==maps['SpongeIvory']==(2048,2048)
assert advert_faces=={'Advert_Wing':560,'Advert_PitBlue':80,'Advert_Yokohama':88,
                      'Advert_Advan':120,'Advert_Sev':48,'Advert_Bridgestone':32,
                      'Advert_Circuit':24},advert_faces
assert maps['Acoustic']==(1024,1024)
assert all(maps[k[7:]]==(2048,512) for k in advert_faces)
assert maps['Grass']==(4096,4096)
assert all(maps[m]==(2048,2048) for m in ('Kerb','Chalk','KerbRubber','ChalkRubber','Stone','Mint','Paint','Lane'))
assert maps['TC_Detail']==(2048,2048) and maps['Tuft']==(2048,256) and len(maps)==41
assert all(maps['Tree'+str(i)]==(1024,1024) for i in (2,3,4))
assert maps['GateFace']==(4096,256) and maps['TireFace']==(8192,512)
assert len(landmarks['Gate_GateFace'])==4 and len(landmarks['DunlopArch_TireFace'])==192
from Tsukuba import light_stations, lateral, rightgap
# Verify actual packed lamp pairs, including their orientation relative to the road.
lamps=p[landmarks['Streetlight_Chalk']].reshape(-1,2,12,3,3).mean(axis=(2,3))
assert len(lamps)==len(light_stations)==4
for i,(a,b) in zip(light_stations,lamps):
    axis=lateral[i]
    expected=pos(i,width[i]+rightgap[i]+4.2)-pos(-36)
    centre=((a+b)/2)[[0,2]]
    span=(b-a)[[0,2]]
    assert np.linalg.norm(centre-expected[[0,2]])<.04
    assert np.linalg.norm(span-3.68*axis)<.04
    assert (np.linalg.norm(mid[:,[0,2]]-centre,axis=1)-width).min()>5
assert len(landmarks['TrackSign_Dunlop'])==12
assert [len(landmarks['BrakeBoard_M'+str(n)]) for n in (50,100,150,200)]==[10,10,6,2]
assert not set(maps).intersection({'Gantry','Bridge','Slogan','Glass','Garage','Bay','TreeCrown','Bark','Water','Braking'})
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
                    if level==0: assert alpha.min()==0 and alpha.max()==255, name
                else:
                    assert alpha.min()==255, (name,level,alpha.min())
        raw.unlink()
print(len(points),faces,cameras,len(maps),'length',length,'height',np.ptp(mid[:,1]))
