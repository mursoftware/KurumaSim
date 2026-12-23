"""Check generated OBJ faces, simulator quantization and driveable loop."""
import numpy as np
import shapely as sh
import struct
import shutil
import subprocess
import tempfile
from pathlib import Path
from Tsukuba import out, L, center, lengths, height, mc_lo, mc_hi, kerbs, pos, width, left, GRASS_COUNT


from tsukuba_materials import CUTOUTS, DETAILS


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
physics_faces=0
advert_uv=[]
belt_uv=[]
advert_faces={}
landmarks={}
site_faces={}
ground_names={'Ground'}
site_names=ground_names | {'Workshop','InfieldPost','PaddockOffice','HairpinStand',
                           'Shelter','ControlRoom','TurnPost','Woodland','TreeLine',
                           'HomeBoard','HomeRoof','InfieldBoard','SouthWorks'}
removed={'Trunks','Winter','GuardPost','Parking','Yard','BayLines','Fields','Oval','OvalLine',
         'EastCourse','EastLine','Helipad','Bank','Pond','ServiceRoad'}
vc=uv=normals=faces=cameras=0
for row in (out/'Tsukuba.obj').read_text().splitlines():
    k,*v=row.split()
    if k=='v': points.append(list(map(float,v)))
    if k=='vt':
        if name=='SafetyMesh_Net':
            # Every span must terminate on a printed half post.
            assert float(v[0]) in (0.,1.)
        if name.startswith('Advert_'):
            advert_uv.append(tuple(map(float,v)))
        elif name=='TreeLine_TreeBelt':
            belt_uv.append(tuple(map(float,v)))
        if name.endswith(('_Metalwork','_SitePanel')):
            detail_uv.append(tuple(map(float,v)))
        uv+=1
    if k=='vn': normals+=1
    if k=='vc': vc+=1
    if k=='o':
        name=v[0]
        if name.endswith(('_Metalwork','_SitePanel')):
            detail_start=uv
            detail_uv=[]
        assert name.split('_')[0] not in removed, name
        if name=='TreeLine_TreeBelt': belt_start=uv
        if name.startswith('Advert_'):
            advert_start=uv
            advert_uv=[]
            advert_faces[name]=0
        assert not name.startswith(('Skirt_', 'Terrain','#Garage','GarageTrim','Branch','Leaves','Scenery_Tree','Scenery_Water','Scenery_Lane'))
        cameras+=name.startswith('@')
    if k=='usemtl':
        assert v[0] in maps
        if v[0]=='TreeBelt':
            assert name=='TreeLine_TreeBelt', name
        elif v[0].startswith('Tree'):
            assert name=='Woodland_'+v[0], name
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
        if name.startswith('#'): physics_faces+=1
        if name.endswith(('_Metalwork','_SitePanel')):
            # Each triangle must stay inside one atlas strip. Only full-width
            # regions are allowed to tile across the horizontal seam.
            coords=[detail_uv[q-detail_start] for q in ids]
            assert any(name.endswith('_'+mat) and all(
                t-.01<=1024*(1-v)<=b+.01 and (r-l==1024 or l-.01<=1024*u<=r+.01)
                for u,v in coords) for mat,l,t,r,b in DETAILS.values()),(name,coords)
        if name.startswith(('#MC_','#Kerb_')) and name.split('_')[1] in ('Kerb','Chalk','KerbRubber','ChalkRubber'):
            ribs.append(ids)
        if name.startswith(('#Kerb_','#Edge_','#Runoff_','#MC_')):
            shoulder.append(ids)
        if name.split('_')[0] in site_names:
            site_faces.setdefault(name,[]).append(ids)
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
        if name.startswith(('CGate_','#Barrier_Wall','#Runoff_Lane','HomeRail_','Gate_','StartSignal_','DunlopArch_','Streetlight_',
                            'BrakeBoard_','TrackSign_','ArchFoot_','FenceBrace_',
                            'Canopy_','PitFascia_','Grandstand_','Substand_','StraightHouse_','TimingTower_','DunlopBuilding_',
                            'PitSignal_','ExitHall_','PitMerge_','MergeCone_','#Divider_',
                            'ScreenGrid_','PowerLine_','Pylon_','CornerBoard_','HairpinPost_',
                            'SafetyMesh_','FencePost_','FenceArm_','SoundWall_','Windbreak_','Floodlight_',
                            'FinalStand_','FinalShed_','PitNose_','BoardBack_','TrackBuilding_')):
            landmarks.setdefault(name,[]).append(ids)
        if name.startswith('#Road'): road.append(ids)
        elif name.startswith('#MC'): branch.append(ids)
        faces+=1
assert tuft_faces==4*GRASS_COUNT
print('visual triangles',faces-physics_faces,'including grass',tuft_faces)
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
assert 640*16<=len(blocks)<=640*26 # five edges and at most one extra section
block_edges=Counter(pairs(blocks))
assert all(a!=b and count==2 for (a,b),count in block_edges.items())
# Each closed sponge has Euler characteristic 2 after vertex packing.
corners=set(map(tuple,blocks.reshape(-1,3)))
assert len(corners)-len(block_edges)+len(blocks)==2*640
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
assert maps['Net']==(2048,1024)
for key in ('FencePost_Steel','FenceArm_Steel'):
    strips=np.array(landmarks[key]).reshape(-1,4,3)
    assert np.array_equal(strips[:,:2],strips[:,2:,::-1])
assert maps['SpongeGold']==maps['SpongeIvory']==(2048,2048)
assert advert_faces=={'Advert_Wing':408,'Advert_PitBlue':16,'Advert_Yokohama':88,
                      'Advert_Advan':120,'Advert_Bridgestone':128,
                      'Advert_Potenza':64},advert_faces
assert maps['Acoustic']==(1024,1024)
assert all(maps[k[7:]]==(2048,512) for k in advert_faces)
assert maps['Grass']==(4096,4096)
assert all(maps[m]==(2048,2048) for m in ('Kerb','Chalk','KerbRubber','ChalkRubber','Stone','Mint','Paint','Lane'))
assert maps['TC_Detail']==(2048,2048) and maps['Tuft']==(2048,256) and len(maps)==57
assert maps['TrackHouse']==(512,512)
assert maps['Restaurant']==(512,256)
assert maps['Metalwork']==maps['SitePanel']==(1024,1024)
assert maps['Blue']==(1024,1024) and maps['PitSigns']==(2048,1024)
assert maps['Sev']==(2048,512) and len(site_faces['HairpinStand_Sev'])==8*2
assert p[site_faces['HairpinStand_Sev']][...,1].min()>p[site_faces['HairpinStand_SitePanel']][...,1].max()
assert maps['TreeBelt']==(2048,1024)
assert maps['TrackBoards']==(1024,512)
for key in ('HomeBoard_TrackBoards','InfieldBoard_TrackBoards'):
    assert len(site_faces[key])==2
for mat in ('Bridgestone','Matsunaga','Circuit','GTBoard','Wakos'):
    assert maps[mat]==(2048,512)
    board=p[landmarks['CornerBoard_'+mat]]
    assert board.shape==(2,3,3) and np.ptp(board[...,1])>3
assert maps['PitLimit']==(512,512) and len(landmarks['PitNose_PitLimit'])==2
assert len(landmarks['FinalStand_Cement'])==4*6*2 # two ends of each step
assert len(landmarks['HairpinPost_Paint'])==12
assert len(landmarks['BoardBack_Circuit'])==2
# Check the exported roof corners against the curved outer fence.
fence=np.array([pos(i,-width[i]-left[i])-pos(-36) for i in range(1700,1960)])
for name in ('FinalStand_Steel','FinalShed_Steel','TrackBuilding_Mint'):
    points_xz=np.unique(p[landmarks[name]].reshape(-1,3)[:,[0,2]],axis=0)
    assert np.linalg.norm(points_xz[:,None]-fence[:,[0,2]],axis=2).min()>1.5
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
signs=p[landmarks['TrackSign_Dunlop']].reshape(4,2,3,3)
assert np.all(signs[...,1]>3.4)
from Tsukuba import aerial
# Pixel landmarks refer to the 2471 x 1710 aerial, not the onboard camera.
def check_plan(points,pixels,tolerance):
    expected=np.array([aerial(*uv)-pos(-36) for uv in pixels])
    assert np.all(np.linalg.norm((points-expected)[:,[0,2]],axis=1)<tolerance)

check_plan(signs.mean(axis=(1,2)),[(1023,969),(1035,961),(1048,954),(1062,949)],1.5)
check_plan(p[landmarks['ExitHall_Steel']][:12].reshape(1,-1,3).mean(axis=1),
           [(910.5,803.5)],.1)
from Tsukuba import rightgap, merge_line
limit=p[landmarks['PitSignal_PitLimit']]
assert np.allclose(limit[:,0],pos(121,width[121]+rightgap[121],2.56)-pos(-36)-[.21,0,0],atol=.02)
assert p[landmarks['PitSignal_Mint']][...,0].max()<p[landmarks['PitSignal_Dark']][:12,:,0].min()-.03
rail=p[landmarks['#Divider_Armco']]
merge=p[landmarks['PitMerge_Paint']].reshape(-1,2,3,3)
assert len(merge)==pit_exit-130 and abs(rail[...,0].max()-merge[0,0,0,0])<.02
assert np.array_equal(merge[:-1,1,2],merge[1:,0,0])
cones=p[landmarks['MergeCone_Dark']].reshape(3,-1,3).mean(axis=1)
for foot,i in zip(cones,(135,143,151)):
    assert np.allclose(foot,pos(i,merge_line(i)+.065,.034)-pos(-36),atol=.02)
seats=p[landmarks['FinalStand_Cement']].reshape(4,-1,3)
check_plan(seats.mean(axis=1),[(926,1444),(904,1443),(882,1440),(860,1435)],1)
roof_main=p[landmarks['Grandstand_Wall']].reshape(-1,3)
# The 1005 x 862 crop is half the scale of the gate close-up.
# Check both roof footprints against the fence at the end of the main stand.
for key,corners in [('Substand_Wall',[(337,724),(365,731),(422,480),(394,474)]),
                    ('StraightHouse_Mint',[(322,56),(399,80),(367,170),(295,149)])]:
    plan=(p[landmarks[key]].reshape(-1,3)+pos(-36))[:,[0,2]]
    uv=(plan-[24.2,-10.9])@np.array([[.222,-.975],[.975,.222]])*5+[361,810]
    assert np.linalg.norm(uv[:,None,:]-corners,axis=2).min(axis=0).max()<5,key
terrace=p[landmarks['StraightHouse_Mint']][...,1].max()
ridge=p[landmarks['StraightHouse_Dark']][...,1].max()
assert 5.1<ridge-terrace<5.4
# Keep the aerial dimensions and longitudinal station. The transverse
# reference is the actual line of posts, including the final corner taper.
posts=p[landmarks['FencePost_Steel']].reshape(-1,12,3).mean(axis=1)+pos(-36)
posts=posts[(posts[:,0]>-40)&(posts[:,0]<35)&(posts[:,2]<-9)&(posts[:,2]>-18)]
posts=posts[posts[:,0].argsort()]
def check_eave(vertices,x,width,depth,yaw):
    c,sn=np.cos(yaw),np.sin(yaw)
    plan=(vertices+pos(-36))[:,[0,2]]
    local=plan@np.array([[c,-sn],[sn,c]])
    assert np.allclose(np.ptp(local,axis=0),[width,depth],atol=.06)
    assert abs((plan[:,0].max()+plan[:,0].min())/2-x)<.05
    edge=plan[local[:,1]>local[:,1].max()-.06]
    xx=np.linspace(edge[:,0].min(),edge[:,0].max(),80)
    zz=edge[:,1].mean()+(xx-edge[:,0].mean())*sn/c
    gap=np.interp(xx,posts[:,0],posts[:,2])-zz
    print('eave to fence (m)',x,gap.min(),gap.max())
    assert gap.min()>.12
    return gap
assert check_eave(roof_main,6.46,35.45,10.9,.03).max()<1.4
restaurant=p[site_faces['HomeRoof_Roof']].reshape(-1,3)
# The long eave follows the track, so the fence gap widens towards the gate.
gap=check_eave(restaurant,-22.25,14.1,6.9,0)
assert gap[0]<.5 and 2<gap[-1]<2.5
assert 4.8<(restaurant[:,1]+pos(-36)[1]).max()<4.9
check_plan(p[site_faces['HomeBoard_TrackBoards']].mean(axis=(0,1))[None],[(766,1122)],.3)
check_plan(p[site_faces['InfieldBoard_TrackBoards']].mean(axis=(0,1))[None],[(1143.5,1059.5)],.3)
heads=p[landmarks['Floodlight_Chalk']].reshape(-1,4,12,3,3).mean(axis=(1,2,3))
check_plan(heads[2:3],[(1079,1122)],.3)
for name,pixel in [('TrackBuilding_Mint',(1012,1447)),('FinalShed_Wall',(707,1307))]:
    # Use the centre of the footprint. A triangle mean weights the detailed
    # eave on the track side more heavily than the opposite side.
    shell=p[landmarks[name]].reshape(-1,3)
    check_plan(((shell.min(axis=0)+shell.max(axis=0))/2)[None],[pixel],1)
roof=p[landmarks['TrackBuilding_Mint']].reshape(-1,3)
assert 7.2<(roof[:,1].max()+pos(-36)[1])<7.4
assert p[landmarks['TimingTower_Dark']][...,1].max()>14
lines=p[landmarks['PowerLine_Steel']].reshape(2,6,16,4,3,3)
assert lines[...,1].min()>19
assert np.array_equal(lines[:,:,:-1,0,1],lines[:,:,1:,0,0])
assert len(landmarks['Pylon_Metalwork'])==3*(4*10+6)*4
assert len(landmarks['ScreenGrid_SitePanel'])==96*4
assert len(landmarks['FenceBrace_Steel'])==20*12
assert len(landmarks['Canopy_Yellow'])==2*12
assert len(landmarks['PitFascia_Bridgestone'])==10*2
assert len(landmarks['PitFascia_PitSigns'])==(7+10)*2
assert len(site_faces['ControlRoom_PitSigns'])==3*2
assert len(landmarks['StartSignal_PitSigns'])==2*2
assert p[landmarks['Gate_Dark']][...,1].min()-pos(0)[1]+pos(-36)[1]>4.5
for group,count in [('DunlopBuilding',4*7),('Grandstand',10*3),('Substand',5*4),('FinalStand',4*6),
                    ('HairpinStand',4*6)]:
    ids=(site_faces if group=='HairpinStand' else landmarks)[group+'_SitePanel']
    # Every seat bay has a single riser and tread, winding toward the sky.
    rows=p[ids].reshape(count,4,3,3)
    a,b,c=rows[:,2:].reshape(-1,3,3).transpose(1,0,2)
    assert (np.cross(b-a,c-a)[:,1]>0).all()
assert [len(landmarks['BrakeBoard_M'+str(n)]) for n in (50,100,150,200)]==[10,10,6,2]
plates=p[landmarks['BrakeBoard_Steel']].reshape(-1,36,3)
assert len(plates)==14 and np.allclose(np.ptp(plates[:,:,1],axis=1),.51,atol=.02)
for n,station,w in [(50,157,.73),(100,107,.95),(150,57,.95)]:
    plate=p[landmarks['BrakeBoard_M'+str(n)][:2]].reshape(-1,3)
    mount=pos(station,-width[station]-left[station]-.22+w/2,1.88)-pos(-36)
    assert np.linalg.norm(plate.mean(axis=0)-mount)<.06
    assert abs(np.ptp(plate[:,2])-w)<.02
assert not set(maps).intersection({'Gantry','Bridge','Slogan','Garage','Bay','TreeCrown','Braking'})
assert maps['TreeSummer']==maps['Glass']==(2048,2048) and 'TreeWinter' not in maps
assert maps['Roof']==(1024,1024)
assert not {'Bark','Crops','Soil','Water'}.intersection(maps)

# Exactly two vertical, perpendicular cards with a common root and top.
# Face order and back-face indices were checked during the OBJ read.
roots=[]
for mat in ('Tree2','Tree3','Tree4','TreeSummer'):
    ids=np.array(site_faces['Woodland_'+mat]).reshape(-1,2,4,3)
    assert np.array_equal(ids[:,:,0,0],ids[:,:,1,0])
    assert np.array_equal(ids[:,:,0,2],ids[:,:,1,1])
    lower=p[ids[:,:,0,:2]]
    upper=p[ids[:,:,1,2:0:-1]]
    assert np.array_equal(lower[...,0,1],lower[...,1,1])
    assert np.array_equal(lower[...,[0,2]],upper[...,[0,2]])
    assert np.all(upper[...,1]-lower[...,1]>4)
    assert np.allclose(lower[:,0].mean(axis=1),lower[:,1].mean(axis=1),atol=.02)
    assert np.allclose(upper[:,0].mean(axis=1),upper[:,1].mean(axis=1),atol=.02)
    roots.extend(lower[:,0].mean(axis=1))
    span=lower[:,:,1]-lower[:,:,0]
    axis=span/np.linalg.norm(span,axis=2,keepdims=True)
    assert np.all(np.abs((axis[:,0]*axis[:,1]).sum(axis=1))<.02)

# A distant tree line uses one vertical card per span. The two triangles
# on its back must share the front vertices, even across a sloping base.
from tsukuba_site import TREE_LINES
cards=np.array(site_faces['TreeLine_TreeBelt']).reshape(-1,4,3)
assert np.array_equal(cards[:,:2],cards[:,2:,::-1])
assert np.array_equal(cards[:,0,::2],cards[:,1,:2])
bottom=p[cards[:,0,:2]]
top=p[cards[:,1,2:0:-1]]
tex=np.array(belt_uv)
foot_uv=tex[cards[:,0,:2]-belt_start]
tip_uv=tex[cards[:,1,2:0:-1]-belt_start]
assert np.array_equal(foot_uv[...,0],tip_uv[...,0])
assert np.all(foot_uv[:,1,0]>foot_uv[:,0,0])
assert np.array_equal(bottom[...,[0,2]],top[...,[0,2]])
assert np.all(top[...,1]>bottom[...,1])
start=0
for row,_,knots in TREE_LINES:
    stop=start+len(knots)-1
    for edge in (bottom,top,foot_uv,tip_uv):
        assert np.array_equal(edge[start:stop-1,1],edge[start+1:stop,0])
    assert np.allclose(1024*(1-foot_uv[start:stop,:,1]),256*row+235,atol=.01)
    assert np.allclose(1024*(1-tip_uv[start:stop,:,1]),256*row+16,atol=.01)
    start=stop
assert start==len(cards)
print('distant double-sided tree cards',len(cards))

# Compare packed panels with the rail at representative video landmarks.
# This catches a fence moved to the opposite side or over a sight line.
def panel_top(name,side,i):
    gap=left if side<0 else rightgap
    base=pos(i,side*(width[i]+gap[i]))-pos(-36)
    faces=p[landmarks[name]]
    near=np.linalg.norm((faces-base)[...,[0,2]],axis=-1).min(axis=1)<2.8
    return (faces[near,:,1]-base[1]).max(initial=0)

for side,station,top in [
        (-1,48,3.25),(-1,105,3.84),(-1,155,3.84),(-1,170,0),(-1,334,2.66),(-1,496,0),
        (1,350,2.55),(1,491,2.85),(1,629,3.34),(1,687,2.03),
        (-1,765,2.41),(1,765,0),(-1,917,3.84),(1,939,0),
        (-1,1060,3.84),(1,1085,3.7),(1,1116,0),(-1,1136,0),
        (-1,1196,0),(-1,1286,0),
        (-1,1330,3.92),(-1,1442,3.18),(1,1442,3.88),(1,1540,0),
        (-1,1618,0),(-1,1655,0),(-1,1764,3.15),(-1,1910,3.25)]:
    actual=panel_top('SafetyMesh_Net',side,station)
    assert abs(actual-top)<.35,(side,station,top,actual)
for station,top in [(145,0),(166,3.85),(225,4.13),(1156,3.95),(1255,3.28),(1286,0)]:
    actual=max(panel_top(name,-1,station) for name in ('SoundWall_Acoustic','ScreenGrid_SitePanel'))
    assert abs(actual-top)<.4,(station,top,actual)
# Both marshal posts sit in real breaks in the noise barrier.
for station in (192,1241):
    centre=(pos(station,-width[station]-left[station])-pos(-36))[[0,2]]
    screens=p[landmarks['SoundWall_Acoustic']+landmarks['ScreenGrid_SitePanel']][...,[0,2]]
    assert sh.distance(sh.polygons(screens),sh.Point(centre)).min()>1.35
assert panel_top('Windbreak_Wall',-1,996)>2
assert panel_top('Windbreak_Acoustic',-1,1330)>2.6
assert 1.8<panel_top('Windbreak_Dark',-1,1440)<2
for name in ('Windbreak_Wall','Windbreak_Acoustic','Windbreak_Dark'):
    assert panel_top(name,-1,1590)==0
    assert panel_top(name,1,766)==0
# C gate must remain driveable after the simulator packs the vertices.
# Test the asphalt itself and all parts of the barrier across the throat.
def gate_plan(name):
    return (p[landmarks[name]]+pos(-36))[...,[0,2]]

lane=gate_plan('#Runoff_Lane')
lane=lane[(np.abs(lane[:,:,0]-115)<7).all(axis=1)&(lane[:,:,1]<-7).all(axis=1)]
assert sh.coverage_is_valid(sh.polygons(lane))
apron=sh.coverage_union_all(sh.polygons(lane))
passage=sh.box(113.2,-20.8,116.8,-7.7)
assert apron.covers(passage)
assert apron.covers(sh.box(111.3,-7.73,118.7,-7.69))
for name in ('#Barrier_Wall','SafetyMesh_Net','HomeRail_Steel','FencePost_Steel',
             'CGate_Mint','CGate_Paint','CGate_Metalwork'):
    parts=gate_plan(name)
    near=parts[(np.abs(parts[:,:,0]-115)<15).any(axis=1)]
    assert not sh.intersects(sh.linestrings(near[:,[0,1,2,0]]),passage).any(),name
print('packed fence sections and openings OK')

# Background triangles must tile the land up to the packed course perimeter.
from Tsukuba import exit_link, site_plan
from tsukuba_site import LIMIT
assert size==LIMIT
exit_link()
site=site_plan()
perimeter=sh.transform(site.footprint, lambda a:
    np.trunc((a-site.offset).round(5).astype('f')/size*32767).astype(float))
ground_faces=[tri for name,ids in site_faces.items() if name.split('_')[0] in ground_names
              for tri in ids]
ticks=np.rint(p[:,[0,2]]/size*32767)
tiles=sh.polygons(ticks[ground_faces])
assert sh.coverage_is_valid(tiles)
land=sh.coverage_union_all(tiles)
assert sh.intersection(land,perimeter).area==0
assert land.union(perimeter).equals(land.envelope)
ground_index=sh.STRtree(tiles)
def check_buried(samples, low, high):
    xz=samples[:,[0,2]]/size*32767
    assert sh.contains_xy(land,*xz.T).all()
    under=ground_index.nearest(sh.points(xz))
    a,b,c=p[ground_faces][under].transpose(1,0,2)
    normal=np.cross(b-a,c-a)
    depth=np.sum((a-samples)*normal,axis=1)/normal[:,1]
    assert depth.min()>low and depth.max()<high, (depth.min(),depth.max())

assert len(roots)==tree_faces//8
check_buried(np.array(roots),.04,.85)
# Also check for daylight under the distant trees between the knots.
check_buried(np.linspace(bottom[:,0],bottom[:,1],17).reshape(-1,3),.2,1.3)
assert len(site_faces['Workshop_Roof'])==3*4
assert set(k for k in site_faces if k.split('_')[0] in ground_names)=={'Ground_Grass'}
sh.prepare(perimeter)
for name,ids in site_faces.items():
    if name.split('_')[0] not in ground_names:
        assert not sh.intersects(perimeter,sh.polygons(ticks[ids])).any(), name
print('off-course ground',len(tiles),'faces, area (m2)',round(land.area*(size/32767)**2))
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
                pixels=np.frombuffer(stream.read(4*count),dtype='u1').reshape(-1,4)
                alpha=pixels[:,3]
                assert len(alpha)==count
                # Summer foliage must have filled, green crowns in all four
                # atlas cells, with a clear gutter so no neighbour leaks in.
                if level==0 and name=='TreeSummer':
                    for tile in pixels.reshape(2,1024,2,1024,4).transpose(0,2,1,3,4).reshape(4,1024,1024,4):
                        mask=tile[:,:,3]>0
                        assert .22<mask.mean()<.82
                        assert not (mask[[0,-1]].any() or mask[:,[0,-1]].any())
                        r,g,b=tile[::8,::8,:3][mask[::8,::8]].mean(axis=0)
                        assert g>max(r,b)
                if level==0 and name=='Grass':
                    r,g,b=pixels[::127,:3].mean(axis=0)
                    assert g>max(r,b)
                if level==0 and name=='Net':
                    mask=alpha.reshape(h,w)>0
                    assert mask[:,[0,-1]].all() and mask.mean()<.5
                if name in CUTOUTS:
                    assert np.all((alpha==0)|(alpha==255)), (name,level)
                    if level==0: assert alpha.min()==0 and alpha.max()==255, name
                    if name=='TreeBelt' and level==0:
                        strips=alpha.reshape(4,256,w)
                        assert not strips[:,15:18].any() and strips[:,234:237].all()
                else:
                    assert alpha.min()==255, (name,level,alpha.min())
        raw.unlink()
print(len(points),faces,cameras,len(maps),'length',length,'height',np.ptp(mid[:,1]))
