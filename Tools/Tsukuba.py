"""Generate the four-wheel Tsukuba circuit, in metres. Python 3.12, NumPy, Pillow."""
from pathlib import Path
import numpy as np
if __package__:
    from .tsukuba_materials import DETAILS, textures
else:
    from tsukuba_materials import DETAILS, textures
from math import sin, cos, pi
from collections import defaultdict

out = Path(__file__).resolve().parents[1]/'Asset/Road/Tsukuba'
out.mkdir(exist_ok=True)
rng = np.random.default_rng(2000)
L = 2045
# Aerial 2471 x 1710, pixel centres along the car circuit from the grid.
marks=np.array([
 (816,1065),(851,900),(886,738),(900,704),(921,685),(949,676),
 (973,680),(994,695),(1009,717),(1011,740),(1006,766),(975,854),
 (944,943),(937,971),(936,1000),(943,1075),(943,1107),(937,1139),
 (922,1174),(904,1212),(899,1235),(903,1256),(914,1273),(932,1283),
 (951,1285),(971,1278),(984,1262),(990,1241),(1003,1137),(1015,1033),
 (1022,1011),(1034,996),(1052,985),(1074,982),(1128,981),(1187,980),
 (1220,976),(1254,965),(1283,948),(1307,925),(1351,867),(1381,826),
 (1403,787),(1418,749),(1446,650),(1456,632),(1470,621),(1488,617),
 (1507,621),(1522,633),(1531,650),(1531,668),(1523,694),(1512,717),
 (1496,740),(1280,1025),(1078,1293),(1044,1333),(1014,1357),(978,1372),
 (941,1380),(902,1377),(863,1365),(830,1344),(804,1316),(788,1283),
 (781,1246),(783,1213),(794,1164)],float)

def lengths(p):
    return np.r_[0,np.cumsum(np.linalg.norm(np.diff(p,axis=0),axis=1))]

def periodic(points):
    # C2 periodic cubic spline on chord distances.
    d=lengths(np.vstack([points,points[0]]))
    h=np.diff(d)
    slope=(np.roll(points,-1,axis=0)-points)/h[:,None]
    mat=np.diag(2*(h+np.roll(h,1)))+np.roll(np.diag(h),1,axis=1)
    mat+=np.roll(np.diag(np.roll(h,1)),-1,axis=1)
    m=np.linalg.solve(mat,6*(slope-np.roll(slope,1,axis=0)))
    t=np.linspace(0,d[-1],L*10,endpoint=False)
    i=np.searchsorted(d,t,side='right')-1
    j=(i+1)%len(h)
    b=((t-d[i])/h[i])[:,None]
    a=1-b
    return a*points[i]+b*points[j]+(h[i,None]**2/6)*((a**3-a)*m[i]+(b**3-b)*m[j])

def smooth(a,sigma):
    freq=np.fft.rfftfreq(len(a))
    return np.fft.irfft(np.fft.rfft(a)*np.exp(-2*(pi*sigma*freq)**2),n=len(a))

p=periodic(marks)
p=np.column_stack([smooth(v,48) for v in p.T])
p=np.vstack([p,p[0]])
d=lengths(p)
scale=L/d[-1]
forward=np.array([70.,-327.])
forward/=np.linalg.norm(forward)
right=np.array([-forward[1],forward[0]])
basis=np.column_stack([forward,right])
xz=(p-p[0])@basis*scale
s=np.arange(L)
center=np.column_stack([np.interp(s,d*scale,v) for v in xz.T])
# Constrain both straights, easing into the measured bends.
def straighten(start,end,blend):
    k=(s-start+L//3)%L-L//3
    dist=np.maximum(-k,k-(end-start))
    weight=np.clip(1-dist/blend,0,1)
    along=center[end%L]-center[start%L]
    along/=np.linalg.norm(along)
    normal=np.array([-along[1],along[0]])
    correction=(center-center[start%L])@normal
    center[:]-=(correction*weight**2*(3-2*weight))[:,None]*normal

straighten(-88,191,22)
straighten(1306,1707,24)
rot=center[100]-center[0]
rot/=np.linalg.norm(rot)
center=(center-center[0])@np.array([[rot[0],-rot[1]],[rot[1],rot[0]]])
ring=np.vstack([center,center[0]])
arc=lengths(ring)
center=np.column_stack([np.interp(s,arc*L/arc[-1],v) for v in ring.T])*L/arc[-1]
tangent=np.roll(center,-1,axis=0)-np.roll(center,1,axis=0)
tangent/=np.linalg.norm(tangent,axis=1)[:,None]
# Fit curvature, not just position. Straight sections are held at zero
# curvature. The final constraints enforce planar closure.
def refine(reference):
    headings=np.unwrap(np.arctan2(tangent[:,1],tangent[:,0]))
    spans=[(191,232,55),(232,321,35),(430,463,-105),(507,566,75),
           (590,688,-25),(809,859,35),(924,1002,-80),(1074,1123,-145),
           (1183,1260,25),(1260,1306,105),(1707,1827,100),(1827,1957,90)]
    nominal=np.zeros(L)
    for a,b,r in spans: nominal[a:b]=1/r
    fixed=(s<191)|((s>=1306)&(s<1707))|(s>=1957)
    def blend(k):
        v=smooth(k,2.5)
        v[fixed]=0
        return v
    k=blend(nominal)
    basis=[]
    for a,b,r in spans:
        for j in range(a,b,20):
            mask=(s>=j)&(s<min(j+20,b))
            basis.append(blend(mask/abs(r)))
    B=np.array(basis).T
    H=np.cumsum(B,axis=0)-B/2
    coeff=np.zeros(len(basis))
    for _ in range(12):
        curvature=k+B@coeff
        yaw=np.cumsum(curvature)-curvature/2
        t=np.column_stack([np.cos(yaw),np.sin(yaw)])
        xy=np.vstack([[0,0],np.cumsum(t,axis=0)])
        J=np.cumsum(t[:,::-1,None]*np.array([-1,1])[None,:,None]*H[:,None,:],axis=0)
        A=np.vstack([J[::10].reshape(-1,len(basis)),H[::10]*23,np.eye(len(basis))*15])
        e=np.r_[(xy[1::10]-np.roll(reference,-1,axis=0)[::10]).ravel(),
                (yaw-headings)[::10]*23,coeff*15]
        C=np.vstack([J[-1],H[-1]])
        rhs=np.r_[A.T@e,xy[-1],yaw[-1]-2*pi]
        system=np.block([[A.T@A,C.T],[C,np.zeros((3,3))]])
        coeff-=np.linalg.solve(system,rhs)[:-3]
    assert np.linalg.norm(xy[-1])<1e-5
    return xy[:-1],np.column_stack([np.cos(yaw-curvature/2),np.sin(yaw-curvature/2)])

center,tangent=refine(center)
lateral=tangent[:,::-1]*[-1,1]

def profile(values,sigma=6):
    return smooth(np.interp(s,*np.array(values).T,period=L),sigma)

# GSI DEM5A and longitudinal section. Elevation relative to the grid.
height=profile([(0,0),(50,.13),(97,.51),(144,2.4),(191,3.96),(226,4.34),
 (249,4.28),(285,3.8),(425,.52),(476,-.38),(518,-.79),(544,-.68),
 (609,.49),(642,.8),(671,.64),(715,-.35),(761,-.87),(802,-.4),
 (840,-.25),(943,.91),(973,1.01),(1004,.39),(1090,.25),(1120,.36),
 (1197,1.69),(1220,1.65),(1251,1.19),(1297,.29),(1460,.27),
 (1698,.13),(1775,.4),(1850,.52),(1880,.42),(1928,-.36),(1949,-.42)])
height-=height[-36]
width=profile([(0,15),(120,15),(191,13),(321,12.5),(375,10),(530,10),
 (590,12.5),(688,12.5),(810,13),(950,13),(1010,10),(1110,10),(1183,13),
 (1250,13),(1310,10),(1707,10),(1760,11.5),(1820,12.5),(1910,14),(1957,15)])/2
bank=profile([(0,0),(145,0),(203,.05),(298,.05),(349,.015),(402,0),
 (436,-.03),(467,-.03),(514,.05),(548,.05),(573,0),(612,-.1),(659,-.1),
 (707,-.015),(761,0),(818,.05),(850,.05),(899,0),(938,-.015),(1090,-.015),
 (1145,0),(1193,.091),(1242,.091),(1287,.015),(1360,.012),(1670,.012),
 (1740,.05),(1899,.05),(1960,0)])
line=profile([(80,-.5),(170,-.64),(220,.2),(273,.73),(335,-.72),(410,-.2),
 (450,-.6),(515,.43),(566,.69),(630,-.71),(704,.66),(777,-.68),(843,.68),
 (899,-.48),(975,-.7),(1110,-.47),(1166,-.66),(1230,.68),(1306,-.55),
 (1560,-.15),(1700,-.67),(1778,.44),(1830,.28),(1907,.72),(1976,-.72)],13)
# Outer margin from pavement to verge boundary. Inner clearances limited in hairpins.
left=profile([(0,3),(130,4),(190,10),(240,19),(286,13),(337,6),(488,5),(555,7),
 (591,7),(616,12.5),(660,12.5),(679,8),(719,6),(784,7),(838,10),(892,6),(943,5),(1093,5),(1170,9),
 (1218,15),(1266,7),(1330,3.5),(1680,4),(1750,12),(1830,23),(1910,16),(1990,4)])
rightgap=profile([(0,2),(121,2),(180,5),(252,6),(337,5),(500,6),(570,9),
 (633,13),(691,7),(778,5),(850,6),(905,8),(946,16),(997,8),(1070,4),
 (1151,4),(1199,5),(1250,5),(1320,4),(1680,4),(1810,5),(1915,4),(1970,2)])
# Keep both sides of the narrow land between 80R and the back straight clear.
rightgap=np.minimum(rightgap,profile([(910,20),(965,6),(994,2.55),(1073,2.55),
 (1118,7),(1300,8),(1380,2.55),(1466,2.55),(1490,4),(1570,8)]))
# Motorcycle chicane visible 16:51–16:57, offsets from the four-wheel plan centreline.
# The outer shoulder and the shortcut share cross sections with the car line.
def mc_profile(values):
    return smooth(np.interp(s,*np.array(values).T),2.2)

mc_outer=mc_profile([(870,6.55),(881,6.6),(890,10),(898,18),(907,29),
    (916,33),(923,33),(931,29.5),(942,21),(955,14),(969,9),(980,6.65),(995,6.55)])
mc_inner=mc_profile([(875,6.55),(898,6.55),(902,9),(909,16),(916,21.2),
    (923,21.8),(930,18.4),(942,10.7),(955,6.55),(990,6.55)])
# The aerial island is centred about six metres farther along the lap.
mc_inner=np.roll(mc_inner,6)
mc_outer=np.roll(mc_outer,6)
mc_lo,mc_hi=886,986
mc=np.arange(mc_lo,mc_hi+1)
mc_outer[mc]=np.maximum(mc_outer[mc],width[mc]+.42)
mc_inner[mc]=np.maximum(mc_inner[mc],width[mc]+.08)
mc_margin=mc_profile([(875,4),(905,5),(925,4.5),(950,2),(974,1.5),(992,1.5)])
mc_margin=np.roll(mc_margin,6)
rightgap[mc]=np.maximum(rightgap[mc],mc_outer[mc]+mc_margin[mc]-width[mc])

# Runoff envelope and gravel limits measured along normals to the plan.
# Each trap has a grass strip on both sides and narrows at the ends.
def envelope(gap, knots):
    a,b=knots[0][0],knots[-1][0]
    gap[a:b+1]=np.interp(s[a:b+1],*np.array(knots).T)

envelope(left,[(130,left[130]),(180,7),(200,9),(220,11),(240,11),
               (260,10),(280,9),(300,8),(320,6),(350,left[350])])
envelope(left,[(770,left[770]),(810,6),(830,7),(850,6),(880,left[880])])
envelope(left,[(1130,left[1130]),(1180,6),(1200,9),(1220,10),
               (1240,12),(1260,9),(1290,left[1290])])
envelope(left,[(1690,left[1690]),(1730,7),(1770,15),(1790,20),
               (1820,25),(1850,25),(1870,20),(1890,16),(1910,14),
               (1930,16),(1955,19),(1985,12),(2020,6),(2044,3)])
envelope(rightgap,[(1500,rightgap[1500]),(1527,1.25),(1550,1.3),(1710,2.4),
                   (1770,2.0),(1840,1.8),(1900,2.2),(1940,rightgap[1940])])
traps={-1:[(172,207,264,313),(1170,1205,1237,1272),
           (1725,1795,1875,1980)],
       1:[(583,614,644,677)]}
gravel={}
for side,gap in [(-1,left),(1,rightgap)]:
    extent=np.zeros(L)
    for start,wide,end,narrow in traps[side]:
        extent+=np.interp(s,[start,wide,end,narrow],[0,1,1,0])
    inner=1.05+(gap-1.05)*(.48-.31*extent)
    outer=1.05+(gap-1.05)*(.52+.42*extent)
    gravel[side]=(extent,inner,outer)

# The exit fans into the paved apron shared by the back straight and pit entry.
exit_start,exit_end=936,945
join_start,join_end=1527,1560
# The plan shows the pit throat at the end of the final bend, garage
# apron from stations 12 to 114 and a taper towards the first turn.
pit_entry,pit_exit=1919,182
def pit_profile(knots):
    # Ease the changes in direction without moving the shared MC junction.
    return smooth(np.interp(s,*np.array(knots).T,period=L),2.5)

gap_profile=pit_profile([(1860,1.9),(1890,1.8),(1923,1.3),(1965,1.6),
                         (2010,2),(105,2),(123,1.65),(151,1.45),(182,1.2),
                         (211,rightgap[211])])
pit_zone=(s>=1860)|(s<=211)
rightgap[pit_zone]=gap_profile[pit_zone]
pit_depth=np.interp(s,[join_start,1534,1560,1640,1710,1860],
                    [.35,1.6,5.8,4.8,4.2,5.5])
pit_outer=pit_profile([(1860,width[1860]+rightgap[1860]+5.5),
                       (1873,15.1),(1896,14.1),(1923,12.9),(1947,13.6),
                       (1963,14.6),(1985,14.9),(2038,14.9),(12,20.47),
                       (109,20.47),(114,19.95),(122,13.1),(151,12.35),
                       (166,10.3),(182,8.1)])
throat=(s>=1860)|(s<=pit_exit)
pit_depth[throat]=pit_outer[throat]-width[throat]-rightgap[throat]
# End the painted taper within the paved shoulder.
pit_depth[pit_exit-6:pit_exit+1]=np.linspace(pit_depth[pit_exit-6],.14,7)
assert np.all(pit_depth[throat]>.1)

def exit_link():
    # Keep the original vertex spacing on both seams. The two sides of
    # the 22R spur turn through different angles before reaching the straight.
    top=np.array([pos(i,width[i]+rightgap[i]) for i in range(exit_start,exit_end+1)])
    base=np.array([pos(j,width[j]+rightgap[j]+pit_depth[j])
                   for j in range(join_end,join_start-1,-1)])
    def row(t):
        u=np.linspace(0,1,round((1-t)*(len(top)-1)+t*(len(base)-1))+1)
        def sample(points):
            return np.stack([np.interp(u,np.linspace(0,1,len(v)),v) for v in points.T],1)
        a,b=sample(top),sample(base)
        q=a*(1-t)+b*t
        # The link handles came from the rotated 1500 px plan. Keep its
        # pixel-to-metre transform independent of the aerial registration.
        h0=np.column_stack([-12+6*u,21-6*u])
        h1=np.column_stack([30-16*u,-3-10*u])
        q[:,[0,2]]+=t*(1-t)*((3*((1-t)*h0+t*h1)@np.array([[.424,-.191],[.191,.424]]))+
                              (1-2*t)*(a-b)[:,[0,2]])
        return q
    a=top
    for k in range(1,25):
        b=row(k/24) if k<24 else base
        i=j=0
        while i<len(a)-1 or j<len(b)-1:
            if (j+1)*(len(a)-1)<=(i+1)*(len(b)-1) and j<len(b)-1:
                pts=[a[i],b[j],b[j+1]]
                j+=1
            else:
                pts=[a[i],b[j],a[i+1]]
                i+=1
            quad('Lane',pts,[(p[0]/12,p[2]/12) for p in pts],name='#Runoff')
        a=b

kerbs={1:[(218,301),(508,548),(681,725),(816,862),(1190,1254),(1848,1919)],
      -1:[(302,363),(423,469),(606,682),(938,997),(1268,1320),(1965,2020)]}

def pos(i,r=0,y=0):
    j=i%L
    x,z=center[j]+lateral[j]*r
    return np.array([x,height[j]-bank[j]*r+y,z])

def xyz(x,y,z):
    return np.array([x,y,z],float)

groups=defaultdict(list)
kerb_edges=[]
def quad(mat,pts,uv=((0,0),(1,0),(1,1),(0,1)),name='Scenery',flip=False):
    groups[name,mat].append((pts,uv,flip))

def detail(name,key,points,repeat=1,flip=False,part=(0,1)):
    # Points run along the lower edge first, then back across the upper one.
    mat,l,t,r,b=DETAILS[key]
    u,v=[(l+s*(r-l)*repeat)/1024 for s in part]
    lo,hi=1-b/1024,1-t/1024
    quad(mat,points,[(u,lo),(v,lo),(v,hi),(u,hi)],name,flip)


def band(name,key,c,axis,side,w,h,repeat=1):
    dx=xyz(axis[0],0,axis[1])*w*.5
    dy=xyz(0,h*.5,0)
    detail(name,key,[c-dx-dy,c+dx-dy,c+dx+dy,c-dx+dy],repeat,side>0)


def box(mat,c,size,dir=(1,0),name='Scenery',*,pitch=0):
    x,y,z=np.array(size)/2
    u=xyz(dir[0],0,dir[1])*x
    v=xyz(-dir[1],pitch,dir[0])*z
    w=xyz(0,y,0)
    a,b,d,e=c-u-v,c+u-v,c+u+v,c-u+v
    for l,r in [(a,b),(b,d),(d,e),(e,a)]:
        quad(mat,[r-w,l-w,l+w,r+w],name=name)
    quad(mat,[a+w,e+w,d+w,b+w],name=name)
    quad(mat,[a-w,b-w,d-w,e-w],name=name)

def strip(name,mat,i,j,a,b,c,d,y=(0,0,0,0),tile=5,uv=None):
    if uv is None: uv=((i/tile,0),(i/tile,1),(j/tile,1),(j/tile,0))
    pts=[pos(i,a,y[0]),pos(i,b,y[1]),pos(j,d,y[2]),pos(j,c,y[3])]
    if mat=='Grass':
        uv=[(p[0]/9,p[2]/9) for p in pts]
    elif mat=='Stone':
        # U=-128 selects world mapping. V becomes metres to the nearest
        # grass edge after the OBJ loader flips V. Close both tapered ends.
        extent,inner,outer=gravel[1 if a>0 else -1]
        def terrain_uv(k,r):
            offset=abs(r)-width[k]
            dist=min(offset-inner[k],outer[k]-offset) if extent[k]>0 else 0
            return (-128,1-max(0,dist))
        uv=[terrain_uv(i,a),terrain_uv(i,b),terrain_uv(j,d),terrain_uv(j,c)]
    elif mat in ('Kerb','Chalk','ChalkRubber','KerbRubber'):
        # Offset each block to avoid perfectly aligned scuff repeats.
        offset=((i//2)*.38)%1
        uv=[(u+offset,v) for u,v in uv]
    quad(mat,pts,uv,name,b<a)

def rumble(name,mat,i,limits,a,b,c,d,peak):
    """A raised metre of kerb. Keep the boundary edges shared with coarse strips."""
    start,end=limits
    # Crossfall and a rounded, asymmetric ridge in the direction of travel.
    transverse=[(0,0),(.16,.18),(.40,.67),(.62,1),(.80,.65),(1,0)]
    along=[(0,.47),(.14,.70),(.36,.94),(.64,1),(.86,.89),(1,.47)]
    inner,outer=pos(i,a),pos(i,b)
    nxt,far=pos(i+1,c),pos(i+1,d)
    kerb_edges.append((outer,far))
    def point(j,k):
        u,rise=along[j]
        v,crown=transverse[k]
        q=(1-u)*(inner*(1-v)+outer*v)+u*(nxt*(1-v)+far*v)
        fade=min(1,(i+u-start)/2,(end-i-u)/2)
        q[1]+=peak*rise*crown*fade
        return q,(u,v)
    grid=[[point(j,k) for k in range(6)] for j in range(6)]
    # Single triangle fans connect the fine crown to each unsplit edge.
    def face(*idx):
        pts,uv=zip(*(grid[j][k] for j,k in idx))
        groups[name,mat].append((pts,uv,b<a))
    for j in range(1,4):
        for k in range(1,4):
            face((j,k),(j,k+1),(j+1,k+1),(j+1,k))
    def rim(edge,inside):
        face(edge[0],edge[1],inside[1])
        face(edge[0],inside[1],inside[0])
        face(edge[1],inside[2],inside[1])
        face(edge[1],inside[3],inside[2])
    rim([(5,0),(0,0)],[(j,1) for j in (4,3,2,1)])
    rim([(0,5),(5,5)],[(j,4) for j in (1,2,3,4)])
    for j,r,ks,terminal in [(0,1,range(6),i==start),(5,4,range(5,-1,-1),i+1==end)]:
        edge=[(j,k) for k in ks]
        inside=[(r,k) for k in ks[1:-1]]
        if terminal:
            rim([edge[0],edge[-1]],inside)
        else:
            face(edge[0],edge[1],inside[0])
            for k in range(3):
                face(edge[k+1],edge[k+2],inside[k+1],inside[k])
            face(edge[-2],edge[-1],inside[-1])

def chicane(i):
    # Partition the right runoff instead of laying a second road over the first.
    def rows(k):
        a,b=mc_inner[k],mc_outer[k]
        edge=width[k]+rightgap[k]
        inner_band=min(.85,(a-width[k])*.38)
        return [width[k],width[k]+inner_band,a-inner_band,a,
                (2*a+b)/3,(a+2*b)/3,b,b+.16,b+1.02,edge]
    island=907<=i<960
    outside=898<=i<920 or 951<=i<979
    # Short alternating blocks at both changes of direction (video 35-37 s).
    kerb='Chalk' if i%2 else 'Kerb'
    surface=['Paint','Grass' if 915<=i<942 else 'Mint',
             kerb if 913<=i<940 else 'Paint'] if island else ['Lane']*3
    surface+=['Lane']*3+['Paint',kerb if outside else 'Grass','Grass']
    if exit_start<=i<exit_end:
        surface[-3:]=['Lane']*3
    a,b=rows(i),rows(i+1)
    for k,mat in enumerate(surface):
        heights=[0,0,0,0]
        if mat==kerb:
            if k==2:
                rumble('#MC',mat,i,(913,940),a[3],a[2],b[3],b[2],.055)
            else:
                limits=(898,920) if i<920 else (951,979)
                rumble('#MC',mat,i,limits,a[7],a[8],b[7],b[8],.060)
            continue
        uv=None
        if mat=='Lane':
            uv=[(i/12,a[k]/14),(i/12,a[k+1]/14),((i+1)/12,b[k+1]/14),((i+1)/12,b[k]/14)]
        strip('#MC',mat,i,i+1,a[k],a[k+1],b[k],b[k+1],heights,2,uv)

# A short strip on each card breaks up the outline of the verge. Mown grass
# further away is part of Grass.dds and needs no additional geometry.
GRASS_COUNT=6_144

def ground_wear():
    # Share a continuous soil mask across grass and both gravel boundaries.
    # Measure from the exposed lip of each actual kerb, including MC.
    sections=[(mat,qs) for (_,mat),qs in groups.items() if mat in ('Grass','Stone')]
    points=np.array([pts for _,qs in sections for pts,_,_ in qs])[:,:,[0,2]]
    xz,indices=np.unique(points.reshape(-1,2).round(5),axis=0,return_inverse=True)
    edges=np.asarray(kerb_edges)[:,:,[0,2]]
    start=edges[:,0]
    vec=edges[:,1]-start
    length2=(vec*vec).sum(1)
    distance=np.full(len(xz),6.)
    for i in range(0,len(xz),256):
        block=xz[i:i+256]
        delta=block[:,None,:]-start
        a,b=np.nonzero((abs(delta[:,:,0])<9)&(abs(delta[:,:,1])<9))
        t=np.clip((delta[a,b]*vec[b]).sum(1)/length2[b],0,1)
        np.minimum.at(distance,i+a,np.linalg.norm(delta[a,b]-vec[b]*t[:,None],axis=1))
    local=np.random.default_rng(723)
    def patches(size):
        p=(xz-xz.min(0))/size
        grid=local.uniform(-1,1,tuple(p.max(0).astype(int)+2))
        i,j=p.astype(int).T
        f=p-np.floor(p)
        u,v=(f*f*(3-2*f)).T
        return ((1-u)*((1-v)*grid[i,j]+v*grid[i,j+1])+
                u*((1-v)*grid[i+1,j]+v*grid[i+1,j+1]))
    variation=.26*patches(8)+.24*patches(2.6)+.12*patches(.95)
    pressure=np.exp(-distance/(1.15+.5*patches(5)))
    wear=np.clip(.12+variation+pressure*(.8-.55*variation),0,1)
    mask=iter(wear[indices].reshape(-1,4))
    for mat,qs in sections:
        for n,(pts,uv,flip) in enumerate(qs):
            # U encodes material and soil fraction, V retains gravel edge distance.
            tag=-200 if mat=='Grass' else -128
            qs[n]=(pts,[(tag+10*w,v) for w,(_,v) in zip(next(mask),uv)],flip)
    print('soil mask near kerbs / away',wear[distance<.5].mean(),wear[distance>4].mean())

def grass_clumps():
    import shapely as sh
    local=np.random.default_rng(311)
    patches,coords=map(np.asarray,zip(*[(pts,uv) for name in ('#Kerb','#Runoff','#MC')
                        for pts,uv,_ in groups.get((name,'Grass'),[])
                        if np.linalg.norm(pts[0]-pts[1])>=.45]))
    cover=np.clip(1-(coords[:,:,0]+200)/10,0,1)
    a,b,c,d=patches.transpose(1,0,2)
    # Retain every patch until the shared edges have been identified below.
    # Fade out the cards across the first two metres beside the road.
    verge=sh.points(patches.mean(axis=1)[:,[0,2]])
    distance=np.minimum.reduce([sh.distance(verge,sh.LinearRing(center+side*width[:,None]*lateral))
                                for side in (-1,1)])
    weights=(np.linalg.norm(np.cross(c-a,d-b),axis=1)*cover.mean(1)**2.6
             *np.clip(1-distance/2.2,0,1)**1.25)
    counts=np.diff(np.rint(np.r_[0,np.cumsum(weights)]*GRASS_COUNT/weights.sum()).astype(int))
    j=np.repeat(np.arange(len(counts)),counts)
    # Stagger neighbours and jitter each row, without regular metre-wide gaps.
    k=np.arange(len(j))-np.repeat(np.cumsum(counts)-counts,counts)
    u=(k+local.random(len(j)))/counts[j]
    v=(k*.618033989+local.random(len(counts))[j]+local.uniform(-.09,.09,len(j)))%1
    length=np.linalg.norm(b-a,axis=1)[j]
    depth=np.linalg.norm(d-a,axis=1)[j]
    # Only constrain ends on the actual grass boundary. Trimming at every
    # internal seam leaves conspicuous bare stripes down the verge.
    edges=np.stack([patches,np.roll(patches,-1,axis=1)],axis=2).round(5)
    keys=np.sort(edges,axis=2).reshape(-1,6)
    _,inverse,frequency=np.unique(keys,axis=0,return_inverse=True,return_counts=True)
    bottom,right,top,left=(frequency[inverse].reshape(-1,4)==1)[j].T
    # Bias the strips across the direction of travel. Keep their endpoints
    # inside narrow exposed strips even when a full blade patch would overhang.
    angle=local.uniform(-1.23,1.23,len(j))
    half=local.uniform(.33,.55,len(j))
    du=half*np.cos(angle)/length
    dv=half*np.sin(angle)/depth
    du=np.where(left|right,np.clip(du,-.47,.47),du)
    dv=np.where(bottom|top,np.clip(dv,-.47,.47),dv)
    def fit(t,delta,low,high,scale):
        # Shift the whole tuft inward at exposed edges instead of crushing it.
        margin=np.minimum(.48,np.abs(delta)+.025/scale)
        return np.clip(t,np.where(low,margin,0),np.where(high,1-margin,1))
    u=fit(u,du,left,right,length)
    v=fit(v,dv,bottom,top,depth)
    # Both ends follow the same triangle split as the exported grass surface.
    def point(x,y):
        x,y=x[:,None],y[:,None]
        return (a[j]*(1-np.maximum(x,y))+b[j]*np.maximum(x-y,0)
                +c[j]*np.minimum(x,y)+d[j]*np.maximum(y-x,0))
    lo=point(u-du,v-dv)-xyz(0,.018,0)
    hi=point(u+du,v+dv)-xyz(0,.018,0)
    up=np.column_stack([local.uniform(-.009,.029,len(j)),local.uniform(.075,.135,len(j)),
                        local.uniform(-.016,.016,len(j))])
    fullness=(cover[j]*np.stack([1-np.maximum(u,v),np.maximum(u-v,0),
                                 np.minimum(u,v),np.maximum(v-u,0)],axis=1)).sum(1)
    up[:,1]*=.32+.78*fullness
    pts=np.stack([lo,hi,hi+up,lo+up],axis=1)
    uv=np.tile([[0.,0.],[.25,0.],[.25,1.],[0.,1.]],(len(j),1,1))
    uv[:,:,0]+=local.integers(4,size=(len(j),1))*.25
    # Sort by small spatial cells to make consecutive index ranges cullable.
    cell=np.floor(lo[:,[0,2]]/8)
    order=np.lexsort((lo[:,0],cell[:,1],cell[:,0]))
    groups['Verge','Tuft']=list(zip(pts[order],uv[order],np.zeros(len(j),bool)))

def merge_line(i):
    t=(pit_exit-i)/(pit_exit-130)
    return width[i]+.18+(rightgap[i]-.18)*t*t*(3-2*t)

# C gate: the white edge line continues across the flared asphalt throat.
# Keep the regular 1 m sampling on the track, narrowing to 4 m at the wall.
C_GATE=115
GATE_LO,GATE_HI=C_GATE-2,C_GATE+2

def gate_point(i,row):
    dx=i-C_GATE
    # The first six rows coincide with the normal shoulder at either end.
    taper=(0,.70,.91,1,1,1,1,1)[row]
    shift=min(abs(dx)*.5,6-abs(dx))
    station=i-np.sign(dx)*shift*taper
    k=int(station)
    def point(j):
        edge=width[j]+left[j]
        r=(width[j]+.16,width[j]+1.05,width[j]+1.05+(left[j]-1.05)*.25,
           width[j]+1.05+(left[j]-1.05)*.5,width[j]+1.05+(left[j]-1.05)*.75,
           edge,edge+3,edge+10)[row]
        return pos(j,-r)
    return point(k)+(point(k+1)-point(k))*(station-k)


def gate_surface(i):
    for row in range(7):
        pts=[gate_point(j,r) for j,r in ((i,row),(i,row+1),(i+1,row+1),(i+1,row))]
        paved=row>=5 or C_GATE-4<=i<C_GATE+4
        mat='Lane' if paved else 'Grass'
        uv=[(p[0]/9,p[2]/9) for p in pts]
        quad(mat,pts,uv,'#Runoff' if paved or row else '#Kerb',True)


def roads():
    exit_link()
    for i in range(L):
        j=(i+1)%L
        # Follow the rubbered-in line with the texture's centre.
        def uv(k,f):
            t=k%L
            return (k*164/L,.5+(f-line[t])*.28)
        for a,b in [(-1,-.5),(-.5,0),(0,.5),(.5,1)]:
            strip('#Road','Asphalt',i,i+1,width[i]*a,width[i]*b,width[j]*a,width[j]*b,
                  uv=[uv(i,a),uv(i,b),uv(i+1,b),uv(i+1,a)])
        for side,gap in [(-1,left),(1,rightgap)]:
            def edge(k,q):
                extent,inner,outer=gravel[side]
                if q in (1,2,3) and any(a<=k<=b for a,_,_,b in traps[side]):
                    return side*(width[k]+inner[k]+(q-1)*.5*(outer[k]-inner[k]))
                return side*(width[k]+1.05+(gap[k]-1.05)*q/4)
            if side==1 and mc_lo<=i<mc_hi:
                chicane(i)
            else:
                w,v=side*width[i],side*width[j]
                curb=next((span for span in kerbs[side] if span[0]<=i<span[1]),None)
                paint='Kerb' if i//2%2 else 'Chalk'
                # Distinct worn apex blocks at T1, hairpins and Dunlop.
                if curb and ((side<0 and 610<=i<662) or
                             (side>0 and (248<=i<290 or 830<=i<858 or 1200<=i<1240))):
                    paint+='Rubber'
                merging=side==1 and 130<=i<pit_exit
                strip('#Edge','Lane' if merging else 'Paint',i,i+1,w,w+.16*side,v,v+.16*side)
                if side<0 and C_GATE-6<=i<C_GATE+6:
                    gate_surface(i)
                    continue
                apron=side==1 and (i<pit_exit or i>=pit_entry or join_start<=i<1565)
                green=(side==-1 and (i>=1950 or i<10 or 580<=i<606 or 762<=i<800)
                           or side==1 and (862<=i<866 or 1919<=i<1965 or 103<=i<120))
                paved='Lane' if merging else 'Cement'
                mat=paint if curb else ('Mint' if green else (paved if apron else 'Grass'))
                bounds=(w+.16*side,w+1.05*side,v+.16*side,v+1.05*side)
                if curb:
                    peak=.082 if curb[0] in (218,606,816,1190) else .065
                    rumble('#Kerb',mat,i,curb,*bounds,peak)
                else:
                    strip('#Kerb',mat,i,i+1,*bounds,tile=2)
                for m in range(4):
                    stone=gravel[side][0][[i,j]].max()>0 and m in (1,2)
                    mat=paved if apron else ('Stone' if stone else ('Mint' if side<0 and m==0 and (605<=i<=655 or i>=1965) else 'Grass'))
                    # Green shoulder behind the exit kerbs (33 s and 64 s).
                    if side==1 and m==0 and (816<=i<821 or 852<=i<862 or 1919<=i<1955):
                        mat='Mint'
                    strip('#Runoff',mat,i,i+1,edge(i,m),edge(i,m+1),edge(j,m),edge(j,m+1),
                          tile=5)
            if side==1 and (i>=join_start or i<pit_exit):
                a,b=edge(i,4),edge(j,4)
                for t in (0,.5):
                    strip('#Pit','Lane',i,i+1,a+t*pit_depth[i],a+(t+.5)*pit_depth[i],
                          b+t*pit_depth[j],b+(t+.5)*pit_depth[j],tile=13)
                if i>=pit_entry or i<114:
                    def guide(k):
                        # Follow the narrow throat, independent of garage depth.
                        lane=rightgap[k]+min(2,.45*pit_depth[k])
                        if k>=pit_entry:
                            u=min(1,(k-pit_entry)/(1965-pit_entry))
                        else:
                            u=1
                        return width[k]+.2+(lane-.2)*u*u*(3-2*u)
                    x,y=guide(i),guide(j)
                    strip('PitLine','Yellow',i,i+1,x,x+.13,y,y+.13,(.018,)*4)
                elif 130<=i<pit_exit:
                    x,y=merge_line(i),merge_line(j)
                    strip('PitMerge','Paint',i,i+1,x,x+.13,y,y+.13,(.018,)*4)
    # Start line, staggered grid and yellow wheel markers.
    # Two staggered rows of worn white squares at the timing line.
    for col in range(30):
        z=-7.5+col*.5
        x=.5*(col%2)
        q=[pos(0,z+dz,.018)*(1-x-dx)+pos(1,z+dz,.018)*(x+dx)
           for dx,dz in ((0,0),(0,.5),(.5,.5),(.5,0))]
        quad('Chalk',q,name='Grid')
    for offset in (-.06,1.0):
        quad('Paint',[pos(0,z,.019)+xyz(x+offset,0,0)
            for x,z in ((0,-7.5),(0,7.5),(.06,7.5),(.06,-7.5))],name='Grid')
    for k in range(13):
        i=-6-7*k
        a=(-1)**k*3.5
        for x in [a-1.25,a+1.25]:
            strip('Grid','Paint',i-2,i,x,x+.12,x,x+.12,(.02,)*4)
        for mat,j,w,l in [('Paint',i,1.3,.14),('Yellow',i-1,.60,.11)]:
            u=xyz(tangent[j,0],0,tangent[j,1])*l*.5
            quad(mat,[pos(j,a-w,.018)-u,pos(j,a+w,.018)-u,
                      pos(j,a+w,.018)+u,pos(j,a-w,.018)+u],name='Grid')
    for i in [12,335,642,956,1350,1850]:
        box('Dark',pos(i,-width[i]-left[i]+.8,5.4),(.25,.25,.25),name='@Camera%04d'%i)

def sponge_row(start,end,side,offsets):
    # Keep the visible bevel and the gaps between pads. Seams, rounding
    # and compression of the canvas are baked into the cover textures.
    section=[(.15,-.04,0),(.76,-.04,0),(.76,.84,.91),(.65,.94,1),(.15,.94,1)]
    bounds=np.rint(np.linspace(start,end,round((end-start)/3)+1)).astype(int)
    random=np.random.default_rng(7200+start+side)
    cover=0
    for a,b in zip(bounds,bounds[1:]):
        mid=(a+b)//2
        pale=(side<0 and (195<=mid<352 or 778<=mid<952 or 1158<=mid<1272 or mid>=1640)
              or side>0 and 550<=mid<705)
        mat='SpongeIvory' if pale or mid//3%7==0 else 'SpongeGold'
        cover=(cover+random.integers(1,4))%4
        mirror=random.random()<.5
        if mat=='SpongeIvory':
            # A run of printed covers below the second half of the T1 sign.
            # The first half alternates faded canvas and white replacement pads.
            if side<0 and 195<=mid<297:
                cover=0 if 227<=mid<268 else (3 if (a-start)//3%2 else 2)
                mirror=False
            elif cover==0:
                cover=1
        def cloth(u,v):
            return (1-u if mirror else u,(cover+.025+.95*v)/4)
        scale=random.uniform(.91,1.05)
        tilt=random.uniform(-.09,.09)
        thickness=random.uniform(-.055,.055)
        # Add a middle section only where a chord would cut the local bank
        # or a change of radius by more than 5 cm.
        def base(k):
            return pos(k,side*offsets[k])
        chord=base(a)+(base(b)-base(a))*(mid-a)/(b-a)
        stations=(a,mid,b) if np.linalg.norm(base(mid)-chord)>.05 else (a,b)
        for k in stations:
            u=(k-a)/(b-a)
            inset=.026 if k==a else (-.026 if k==b else 0)
            along=xyz(tangent[k,0],0,tangent[k,1])
            across=-side*xyz(lateral[k,0],0,lateral[k,1])
            start_point=base(k)+inset*along
            ring=[]
            for d,h,_ in section:
                depth=d+thickness*(d-.15)/.61
                top=h*(scale+tilt*(u-.5))
                ring.append(start_point+across*depth+xyz(0,top,0))
            if k in (a,b):
                for n in range(1,len(section)-1):
                    ids=(0,n,n+1)
                    quad(mat,[ring[t] for t in ids],[cloth(.21*section[t][0],section[t][2]) for t in ids],
                         'Sponge',flip=(k==b) != (side>0))
            if k>a:
                for n,(_,_,v) in enumerate(section):
                    m=(n+1)%len(section)
                    w=section[m][2]
                    if v==w:
                        v,w=.72,.92
                    quad(mat,[prev[n],ring[n],ring[m],prev[m]],
                         [cloth(last,v),cloth(u,v),cloth(u,w),cloth(last,w)],'Sponge',side>0)
            prev,last=ring,u


# Centreline stations in metres. Left/right looking in driving direction.
# Post height is measured from the local wall toe. A positive return height
# adds an inward arm. The home straight wraps through the timing line.
# R35 2:37–2:49 (T1 and S), 2:52–3:07 (hairpin to 80R), 3:13–3:30 (return).
# In the 1920 x 1032 T1 aerial the solid screen's shadow begins at
# (844,620), about 160 m from the start gantry at 5 px per metre.
HOME_SCREEN=160
FENCE_RUNS = {
    -1: [(299,406,2.66,0), (704,810,2.41,0), (810,871,3.05,0),
         (876,1124,3.19,.65), (1304,1368,3.26,.66), (1368,1524,3.18,0),
         (1676,1710,2.32,.36), (1718,1787,2.72,.43),
         (1787,1842,2.63,0), (1842,1880,3.08,.58),
         (1880,L+79,3.25,0), (79,GATE_LO,3.19,.65), (GATE_HI,HOME_SCREEN,3.19,.65)],
     1: [(168,269,2.31,.38), (304,412,2.55,0), (412,557,2.85,0),
         (557,647,2.87,.47), (647,702,2.03,0),
         (960,1036,2.84,0), (1036,1104,3.12,.58), (1320,1494,3.22,.66)]
}


def catch_fences():
    # Space uprights by distance along the actual barrier. On a hairpin
    # the inner and outer rails have very different lengths per station.
    for side,gap in [(-1,left),(1,rightgap)]:
        offsets=width+gap
        if side>0:
            offsets=offsets+np.where(s<pit_exit,pit_depth,0)

        def point(k,h,reach=0):
            inward=-side*xyz(lateral[k,0],0,lateral[k,1])
            return pos(k,side*offsets[k],h)+inward*(reach-.21)

        def edge(k,a,b,depth,name):
            # The front of the tube is printed on the net. The only extra
            # geometry is its thickness as seen looking along the fence.
            r=xyz(lateral[k,0],0,lateral[k,1])*(depth*.5)
            quad('Steel',[a-r,a+r,b+r,b-r],name=name)

        posts={}
        for start,end,post,kick in FENCE_RUNS[side]:
            stations=np.arange(start,end+1)%L
            distance=lengths(np.array([point(k,0) for k in stations]))
            bays=round(distance[-1]/3.85)
            target=np.linspace(0,distance[-1],bays+1)
            anchors=stations[np.searchsorted((distance[:-1]+distance[1:])/2,target)]
            for k in anchors:
                posts[k]=max(posts.get(k,0),post)
                if kick:
                    edge(k,point(k,post-.03),point(k,post+kick,kick*.53),.095,'FenceArm')
            for i,j in zip(anchors,anchors[1:]):
                def screen(name,mat,h,y,r=0,t=0):
                    quad(mat,[point(i,h,r),point(j,h,r),point(j,y,t),point(i,y,t)],
                         [(0,h/1.7),(1,h/1.7),(1,y/1.7),(0,y/1.7)],name,side>0)

                screen('SafetyMesh','Net',.97,post)
                # Low rail beneath the green plates on the home straight.
                if side<0 and j<=HOME_SCREEN and i<j:
                    quad('Steel',[point(i,1.57,.16),point(j,1.57,.16),
                                  point(j,1.63,.16),point(i,1.63,.16)],name='HomeRail')
                    quad('Mint',[point(i,1.63,.16),point(j,1.63,.16),
                                 point(j,1.63),point(i,1.63)],name='HomeRail')
                if kick:
                    screen('SafetyMesh','Net',post,post+kick,0,kick*.53)
                    screen('Cable','Steel',post+kick-.04,post+kick,.53*kick+.03,.53*kick+.03)
                # Only the top cable needs its own silhouette at a distance.
                screen('Cable','Steel',post-.04,post,.03,.03)
        for k,h in posts.items():
            edge(k,point(k,.93),point(k,h+.015),.105,'FencePost')
            if side<0 and 810<=k<864:
                strut(point(k,h-.03),point(k,-.2,-1.29),.08,'FenceBrace')


def barriers():
    catch_fences()
    cushions={-1:[(185,383),(461,536),(688,825),(825,864),(876,952),
                  (980,1280),(1296,1385),(1608,1850),(1850,1964)],
               1:[(302,480),(550,800),(962,1152),(1494,join_start)]}
    # side, first station, end, module length, bottom, top, material
    signs=[(-1,0,108,4,.09,.91,'Wing'),(-1,1965,L,4,.09,.91,'Wing'),
           (-1,195,239,11,1.1,3.85,'Yokohama'),
           (-1,239,299,12,1.1,3.85,'Advan')]
    # Cross sections in metres, positive depth towards the track.
    wall=[(.12,-.12),(.12,.94),(.07,1),(-.16,1),(-.16,-.12)]
    beam=[(.02,-.1)]
    for row in range(3):
        for k in range(4):
            beam.append((.085 if k%2 else .02,(4*row+k)*.084))
    beam.extend([(.02,1.008),(-.09,1.008),(-.09,-.1)])
    for side,gap in [(-1,left),(1,rightgap)]:
        offsets=width+gap
        if side==1:
            offsets=offsets+np.where((s>=join_start)|(s<pit_exit),pit_depth,0)
        for start,end in cushions[side]:
            sponge_row(start,end,side,offsets)
        for i in range(L):
            if side==1 and (exit_start<=i<exit_end or join_start<=i<join_end):
                continue
            if side<0 and GATE_LO<=i<GATE_HI:
                continue
            j=(i+1)%L
            def point(k,d,h):
                return pos(k,side*offsets[k],h)-side*d*xyz(lateral[k,0],0,lateral[k,1])
            def advert(mat,u,length,low,high):
                a,b=u/length,(u+1)/length
                if side>0:
                    a,b=1-a,1-b
                quad(mat,[point(i,.17,low),point(j,.17,low),
                          point(j,.17,high),point(i,.17,high)],
                     [(a,0),(b,0),(b,1),(a,1)],'Advert',side>0)
            def panel(name,mat,section,tile=4):
                u=i%tile/tile
                for (d,h),(e,y) in zip(section,section[1:]):
                    v=y if abs(y-h)>.02 else h+abs(d-e)
                    quad(mat,[point(i,d,h),point(j,d,h),point(j,e,y),point(i,e,y)],
                         [(u,h),(u+1/tile,h),(u+1/tile,v),(u,v)],name,side>0)
            concrete=(side<0 and (i<195 or i>=1918 or 1144<=i<1272)
                      or side>0 and (i<124 or 460<=i<670))
            panel('#Barrier','Wall' if concrete else 'Armco',wall if concrete else beam,5)
            # R35 2:40–2:44. Stepped screens end at the marshal opening.
            # A solid backing and narrow cap continue behind the black signs.
            if side<0 and (HOME_SCREEN<=i<190 or 195<=i<299):
                cap=point(min(190,i-i%4+4),-.13,3.85)[1] if i<190 else None
                top=cap-point(i,-.13,0)[1] if cap is not None else 4.13
                end_top=cap-point(j,-.13,0)[1] if cap is not None else top
                u=i%4/4
                for mat,d,low,high in [('Acoustic',-.13,.94,.94),('Steel',-.10,top-.08,end_top-.08)]:
                    quad(mat,[point(i,d,low),point(j,d,high),point(j,d,end_top),point(i,d,top)],
                         [(u,0),(u+.25,0),(u+.25,3),(u,3)],'SoundWall')
                if i<190 and i%4==0:
                    box('Steel',point(i,-.08,(top+.94)/2),
                        (.115,top-.84,.13),tangent[i],'SoundWall')
            # R35 3:09–3:14. A short opening divides the battened wall and
            # the lower return. The tall back-straight fence begins later.
            if side<0 and (1144<=i<1240 or 1243<=i<1272):
                top=3.95 if i<1240 else 3.28
                if i<1240:
                    u=(i-1144)%4/4
                    detail('ScreenGrid','screen',[point(i,-.13,.94),point(j,-.13,.94),
                           point(j,-.13,top),point(i,-.13,top)],part=(u,u+.25))
                else:
                    panel('SoundWall','Acoustic',[(-.13,.94),(-.13,top)])
                panel('SoundWall','Steel',[(-.10,top-.08),(-.10,top)])
                start=1144 if i<1240 else 1243
                if (i-start)%4==0:
                    box('Steel',point(i,-.08,(top+.94)/2),
                        (.115,top-.84,.13),tangent[i],'SoundWall')
            # R35 3:04–3:08. Pale screening behind the curled 80R fence,
            # ending before the braking area. The opposite side stays open.
            if side<0 and 881<=i<1124:
                panel('Windbreak','Wall',[(-.36,.91),(-.36,2.13)],5)
            # Open below the raised acoustic panels, then a low dark skirt
            # with clear wire mesh above. The inside of Dunlop stays open.
            if side<0 and 1304<=i<1524:
                low,high=(1.37,2.69) if i<1388 else (.9,1.87)
                panel('Windbreak','Acoustic' if i<1388 else 'Dark',[(-.34,low),(-.34,high)])
                panel('Windbreak','Steel',[(-.31,high-.05),(-.31,high)])
            for where,start,end,span,low,high,mat in signs:
                if side==where and start<=i<end:
                    advert(mat,(i-start)%span,span,low,high)
                    if low>1 and (i-start)%3==0:
                        box('Steel',point(i,0,high/2),(.11,high,.11),tangent[i],'SignPost')
            # The fixings on the course side are in Armco.dds. A second
            # row of solid posts would be buried inside the barrier.
            if side==1 and (i>=1970 or i<130):
                outer=offsets
                offsets=width+rightgap
                if 121<=i<130:
                    # Corrugations on both sides of the divider.
                    profile=beam[:-2]
                    panel('#Divider','Armco',profile+[(-d,h) for d,h in reversed(profile)])
                    if i%2==0:
                        box('Steel',point(i,0,.5),(.11,1.04,.12),tangent[i],'DividerPost')
                else:
                    panel('#Divider','Wall',wall)
                if i<24:
                    advert('PitBlue' if i%12<4 else 'Wing',i%4,4,.09,.91)
                elif i<120:
                    # The blue panels end just beyond the signal (67-69 s).
                    u=i%12
                    if u<4:
                        advert('Potenza',u,4,.09,.91)
                    else:
                        advert('Bridgestone',(u-4)%4,4,.09,.91)
                offsets=outer

def strut(a,b,size,name,mat='Steel'):
    axis=(b-a)/np.linalg.norm(b-a)
    u=np.cross(axis,xyz(0,1,0) if abs(axis[1])<.95 else xyz(1,0,0))
    u*=size*.5/np.linalg.norm(u)
    v=np.cross(axis,u)
    ring=[-u-v,u-v,u+v,-u+v]
    quad(mat,[a+r for r in reversed(ring)],name=name)
    quad(mat,[b+r for r in ring],name=name)
    for p,q in zip(ring,ring[1:]+ring[:1]):
        quad(mat,[a+p,a+q,b+q,b+p],name=name)


def sign_face(name,mat,c,direction,w,h,v=(0,1),u=(0,1)):
    a=xyz(-direction[1],0,direction[0])*w*.5
    b=xyz(0,h*.5,0)
    quad(mat,[c-a-b,c+a-b,c+a+b,c-a+b],
         [(u[0],v[0]),(u[1],v[0]),(u[1],v[1]),(u[0],v[1])],name)


def pit_print(name,label,c,direction,w,h):
    # Pixel bounds from pit_signs(), with an inset to avoid bleeding at distance.
    l,t,r,b={'TC':(8,8,2040,352),'Battlax':(8,386,2040,628),
             'Coke':(8,678,1008,1016),'Mazda':(1036,678,2040,1016)}[label]
    sign_face(name,'PitSigns',c,direction,w,h,(1-b/1024,1-t/1024),(l/2048,r/2048))


def start_gate():
    def p(x,y,z):
        return pos(0)+xyz(x,y,z)
    for z in (-10.94,9.5):
        # Each leg is a single painted tube with two circumferential collars.
        for k in range(16):
            a,b=k*pi/8,(k+1)*pi/8
            for r,lo,hi in ((.31,-.35,7.3),(.335,1.72,1.79),(.335,4.09,4.16)):
                quad('Paint',[p(r*cos(t),y,z+r*sin(t)) for t,y in
                              ((a,lo),(a,hi),(b,hi),(b,lo))],name='Gate')
    box('Wall',p(0,6.66,-.65),(1.22,1.32,22),name='Gate')
    for side in (-1,1):
        sign_face('Gate','GateFace',p(.65*side,6.66,-.65),(-side,0),22,1.32)
        box('Steel',p(.53*side,5.94,-.65),(.12,.13,22),name='Gate')
    for z in np.arange(-11,10,.8):
        box('Steel',p(0,5.93,z),(1.16,.13,.09),name='Gate')
    # Downward extension under the left orange panel. Clear over 4.5 m.
    box('Dark',p(-.26,5.26,-3.16),(.6,1.26,1.34),name='Gate')
    for z in (-3.77,-2.55):
        box('Steel',p(-.58,5.26,z),(.06,1.28,.06),name='Gate')
    for y in np.arange(4.75,5.84,.17):
        box('Steel',p(-.585,y,-3.74),(.065,.075,.075),name='Gate')
    # At 4.96 s the signal remains ahead after passing under the banner.
    mast=14
    box('Wall',p(mast,2.45,9.5),(.26,5.2,.26),name='StartSignal')
    box('Paint',p(mast,4.44,8.91),(.84,.16,1.96),name='StartSignal')
    box('Dark',p(mast,5.32,8.64),(.62,1.6,1.63),name='StartSignal')
    for y in (3.25,4.31):
        box('Paint',p(mast,y,9.5),(1.63,.13,1.65),name='StartSignal')
    box('Kerb',p(mast,3.78,9.5),(1.55,.97,1.56),name='StartSignal')
    pit_print('StartSignal','Coke',p(mast-.787,3.78,9.5),(1,0),1.56,.95)
    pit_print('StartSignal','Coke',p(mast,3.78,8.71),(0,1),1.55,.95)
    for z in (8.12,8.64,9.16):
        for y in (4.82,5.32,5.82):
            for k in range(12):
                a,b=k*pi/6,(k+1)*pi/6
                quad('Mint' if y<5 else 'Glass',[p(mast-.33,y,z)]+[
                    p(mast-.33,y+.185*sin(t),z+.185*cos(t)) for t in (a,b)],
                    [(0,0),(1,0),(0,1)],'StartSignal')
            box('Dark',p(mast-.46,y+.209,z),(.34,.035,.44),name='StartSignal')


def steps(name,foot,axis,side,w,rows,depth,rise,*,flare=0,bays=1,pale=False):
    """Continuous stepped silhouette. A bay count of zero is a plain stair."""
    across=xyz(axis[0],0,axis[1])
    back=side*xyz(-axis[1],0,axis[0])
    up=xyz(0,rise,0)
    def point(j,x):
        return foot+j*(depth*back+up)+x*(w+j*flare)*across
    cuts=[-.5]
    for k in range(1,bays):
        cuts.extend([k/bays-.5-.56/w,k/bays-.5+.56/w])
    cuts.append(.5)
    for j in range(rows):
        for i,(a,b) in enumerate(zip(cuts,cuts[1:])):
            l,r=point(j,a),point(j,b)
            front=[l,r,r+up,l+up]
            tread=[l+up,r+up,point(j+1,b),point(j+1,a)]
            if bays and i%2==0:
                repeats=max(1,round((b-a)*w/4))
                if pale:
                    # Use the grey reveal and enamel below the blue slats.
                    for pts,top,bottom in [(front,682,748),(tread,701,747)]:
                        lo,hi=1-bottom/1024,1-top/1024
                        quad('SitePanel',pts,[(0,lo),(repeats,lo),(repeats,hi),(0,hi)],name,side>0)
                else:
                    detail(name,'riser',front,repeats,side>0)
                    detail(name,'seat',tread,repeats,side>0)
            else:
                for pts in (front,tread):
                    quad('Cement',pts,name=name,flip=side>0)
        for end in (-.5,.5):
            p=point(j,end)
            quad('Cement',[p,p+up,point(j+1,end)],[(0,0),(0,1),(1,1)],name,side*end<0)
    quad('Steel',[point(0,-.5),point(0,.5),point(rows,.5),point(rows,-.5)],
         name=name,flip=side<0)


def dunlop_arch():
    # Four sections of open bleachers, exposed below the yellow signs.
    roof=[(1014,969),(1026,960),(1039,952),(1053,946),(1068,942)]
    for a,b in zip(roof,roof[1:]):
        origin,axis,w=roof_axis(a,b)
        part=facade(origin,axis,-1,'DunlopBuilding')
        part('Wall',0,-.82,0,w,3.42,5.6)
        normal=np.array([axis[1],-axis[0]])
        foot=origin+xyz(-2.8*normal[0],.84,-2.8*normal[1])
        steps('DunlopBuilding',foot,axis,-1,w+.2,7,.8,.31)
        for y in (1.6,2.06):
            part('Paint',0,y,-2.84,w,.058,.07)
        part('Steel',0,4.1,-2.9,w-.08,1.24,.18)
        for x in (-w*.44,0,w*.44):
            part('Paint',x,1.97,-2.77,.102,4.29,.102)
            part('Paint',x,3.37,2.69,.082,1.24,.082)
        part('Paint',0,3.93,2.69,w+.34,.082,.082)
        c=origin+xyz(-3.04*normal[0],4.1,-3.04*normal[1])
        sign_face('TrackSign','Dunlop',c,normal,w-.13,1.22)
    # Only the upper facade and the distinctive rising roofline show over
    # the last section of seating from the first hairpin exit.
    origin,axis,w=roof_axis((1042,932),(1074,924))
    part=facade(origin,axis,-1,'DunlopBuilding')
    part('Paint',0,3.69,0,w,3.13,1.58)
    part('Glass',0,4.74,-.8,w-.76,.67,.084)
    def edge(x,y,z):
        dx,dz=x*axis+z*np.array([axis[1],-axis[0]])
        return origin+xyz(dx,y,dz)
    for x in np.linspace(-w/2,w/2,6):
        h=5.45+2.12*(x/w+.5)
        part('Paint',x,(h+4)/2,-.94,.15,h-4,.15)
    for z in (-1.46,1.22):
        strut(edge(-w/2-.25,5.45,z),edge(w/2+.25,7.57,z),.24,'DunlopBuilding')
    quad('Steel',[edge(x,y,z) for x,y,z in [(-w/2,5.45,-1.46),(w/2,7.57,-1.46),
                   (w/2,7.57,1.22),(-w/2,5.45,1.22)]],name='DunlopBuilding',flip=True)
    i=873
    forward=xyz(tangent[i,0],0,tangent[i,1])
    def arch(k,r,x):
        t=k*pi/48
        return pos(i,r*cos(t),-.12+.8*r*sin(t))+forward*x
    for k in range(48):
        for side in (-1,1):
            x=side*1.48
            u,v=[.5+side*(t/48-.5) for t in (k,k+1)]
            quad('TireFace',[arch(k,10,x),arch(k+1,10,x),arch(k+1,13,x),arch(k,13,x)],
                 [(u,0),(v,0),(v,1),(u,1)],'DunlopArch',side<0)
        for r in (10,13):
            quad('Tread',[arch(k,r,-1.48),arch(k,r,1.48),
                          arch(k+1,r,1.48),arch(k+1,r,-1.48)],
                 [(0,k/4),(1,k/4),(1,(k+1)/4),(0,(k+1)/4)],'DunlopArch',r==10)
        if 14<=k<34:
            for side in (-1,1):
                a,b=[arch(t,10.05,1.45*side) for t in (k,k+1)]
                low_a,low_b=a.copy(),b.copy()
                low_a[1]=low_b[1]=pos(i,0,5.9)[1]
                quad('Yellow',[low_a,low_b,b,a],name='DunlopArch',flip=side<0)
    box('Yellow',pos(i,0,5.87),(2.91,.1,12.18),tangent[i],'DunlopArch')
    for side in (-1,1):
        sign_face('DunlopArch','Dunlop',pos(i,0,6.8)+forward*1.51*side,
                  -side*tangent[i],4.7,1.04)
        for j in (871,874):
            box('Yellow',pos(j,9.44*side,.44),(2.98,.91,1.04),tangent[j],'ArchFoot')
            sign_face('ArchFoot','Dunlop',pos(j,8.88*side,.46),
                      side*lateral[j],2.92,.7)


# One shared row between the second hairpin approach and the back straight.
# Estimated from the four passes at 50-54 s, ending before the MC link.
light_stations=(1388,1429,1470,1511)

def streetlights():
    for i in light_stations:
        # Continue the median centreline as the opposite verge curves away.
        base=pos(i,width[i]+rightgap[i]+4.2)
        tip=base+xyz(0,9.8,0)
        strut(base-xyz(0,.3,0),tip,.15,'Streetlight')
        box('Steel',base+xyz(0,.6,0),(.27,1.5,.27),tangent[i],'Streetlight')
        for sign in (-1,1):
            axis=lateral[i]*sign
            d=xyz(axis[0],0,axis[1])
            prev=tip
            for t in np.linspace(pi/8,pi/2,4):
                end=tip+d*1.52*(1-cos(t))+xyz(0,1.15*sin(t),0)
                strut(prev,end,.085,'Streetlight')
                prev=end
            c=end+d*.32
            box('Steel',c,(.86,.21,.41),axis,'Streetlight')
            box('Chalk',c-xyz(0,.125,0),(.72,.09,.34),axis,'Streetlight')


def pit_release():
    # R35 0:42-0:54. Static signal in the release phase.
    r=width[121]+rightgap[121]
    c=pos(121,r)
    box('Wall',c-xyz(.02,-.45,0),(.08,1.06,.28),name='#Divider')
    box('Steel',c+xyz(0,1.8,0),(.075,1.74,.075),name='PitSignal')
    box('Steel',c+xyz(0,1.6,0),(.22,1.12,.42),name='PitSignal')
    box('Dark',c+xyz(-.13,1.6,0),(.04,1.08,.39),name='PitSignal')
    for y,mat in [(1.24,'Mint'),(1.6,'Dark'),(1.96,'Dark'),(2.56,'PitLimit')]:
        radius=.2 if mat=='PitLimit' else .146
        hub=c+xyz(-.21,y,0)
        def rim(k):
            a=k*pi/12
            return xyz(0,sin(a),cos(a))
        for k in range(24):
            a,b=rim(k),rim(k+1)
            uv=[(.5+.5*v[2],.5+.5*v[1]) for v in (xyz(0,0,0),a,b)]
            p,q=hub+radius*a,hub+radius*b
            quad(mat,[hub,p,q],uv,'PitSignal')
            if mat!='PitLimit':
                back=xyz(.08,0,0)
                quad('Steel',[p,q,q+back,p+back],name='PitSignal')
            if mat=='PitLimit' or k<12:
                lip=xyz(.05 if mat=='PitLimit' else -.17,0,0)
                quad('Dark',[p,q,q+lip,p+lip],name='PitSignal',flip=lip[0]<0)
    # Transverse stop marking and return of the short guardrail.
    a,b=pos(119,r+.22,.019),pos(119,pit_outer[119]-.2,.019)
    delta=.28*(pos(120)-pos(119))
    quad('Paint',[a,b,b+delta,a+delta],name='PitStop')
    box('Steel',pos(130,width[130]+rightgap[130],.48),(.18,1.04,.22),name='#Divider')
    for i in (135,143,151):
        foot=pos(i,merge_line(i)+.065)
        box('Dark',foot+xyz(0,.034,0),(.34,.068,.34),name='MergeCone')
        for k in range(12):
            def edge(h,j):
                a=j*pi/6
                r=.14-.21*h
                return foot+xyz(r*cos(a),h,r*sin(a))
            for a,b,mat in [(.06,.31,'Kerb'),(.31,.4,'Paint'),(.4,.58,'Kerb')]:
                quad(mat,[edge(a,k),edge(b,k),edge(b,k+1),edge(a,k+1)],name='MergeCone')

def c_gate():
    name='CGate'
    up=xyz(0,1,0)
    def at(i,d,h=0):
        return pos(i,-width[i]-left[i]-d,h)
    def frame(a,b,t=.09):
        strut(a,b,t,name,'Mint')

    # Fold the green leaves back against the fence. Neither the rails nor
    # the collision wall cross the opening.
    for end,side in ((GATE_LO,-1),(GATE_HI,1)):
        k=end+side*2
        for j in (end,k):
            frame(at(j,.32,0),at(j,.32,3.13),.12)
        for h in (.15,1.42,3.06):
            frame(at(end,.32,h),at(k,.32,h))
        frame(at(end,.32,1.5),at(k,.32,2.95),.062)
        frame(at(end,.39,2.6),at(k,1.32,.08),.1)
        # Cap the exposed end of the wall with two stacked cushions.
        for h in (.26,.78):
            box('Paint',at(end,.12,h)+xyz(.52*side,0,0),(1.04,.49,.66),name=name)
        # Side returns protect the edges of the paved holding area.
        j=C_GATE+side*6
        for d in (0,3,6,10):
            frame(at(j,d),at(j,d,1.76),.12)
        for d,e in ((0,3),(3,6),(6,10)):
            a,b=at(j,d),at(j,e)
            quad('Wall',[a,b,b+up*.55,a+up*.55],name='#Barrier',flip=side>0)
            band(name,'rail',(a+b)/2+up*1.12,(0,1),side,abs(e-d),1.18,2)
        frame(at(j,0,1.73),at(j,10,1.73))
    # Use whole covers instead of cutting a four-metre print at the gate.
    for a,b in ((108,111),(111,GATE_LO),(GATE_HI,120)):
        for h in (.26,.78):
            start,finish=at(a,-.19,h),at(b,-.19,h)
            strut(start+xyz(.01,0,0),finish-xyz(.01,0,0),.49,name,'Paint')
        quad('Wing',[at(a,-.45,.04),at(b,-.45,.04),at(b,-.45,1.01),at(a,-.45,1.01)],
             name=name)
    # Far fence and the yellow hatched clear zones on the paddock side.
    for i in range(C_GATE-6,C_GATE+6):
        a,b=at(i,10),at(i+1,10)
        quad('Wall',[a,b,b+up*.55,a+up*.55],name='#Barrier')
        detail(name,'rail',[a+up*.5,b+up*.5,b+up*1.76,a+up*1.76])
        frame(a+up*1.76,b+up*1.76)
        if i%3==1:
            frame(a,a+up*1.8,.11)
        for d in (2.3,8.2):
            if d<3 and GATE_LO-1<=i<GATE_HI:
                continue
            quad('Yellow',[at(i,d,.02),at(i,d+.09,.02),
                           at(i+1,d+.09,.02),at(i+1,d,.02)],name=name,flip=True)
            a,b=at(i,d,.025),at(i+1,d+1.18,.025)
            dz=xyz(0,0,-.12)
            quad('Yellow',[a,a+dz,b+dz,b],name=name,flip=True)


def track_furniture():
    c_gate()
    pit_release()
    start_gate()
    dunlop_arch()
    streetlights()
    # The first 50 M plate is one panel before the acoustic screen.
    for turn,side,count in [(HOME_SCREEN-3+50,-1,3),(589,1,2),(807,-1,2),(1180,-1,3),(1723,-1,4)]:
        for n in range(50,50*count+1,50):
            i=turn-n
            w=.73 if n==50 else .95
            mesh=any(a<=i<b or a<=i+L<b for a,b,_,_ in FENCE_RUNS[side])
            # Plates project inward from the mesh. In the unmeshed runs
            # the bottom edge rests directly on the barrier cap.
            edge=width[i]+(left if side<0 else rightgap)[i]
            r=side*(edge+(.22 if mesh else .07)-w/2)
            c=pos(i,r,1.88 if mesh else 1.25)
            box('Steel',c,(.036,.51,w),tangent[i],'BrakeBoard')
            sign_face('BrakeBoard','M'+str(n),c-.021*xyz(tangent[i,0],0,tangent[i,1]),
                      tangent[i],w,.51)


def roof_axis(a,b):
    # Endpoints of a roof centreline in the original 2471 x 1710 photo.
    start,end=aerial(*a),aerial(*b)
    length=np.linalg.norm(end-start)
    return (start+end)/2,(end-start)[[0,2]]/length,length


def facade(origin,axis,side,name):
    # Local x follows the facade, z points away from the track. Flush
    # details have no depth and use a strip on the outward-facing wall.
    outward=side*np.array([-axis[1],axis[0]])
    def part(mat,x,y,z,w,h,d=None,*,repeat=1):
        dx,dz=axis*x+outward*z
        c=origin+xyz(dx,y,dz)
        if d is None:
            band(name,mat,c,axis,side if z<=0 else -side,w,h,repeat)
        else:
            box(mat,c,(w,h,d),axis,name)
    return part


def building(i,side,offset,name):
    origin=pos(i,side*(width[i]+(left if side<0 else rightgap)[i]+offset))
    return facade(origin,tangent[i],side,name)


def corner_scenery():
    # Small marshal shelters in the screen openings and on the approaches
    # to the S and Dunlop. Keep sight lines through the fronts (2:46, 2:57).
    for i,side in ((192,-1),(342,-1),(704,1),(1241,-1)):
        hut=building(i,side,2.35,'TurnPost')
        hut('Wall',0,.06,0,3.6,2.76,2.85)
        hut('Dark',0,2.18,1.26,3.55,1.55,.14)
        for x in (-1.72,1.72):
            for z in (-1.31,1.31):
                hut('Steel',x,2.14,z,.11,1.7,.11)
        hut('Steel',0,3.04,0,4.84,.21,3.95)

    # R35 1:59-2:03. Flat, independently supported signs outside the hairpin.
    for i,side,mat,w,h in [(651,1,'Bridgestone',19,4.2),(664,1,'Matsunaga',15,3.9),
                            (678,1,'Circuit',15,3.9),(692,1,'GTBoard',15,4.1),
                            (1864,-1,'Wakos',15,3.2)]:
        r=side*(width[i]+(left if side<0 else rightgap)[i]+3.5)
        board=building(i,side,3.5,'CornerBoard')
        board('Steel',0,1.55+h/2,.14,w+.12,h+.12,.2)
        for x in (-w*.4,0,w*.4):
            board('Steel',x,-1.3,.14,.21,6,.19)
        sign_face('CornerBoard',mat,pos(i,r,1.55+h/2),side*lateral[i],w,h)
        if side>0 and mat!='GTBoard':
            # The rear frames are visible on the approach to the final bend.
            for x in np.arange(-w/2+.35,w/2,3.5):
                board('Steel',x,1.55+h/2,.31,.13,h,.16)
            for y in (1.7,1.55+h/2,1.4+h):
                board('Steel',0,y,.33,w,.11,.14)
        if mat=='GTBoard':
            # The reverse faces the approach to the final turn (2:29).
            c=pos(i,r,1.55+h/2)+.29*xyz(lateral[i,0],0,lateral[i,1])
            sign_face('BoardBack','Circuit',c,-lateral[i],w,h)

    # Open-sided marshal shelter behind the first hairpin catch fence.
    hut=building(610,1,3.7,'HairpinPost')
    hut('Cement',0,-2.2,0,4.4,6.8,3.4)
    hut('Wall',0,1.68,0,4.3,1,3.3)
    hut('Dark',0,2.91,1.53,4.3,1.55,.12)
    for x in (-2,0,2):
        for z in (-1.5,1.5):
            hut('Steel',x,2.95,z,.13,1.7,.13)
    hut('Paint',0,3.82,0,5.5,.16,4.6)
    hut('Steel',0,4,0,5.8,.2,4.9)

    # R35 2:29-2:32. Low covered bleachers with open sight lines under the roof.
    roof=[(937,1443),(915,1444),(893,1442),(871,1438),(850,1432)]
    for a,b in zip(roof,roof[1:]):
        origin,axis,w=roof_axis(a,b)
        stand=facade(origin+xyz(0,2,0),axis,-1,'FinalStand')
        stand('Wall',0,-2.3,0,w,6.6,5)
        foot=origin+xyz(-2.4*axis[1],2.99,2.4*axis[0])
        steps('FinalStand',foot,axis,-1,w,6,.8,.29)
        stand('Paint',0,3.12,2.43,w,1.18,.13)
        stand('Blue',0,3.42,2.35,w,.34,.05)
        for x in (-w*.44,0,w*.44):
            for z in (-2.4,2.4):
                stand('Paint',x,3.4,z,.16,5,.16)
            stand('Paint',x,5.83,0,.15,.31,6)
        stand('rail',0,1.62,-2.44,w,1.05,repeat=round(w/5))
        for z in (-2.9,0,2.9):
            stand('Steel',0,6,z,w,.21,.13)
        stand('Wall',0,6.17,0,w+.3,.19,6)
        stand('Steel',0,6.31,0,w+.4,.11,6.2)

    # The pale facade just past the blue board, visible through the mesh.
    origin,axis,w=roof_axis((717,1324),(696,1290))
    shed=facade(origin+xyz(0,1,0),axis,-1,'FinalShed')
    shed('Wall',0,-.75,0,w,9.5,28)
    shed('Steel',0,4.14,0,w+.8,.28,28.8)
    shed('Paint',0,3.88,-14.33,22.8,.25,.15)
    for x in range(-10,11,4):
        shed('Steel',x,1.85,-14.08,.11,4.2,.16)
    for x in (-6,0,6):
        shed('Dark',x,1.7,-14.02,4.8,2.35,.06)
        shed('Steel',x,2.98,-14.4,5.2,.15,1)

    # Speed limit on the leading end of the pit divider (2:35).
    c=pos(1970,width[1970]+rightgap[1970],.5)
    box('Dark',c,(.74,1.04,.91),tangent[1970],'PitNose')
    sign_face('PitNose','PitLimit',c-xyz(.4,0,0),tangent[1970],.79,.79)


def back_straight():

    # Open marshal platform just before the MC merge (54 s).
    post=building(1504,1,3.2,'MarshalPost')
    for x in (-2.18,2.18):
        for z in (-1.71,1.71):
            post('Steel',x,.56,z,.17,3.4,.17)
        for y in (2.72,3.18):
            post('Steel',x,y,0,.085,.065,3.54)
    post('Steel',0,2.28,0,5.1,.2,4.1)
    post('Wall',0,2.86,.48,3.6,1,2.7)
    post('Dark',0,3.98,.48,3.62,1.24,2.72)
    post('Paint',0,4.69,0,5.5,.18,4.6)
    post('Steel',0,4.85,0,6.1,.16,5.2)
    ridge=pos(1504,width[1504]+rightgap[1504]+3.2,5.85)
    eaves=[ridge+xyz(x,-.92,z) for x,z in
           (u*tangent[1504]+v*lateral[1504] for u,v in
            ((-3.05,-2.6),(3.05,-2.6),(3.05,2.6),(-3.05,2.6)))]
    for a,b in zip(eaves,eaves[1:]+eaves[:1]):
        quad('Steel',[b,a,ridge],[(0,0),(1,0),(.5,1)],'MarshalPost')
    for x in (-2.4,2.4):
        for z in (-1.9,1.9):
            post('Steel',x,3.48,z,.1,2.3,.1)
        for y in (2.78,3.24):
            post('Steel',x,y,0,.06,.06,3.8)
    for x in (-1.8,0,1.8):
        post('Paint',x,3.98,-.9,.09,1.25,.09)
    for y in (2.78,3.24):
        post('Steel',0,y,-1.9,4.8,.06,.06)

    # Long green facade beyond the braking markers (56-58 s).
    origin,axis,w=roof_axis((1040,1432),(983,1462))
    shed=facade(origin,axis,-1,'TrackBuilding')
    shed('Mint',0,.95,0,w,8.7,17)
    # Shallow barrel roof. Close the two arched ends, without an interior.
    def roof_point(x,z,drop=0):
        dx,dz=axis*x+np.array([axis[1],-axis[0]])*z
        return origin+xyz(dx,5.46+1.85*(1-(z/9)**2)-drop,dz)
    for z in range(-9,9,2):
        quad('Mint',[roof_point(x,r) for x,r in
             ((-w/2-.3,z),(w/2+.3,z),(w/2+.3,z+2),(-w/2-.3,z+2))],name='TrackBuilding')
        for end in (-1,1):
            x=end*w/2
            a,b=[roof_point(x,r) for r in (z,z+2)]
            quad('Mint',[a*xyz(1,0,1)+xyz(0,5.28,0),b*xyz(1,0,1)+xyz(0,5.28,0),
                         b,a],name='TrackBuilding',flip=end<0)
            strut(roof_point(x+end*.31,z,.04),roof_point(x+end*.31,z+2,.04),
                  .135,'TrackBuilding','Paint')
    shed('Paint',0,5.21,-8.9,w+.6,.19,.16)
    shed('Mint',0,5.35,-8.9,w+.6,.27,.21)
    for x in range(-18,19,3):
        shed('Dark',x,3.96,-8.5,2.84,1.12,.1)
        shed('Steel',x,3.96,-8.57,.08,1.12,.08)
    for x in (-12,0,12):
        shed('Steel',x,1.42,-8.5,5.4,2.9,.14)
        shed('Paint',x,3,-9.1,5.8,.12,1.5)


def sheet_roof(origin,axis,w,d,rise,colour,name):
    # Ridge along the local x-axis. UV gutters keep the four sheet colours
    # separate in the mip chain. Close the triangular gable on each end.
    u=xyz(axis[0],0,axis[1])*(w/2)
    v=xyz(-axis[1],0,axis[0])*(d/2)
    def point(x,z):
        return origin+x*u+z*v+xyz(0,rise*(1-abs(z)),0)
    a,b=1-.25*colour-.02,1-.25*colour-.22
    tiles=w/12
    for side in (-1,1):
        quad('Roof',[point(-1,side),point(-1,0),point(1,0),point(1,side)],
             [(0,b),(0,a),(tiles,a),(tiles,b)],name,side>0)
        quad('Wall',[point(side,-1),point(side,0),point(side,1)],
             [(0,0),(.5,1),(1,0)],name,side<0)
    box('Steel',origin+xyz(0,rise,0),(w+.08,.12,.26),axis,name)


def paddock_office():
    # S bends, 2:48–2:50. The same long gallery can be seen from the other
    # direction at 2:58. Keep the upper windows inset behind the railing.
    origin,axis,w=roof_axis((905,1027),(907,1097))
    wing=facade(origin+xyz(0,-.54,0),axis,1,'PaddockOffice')
    wing('Wall',0,2.45,0,w,7.25,7.6)
    wing('Wall',0,6.14,-.4,w+.65,.23,9.4)
    wing('Steel',0,6.32,-.4,w+.85,.14,9.58)
    wing('Cement',0,2.86,-4.49,w,.22,1.54)
    for i in range(8):
        bay=w/8
        x=-w/2+(i+.5)*bay
        wing('shutter',x,1.31,-3.88,bay-.3,2.6)
        for side in (-1,1):
            wing('windows',x,4.52,side*3.87,bay-.43,1.87)
        wing('Wall',x-bay/2+.1,3,-3.96,.22,6,.32)
    wing('rail',0,3.49,-5.13,w,1.15,repeat=11)
    for x in (-w/2,w/2):
        wing('Glass',x,4.52,0,.12,1.68,6.65)
    # Short raised block at the north end, projecting eaves and fascia.
    wing('Wall',-w/2+4,3.22,0,8.5,8.53,8.46)
    wing('Glass',-w/2+4,5.08,0,8.61,2.41,8.6)
    wing('Steel',-w/2+4,7.1,0,9.1,.11,9.2)
    wing('Paint',-w/2+4,7.32,0,9.5,.32,9.6)
    wing('Steel',-w/2+4,7.56,0,9.65,.17,9.72)
    for x in (w/2+.8,w/2+3.3,w/2+5.8):
        wing('Steel',x,4.65,-4.6,.107,10.6,.107)
        wing('Cement',x,.13,-4.6,.48,.44,.48)

    # Low light-coloured building in the island between the S and Dunlop.
    origin,axis,w=roof_axis((968,1027),(969,1055))
    hut=facade(origin+xyz(0,-.53,0),axis,1,'InfieldPost')
    hut('Cement',0,.84,0,w,3.84,7.6)
    hut('Wall',0,2.34,0,w+.08,1.26,7.7)
    for z in (-1,1):
        hut('windows',0,1.9,z*3.91,w-.84,1.27,repeat=2)
        hut('Steel',0,2.61,z*4.04,w+.33,.15,.62)
    hut('Wall',0,3.07,0,w+.96,.27,8.9)
    hut('Steel',0,3.25,0,w+1,.11,8.98)

    # The ground floor shares the garage wall. Three glazed levels above
    # the deck are visible from the final bend, the straight and the S.
    cover=facade(xyz(-4.7,0,23.56),np.array([1,0]),1,'ControlRoom')
    cover('Cement',0,4.08,0,11.5,.48,10.2)
    cover('Glass',0,9.2,0,11.08,9.9,9.53)
    for y in (4.75,7.84,10.93,13.73):
        cover('Paint',0,y,0,11.36,1.27,9.83)
        cover('Steel',0,y-.62,0,11.46,.084,9.94)
    for side in (-1,1):
        for x in np.linspace(-5.49,5.49,9):
            cover('Paint',x,9,side*4.77,.085,9,.12)
        for z in np.linspace(-4.73,4.73,8):
            cover('Paint',side*5.54,9,z,.13,9,.087)
        for x in (-5.46,5.46):
            cover('Paint',x,9,side*4.68,.28,9,.3)
    cover('Blue',0,14.31,0,11.67,2.05,10.06)
    for side in (-1,1):
        pit_print('ControlRoom','TC',xyz(-4.7,14.31,23.56+side*5.056),(0,-side),11.63,2.02)
    pit_print('ControlRoom','TC',xyz(-10.56,14.31,23.56),(1,0),10.02,2.02)
    cover('Steel',0,15.39,0,11.78,.12,10.13)
    for x,z,h in [(-4.8,-2.9,1.8),(-1.84,2.7,2.7),(3.9,.53,3.6)]:
        cover('Steel',x,15.43+h/2,z,.069,h,.069)
        cover('Steel',x,15.88,z,.19,1,.19)
        cover('Steel',x,15.18+h,z,.064,.06,.95)

    # At the first hairpin the SEV panels follow the back of the seats.
    # The gap between the wire fence and the print exposes the blue benches.
    for i in (621,628,635,642):
        offset=width[i]+rightgap[i]+4.34
        origin=pos(i,offset)
        stand=facade(origin,tangent[i],1,'HairpinStand')
        dx,dz=-2.54*lateral[i]
        steps('HairpinStand',origin+xyz(dx,.87,dz),tangent[i],1,10.36,6,.84,.32,flare=.27)
        for x in (-4.26,0,4.26):
            for z in (-2.2,2.2):
                stand('Paint',x,.42+.35*z,z,.16,3.1,.16)
            stand('Steel',x,3.57,2.64,.1,2.49,.1)
        stand('Steel',0,4.04,2.69,12.12,1.55,.13)
        for x in (-3,3):
            dx,dz=x*tangent[i]+2.59*lateral[i]
            sign_face('HairpinStand','Sev',origin+xyz(dx,4.04,dz),lateral[i],5.98,1.49)
        for x in (-5.1,5.1):
            for z in (-2.12,0,2.12):
                stand('Paint',x,1.98+.38*z,z,.07,1.25,.07)
            dx,dz=x*tangent[i]
            a,b=2.12*lateral[i]
            strut(origin+xyz(dx-a,1.79,dz-b),origin+xyz(dx+a,3.41,dz+b),
                  .071,'HairpinStand','Paint')


def home_restaurant():
    # White footprint immediately before the main stand in the 1920x1032
    # aerial. The reference street view shows the gable facing the track.
    name='HomeRoof'
    # The long roof seams run parallel to the straight, while the fence
    # tapers away from the near corner towards the grandstand.
    origin=xyz(-22.25,0,-18.18)
    axis=np.array([1.,0.])
    def pt(x,y,z):
        return origin+xyz(x,y,z)
    box('Wall',pt(0,1.06,0),(13.64,3.12,6.1),axis,name)
    def trim(a,b):
        up=xyz(0,.78,0)
        quad('Restaurant',[a,b,b+up,a+up],[(0,.82),(1,.82),(1,.99),(0,.99)],name)
    profile=[(-7.05,2.56),(-4.65,2.56),(-.45,4.08),(3.75,2.56),(7.05,2.56)]
    for (x,y),(u,v) in zip(profile,profile[1:]):
        a,b=pt(x,y,3.45),pt(u,v,3.45)
        trim(a,b)
        quad('Roof',[pt(x,y+.78,3.45),pt(u,v+.78,3.45),
                     pt(u,v+.78,-3.45),pt(x,y+.78,-3.45)],
             [(0,.78),(1,.78),(1,.98),(0,.98)],name)
        quad('Paint',[pt(x,y,3.45),pt(x,y,-3.45),pt(u,v,-3.45),pt(u,v,3.45)],name=name)
    for side in (-1,1):
        trim(pt(side*7.05,2.56,side*3.45),pt(side*7.05,2.56,-side*3.45))
    # Both panels share one UV projection, including the angled red marks.
    for (x,y),(u,v) in zip(profile[1:3],profile[2:4]):
        pts=[(x,-.2),(u,-.2),(u,v),(x,y)]
        quad('Restaurant',[pt(i,j,3.09) for i,j in pts],
             [((i+4.65)/8.4,.02+(j+.2)*.176) for i,j in pts],name)
    for x in (-4.65,3.75):
        box('Paint',pt(x,1.13,3.14),(.19,2.92,.21),axis,name)
    # The approach side has a recessed window below the return fascia.
    band(name,'windows',pt(-6.84,1.39,.34),np.array([-axis[1],axis[0]]),-1,4.65,2.04)


def service_buildings(site):
    # Only the parapet and upper window bands of the distant south works
    # appear above the first hairpin boards. No hidden floors or rear wall.
    origin,axis,w=roof_axis((1003,1580),(920,1624))
    inward=np.array([-axis[1],axis[0]])
    if inward @ (pos(516)-origin)[[0,2]]<0:
        inward=-inward
    def face(mat,u,y,r,span,h):
        x,z=u*axis+r*inward
        sign_face('SouthWorks',mat,origin+xyz(x,y,z),-inward,span,h)
    face('Steel',0,7.15,0,w,16.3)
    face('Dark',0,15.42,.15,w+.38,.28)
    for u in np.linspace(-w/2+.16,w/2-.16,9):
        face('Dark',u,10.15,.12,.19,10.3)
    for u in np.linspace(-w/2,w/2,9)[:-1]+w/16:
        for shift in (-1.21,0,1.21):
            face('Glass',u+shift,13.02,.16,.82,.82)
        face('Glass',u,9.8,.16,3.36,1.52)
        face('Steel',u,9.8,.21,.12,1.52)
        face('Steel',u,15.79,0,1.13,.54)

    # Low roofs visible from the first hairpin, final bend and home straight.
    for a,b,depth,h,colour in [
            ((867,1176),(859,1205),15,3.5,3),
            ((1007,1495),(1044,1473),27,4.8,0),
            ((744,735),(821,758),15,3.3,0)]:
        origin,axis,w=roof_axis(a,b)
        d=depth*scale
        origin[1]=site.elevation(origin[None,[0,2]])[0]
        shop=facade(origin,axis,1,'Workshop')
        shop('Wall',0,h/2-1,0,w,h+2,d)
        shop('Steel',0,h,0,w+.7,.22,d+.68)
        sheet_roof(origin+xyz(0,h+.13,0),axis,w+.83,d+.8,min(1.95,d*.094),colour,'Workshop')
        shop('Glass',0,h-.96,-d/2,w-1.1,1.02,.12)

    # R35 2:57. The infield sign is an open frame, also seen from the back
    # straight. A full-height hall here hid the opposite barriers.
    origin,axis,w=roof_axis((1114,1046),(1173,1073))
    origin[1]=site.ground_levels(origin[None,[0,2]])[0]
    normal=np.array([axis[1],-axis[0]])
    side=-1
    if normal @ (origin-pos(703))[[0,2]]<0:
        normal=-normal
        side=1
    board=facade(origin,axis,side,'InfieldBoard')
    board('Steel',0,5.24,0,w,2.84,.19)
    board('Blue',0,3.27,1.72,w+.64,.25,4.5)
    board('Paint',0,3.67,-.52,w+.64,.068,.07)
    bays=np.linspace(-w/2+.2,w/2-.2,7)
    def frame(x,y,z):
        dx,dz=x*axis+z*normal
        return origin+xyz(dx,y,dz)
    for x in bays:
        for z in (-.25,3.51):
            board('Paint',x,.82,z,.17,4.81,.19)
        board('Paint',x,3.42,-.49,.09,.78,.09)
        board('Steel',x,3.26,.18,.14,6.74,.17)
        board('Steel',x,3.03,1.72,.13,.22,4.55)
        strut(frame(x,.24,3.51),frame(x,3.03,-.25),.09,'InfieldBoard')
    for a,b in zip(bays,bays[1:]):
        for u,v in ((a,b),(b,a)):
            strut(frame(u,.15,3.51),frame(v,3.08,3.51),.077,'InfieldBoard')
    sign_face('InfieldBoard','TrackBoards',origin+xyz(-.19*normal[0],5.24,-.19*normal[1]),
              normal,w,2.73,(.026,.21))

    # R35 3:29–3:30. The Auto Race board and low roof sit in front of the
    # first stand. Leave the view through the fence open below the print.
    base=aerial(766,1122)
    normal=np.array([.6,-.8])
    board=facade(base,np.array([.8,.6]),-1,'HomeBoard')
    board('Steel',0,4.56,0,12.6,4.9,.18)
    for x in (-4.8,0,4.8):
        board('Steel',x,2.75,0,.24,8.52,.24)
    sign_face('HomeBoard','TrackBoards',base+xyz(-.12,4.56,.16),
              normal,12.52,4.81,(.25,1))
    home_restaurant()

    # Open pit awning seen through the right-hand mesh in the S bends.
    origin,axis,w=roof_axis((907,883),(885,992))
    origin[1]=site.elevation(origin[None,[0,2]])[0]
    d,h=8*scale,3.25
    post=facade(origin,axis,1,'Shelter')
    post('Paint',0,h,0,w,.26,d)
    post('Steel',0,h+.17,0,w+.25,.12,d+.3)
    for x in np.linspace(-w/2+.45,w/2-.45,round(w/5)+1):
        for z in (-d/2+.38,d/2-.38):
            post('Steel',x,h/2-1,z,.14,h+2,.14)
        post('Steel',x,h-.25,0,.13,.28,d)


def site_plan():
    if __package__:
        from .tsukuba_site import Site
    else:
        from tsukuba_site import Site
    edges=[]
    for side,gap in [(-1,left),(1,rightgap)]:
        offset=width+gap
        if side>0:
            offset=offset+np.where((s>=join_start)|(s<=pit_exit),pit_depth,0)
        ring=[pos(i,side*offset[i]) for i in range(L)]
        if side<0:
            # Cut the apron out of the surrounding grass, including its
            # shared vertices, so the terrain meets it at the same grade.
            a,b=C_GATE-6,C_GATE+6
            ring[a+1:b]=[gate_point(a,6),*[gate_point(i,7) for i in range(a,b+1)],
                         gate_point(b,6)]
        if side>0:
            # Include both endpoints of the two short transverse pit edges.
            for i,k in [(join_start,join_start),(pit_exit,pit_exit+1)]:
                ring.insert(k,pos(i,width[i]+rightgap[i]))
        edges.append(np.array(ring))
    # Only the escape link is a triangle fan. The pit merge uses quads.
    link=np.array([pts for pts,_,_ in groups['#Runoff','Lane'] if len(pts)==3])
    return Site(aerial,edges,link,pos(-36))


def main_grandstand():
    # The aerial fixes the size and distance along the straight. Align the
    # front eave with the model's fence, which bends in towards the gate.
    centre=xyz(6.46,0,-17.22)
    length,depth=35.45,10.9
    x,w,z=0,length-1,4.1
    def stand(mat,u,y,r,a,b,c):
        box(mat,xyz(x+u,y,z-r),(a,b,c),name='Grandstand')
    steps('Grandstand',xyz(x,2.04,z),(1,0),-1,w,10,.82,.31,bays=3,pale=True)
    stand('Paint',0,5.64,8.17,w,1.28,.14)
    # Closed plinth and rear sun screen seen from the final bend.
    stand('Cement',0,.74,1.35,w,2.8,.25)
    band('StandRear','shutter',xyz(x,6.65,z-7.58),(1,0),-1,w,2.86)
    pitch=.16
    def roof(r):
        return 8.52+pitch*(7.8-r)
    # Elevated stands with exposed rakers and braced bays (6, 68 s).
    bays=np.linspace(-w/2+.3,w/2-.3,9)
    for u in bays:
        stand('Paint',u,2.55,7.8,.24,11.8,.24)
        stand('Paint',u,-.55,1.2,.19,5.5,.19)
        strut(xyz(x+u,1.84,z),xyz(x+u,4.86,z-8),.22,'Grandstand','Paint')
        box('Paint',xyz(x+u,roof(4.1)-.28,z-4.1),(.18,.32,9.6),name='Grandstand',pitch=pitch)
        stand('Paint',u,2.71,0,.08,1.3,.08)
    stand('Paint',0,3.32,0,w,.09,.09)
    box('Wall',xyz(x,roof(4.1),z-4.1),(w+1,.24,9.8),name='Grandstand',pitch=pitch)
    stand('Paint',0,roof(-.8)+.06,-.8,w+1,.31,.12)
    # Exposed roof purlins and cross rails on the front safety railing.
    for r in (1,3,5,7):
        stand('Steel',0,roof(r)-.21,r,w,.2,.12)
    for h in (2.59,2.94):
        stand('Paint',0,h,0,w,.045,.045)
    # Rear diagonal bracing and side rails.
    band('Grandstand','braces',xyz(x,2.74,z-7.8),(1,0),-1,w-.6,4.85,4)
    for end in (-1,1):
        edge=end*w/2
        # Upturned edge of the stepped deck, visible end-on from the bend.
        for h,t in ((1.92,.42),(2.76,.064),(3.34,.074)):
            strut(xyz(x+edge,h,z),xyz(x+edge,h+3.1,z-8.2),t,'Grandstand','Paint')
        for j in range(11):
            stand('Paint',edge,2.72+.31*j,.82*j,.063,1.24,.066)
    # The first bay has a tall white screen frame. The press box sits
    # at the rear of the steps, leaving the lower rows in front of it.
    for r in (1.1,3,4.9,6.8):
        low=2.22+.378*r
        high=roof(r)-.12
        stand('Paint',-w/2,(low+high)/2,r,.14,high-low,.14)
    for h in (4.89,6.55,8.19):
        stand('Paint',-w/2,h,4.08,.13,.135,6)
    # Solid sloping cheek and the narrow glazed booth with clipped corners.
    edge=x-w/2-.06
    quad('Paint',[xyz(edge,1.55,z),xyz(edge,1.55,z-8.2),
                  xyz(edge,5.45,z-8.2),xyz(edge,2.35,z)],name='Grandstand',flip=True)
    stand('Cement',0,4.36,5.15,5.5,2.38,3.5)
    outline=[(-3.65,7.6),(-3.65,3.5),(-2.85,2.7),(2.85,2.7),(3.65,3.5),(3.65,7.6)]
    for (u,r),(v,s),n in zip(outline,outline[1:],(4,1,6,1,4)):
        a,b=xyz(x+u,0,z-r),xyz(x+v,0,z-s)
        for lo,hi,mat in [(5.2,5.58,'Paint'),(5.58,7.83,'Glass'),(7.83,8.02,'Steel')]:
            quad(mat,[a+xyz(0,lo,0),b+xyz(0,lo,0),b+xyz(0,hi,0),a+xyz(0,hi,0)],name='Grandstand')
        for t in np.arange(n)/n:
            stand('Paint',u+t*(v-u),6.7,r+t*(s-r),.073,2.3,.073)
    for h in (5.2,8.02):
        stand('Steel',0,h,5.17,7.32,.1,3.46)
    for u in (-1,1):
        stand('Steel',-w/2+.16*u,roof(-.74)+.32,-.74,.29,.31,.36)

    # Fit the whole assembly in plan, keeping the vertical profile
    # from the onboard view.
    # Include the rear extension in the same rotation as the roof.
    rear=-4.9
    box('Steel',xyz(-.26,roof(9)-.15,rear-1.05*9.8/depth),
        (10,.24,2.1*9.8/depth),name='Grandstand',pitch=pitch)
    box('Cement',xyz(-.26,6.23,rear-.24*9.8/depth),
        (9.6,3.36,3.2*9.8/depth),name='Grandstand')
    c,slope=cos(.03),sin(.03)
    frame=np.diag([1,1,depth/9.8])@np.array([[c,0,slope],[0,1,0],[-slope,0,c]])
    for (name,mat),parts in groups.items():
        if name in ('Grandstand','StandRear'):
            for i,(pts,uv,flip) in enumerate(parts):
                parts[i]=(centre+np.asarray(pts)@frame,uv,flip)


def straight_substand():
    # 1005 x 862 aerial, 5 px/m. The roof is a narrow strip beside the fence.
    name='Substand'
    x,z=65.55,-16.51
    w,d=51.4,5.76
    def pt(u,y,r):
        return xyz(x+u,y,z+r)
    def part(mat,u,y,r,a,b,c):
        box(mat,pt(u,y,r),(a,b,c),name=name)
    # Open trestles below a raised deck. Keep the repeated X braces,
    # railings and roof trusses on cutout strips.
    part('Steel',0,3.77,0,w-.6,.26,4.98)
    part('Paint',0,3.94,0,w-.6,.14,5.06)
    steps(name,pt(0,4.01,1.24),(1,0),-1,w-1,5,.71,.22,bays=4,pale=True)
    for r in (-2.28,2.28):
        band(name,'braces',pt(0,1.78,r),(1,0),-1,w-1,3.74,7)
        band(name,'rail',pt(0,4.58 if r>0 else 5.67,r),(1,0),-1,w-1,1.15,14)
    for y in (3.83,5.15):
        part('Paint',0,y,2.49,w-.6,.16,.14)
        part('Blue',0,y,2.575,w-.6,.094,.04)
    part('Paint',0,5.43,-2.41,w-.65,.8,.12)
    part('Blue',0,5.73,-2.33,w-.7,.16,.05)
    for u in np.linspace(-25.2,25.2,15):
        part('Paint',u,3.68,-2.32,.14,8.68,.15)
        part('Paint',u,1.53,2.31,.15,4.37,.15)
        part('Steel',u,6.48,2.43,.047,4.94,.047)
        box('Paint',pt(u,7.99,0),(.08,.09,4.96),name=name,pitch=.19)
        detail(name,'braces',[pt(u,7.54,-2.35),pt(u,8.48,2.55),
                              pt(u,8.86,2.55),pt(u,7.92,-2.35)],3)
    box('Wall',pt(0,8.48,0),(w,.16,d),name=name,pitch=.19)
    for r in (-2.83,2.83):
        part('Paint',0,8.48+.19*r,r,w,.22,.12)
    for r in np.linspace(-2.4,2.4,7):
        part('Steel',0,8.35+.19*r,r,w-.2,.1,.065)
    # Single flight up the approach end, behind the front row of posts.
    steps(name,pt(-30.48,.05,-1.33),(0,1),-1,1.84,22,.24,.18,bays=0)
    for r in (-2.24,-.42):
        for h,t in ((-.08,.22),(1.04,.07)):
            strut(pt(-30.48,h,r),pt(-25.2,h+3.96,r),t,name,'Paint')
        detail(name,'rail',[pt(-30.48,.05,r),pt(-25.2,4.01,r),
                            pt(-25.2,5.1,r),pt(-30.48,1.14,r)],2)
    for u in (-25.2,-21.6,24.9):
        part('Steel',u,9.35,2.66,.08,.82,.08)
        part('Steel',u,9.64,2.66,.86,.1,.12)
        for i in (-.23,.23):
            for y in ((9.43,9.86) if u==-21.6 else (9.73,)):
                part('Steel',u+i,y,2.71,.36,.33,.23)
                quad('Paint',[pt(u+i+dx,y+dy,2.83) for dx,dy in
                              [(-.15,-.14),(.15,-.14),(.15,.14),(-.15,.14)]],name=name)


def straight_house(site):
    # Keep the aerial footprint. The street view shows a white podium,
    # a railed terrace and a recessed upper floor with a hip-and-gable roof.
    name='StraightHouse'
    origin=xyz(159.6,0,-44.8)
    origin[1]=site.elevation(origin[None,[0,2]])[0]
    axis=np.array([cos(.091),sin(.091)])
    normal=np.array([-axis[1],axis[0]])
    house=facade(origin,axis,1,name)
    def pt(x,h,z):
        dx,dz=x*axis+z*normal
        return origin+xyz(dx,h,dz)
    def panel(points,rect,flip=False):
        l,t,r,b=rect
        quad('TrackHouse',points,[(u/512,1-v/512) for u,v in
             [(l,b),(r,b),(r,t),(l,t)]],name,flip)

    house('Wall',0,2.32,0,18.94,9.24,15.2)
    house('Mint',0,6.98,0,19.1,.08,15.35)
    house('Paint',0,6.89,0,19.15,.22,15.4)
    house('windows',1.45,1.52,7.63,14.7,2.83,repeat=4)
    house('Mint',1.45,3.04,8.04,15.1,.26,1.16)
    panel([pt(x,h,7.64) for x,h in [(-9.45,3.2),(9.45,3.2),(9.45,6.85),(-9.45,6.85)]],
          (5,5,507,115))
    panel([pt(-9.51,h,z) for z,h in [(-7.55,3.2),(7.55,3.2),(7.55,6.85),(-7.55,6.85)]],
          (5,125,507,232))
    house('rail',0,7.57,7.54,18.95,1.1,repeat=10)
    band(name,'rail',pt(-9.46,7.57,1.95),normal,-1,11.2,1.1,6)
    house('Wall',-7.65,8.19,-5.45,3.64,2.52,4.22)
    band(name,'windows',pt(-9.5,8.2,-5.45),normal,-1,2.82,1.64)
    house('Wall',1.2,8.4,-.34,12.36,2.92,6.72)
    panel([pt(x,h,3.05) for x,h in [(-4.95,7.03),(7.35,7.03),(7.35,9.82),(-4.95,9.82)]],
          (5,244,507,353))
    band(name,'windows',pt(-5.01,8.43,-.54),normal,-1,4.85,1.65)
    house('Paint',1.2,9.76,-.34,14.18,.17,8.53)

    # Flared lower eaves turn the corner below the small white gables.
    def roof(x,y,z):
        return pt(1.2+x,y,z-.34)
    for side in (-1,1):
        for a,b in [((7.15,9.84,4.32),(6.48,10.37,2.84)),
                    ((6.48,10.37,2.84),(6.48,11.87,0))]:
            points=[roof(s*w,y,side*d) for (w,y,d),s in [(a,-1),(a,1),(b,1),(b,-1)]]
            panel(points,(264,370,504,504),side<0)
        panel([roof(side*x,y,z) for x,y,z in [(7.15,9.84,-4.32),(7.15,9.84,4.32),
               (6.48,10.37,2.84),(6.48,10.37,-2.84)]],(264,370,504,504),side>0)
        quad('Paint',[roof(side*6.42,10.34,-2.84),roof(side*6.42,11.85,0),
                      roof(side*6.42,10.34,2.84)],[(0,0),(.5,1),(1,0)],name,side<0)
        for end in (-1,1):
            strut(roof(side*6.5,10.36,end*2.84),roof(side*6.5,11.92,0),.17,name,'Dark')
        house('Dark',1.2+side*6.5,12.06,-.34,.33,.46,.51)
    house('Dark',1.2,11.97,-.34,13.37,.34,.48)
    # Small blue roadside sign, clear of the track-facing windows.
    panel([pt(x,h,10.1) for x,h in [(-9.4,3.3),(-4.45,3.3),(-4.45,4.59),(-9.4,4.59)]],
          (6,368,249,505))
    for x in (-8.44,-5.4):
        house('Steel',x,1.37,10,.11,4,.11)


def surroundings():
    back_straight()
    corner_scenery()
    site=site_plan()
    site.ground(quad)
    service_buildings(site)

    # Main straight, X along the grid, positive Z towards the paddock.
    def block(mat,x,y,z,w,h,d,name='PitBuilding'):
        box(mat,xyz(x,y,z),(w,h,d),name=name)

    block('Cement',43,-1.65,33,142,3.3,24)
    for start,n,z in [(-24,7,16),(11,20,21.5)]:
        length=n*5
        x=start+length/2
        block('Wall',x,1.8,z+6,length,4.6,8)
        block('Paint',x,4.17,z+4.8,length+.6,.32,11)
        block('Paint',x,4.37,z-.74,length+.6,.39,.19)
        band('PitFascia','rail',xyz(x,4.94,z-.55),(1,0),1,length,1.23,n)
        for j in range(n):
            u=start+j*5
            block('Dark',u+2.5,1.88,z+1.94,4.68,3.68,.16)
            block('Wall',u+.14,1.85,z+.45,.28,4.4,.8)
            block('Steel',u+2.5,3.63,z+.46,4.7,.28,.32)
            block('Lamp',u+2.5,3.44,z+.46,2.2,.07,.15)
            strut(xyz(u+.14,2.44,z+.1),xyz(u+.14,4,z-.65),.24,'PitBrace','Paint')
            block('Steel',u+2.5,4.75,z-.84,4.98,.68,.1,'PitFascia')
            front=xyz(u+2.5,4.75,z-.91)
            if start<0:
                pit_print('PitFascia','Mazda',front,(0,1),4.96,.66)
            elif j%2==0:
                pit_print('PitFascia','Battlax',front,(0,1),4.96,.66)
            else:
                sign_face('PitFascia','Bridgestone',front,(0,1),4.96,.66)

    def office(x,z,w,d,h,base=0):
        block('Wall',x,(h+base-3.4)/2,z,w,h+base+3.4,d,'Office')
        y=h+base-1.28
        band('Office','windows',xyz(x-w/2-.064,y,z),(0,1),-1,d,1.53,round(d/6))
        for side in (-1,1):
            band('Office','windows',xyz(x,y,z-side*(d/2+.064)),(1,0),side,w,1.53,round(w/6))
        block('Steel',x,h+base+.12,z,w+1.3,.25,d+1.4,'Office')
        block('Paint',x,h+base-.08,z,w+.9,.18,d+1,'Office')

    office(32,27,16,8,4,4.4)
    # R35 2:35-2:37. Two-storey pit offices and the timing display
    # seen above the garages just past the start banner.
    office(-37,21,26,9,7.5)
    for x in range(-49,-24,4):
        block('Dark',x+1.5,2,16.46,3.45,3.6,.14,'Office')
    block('Paint',-37,4.22,16,26,.32,2,'Office')
    block('Steel',-37,4.48,15.12,26,.24,.16,'Office')
    block('Wall',7,7.1,24,2.1,6,2.1,'TimingTower')
    block('Paint',7,12.1,24,2.3,6.8,4.7,'TimingTower')
    block('Dark',5.8,11.75,24,.18,5.9,4.42,'TimingTower')
    block('Steel',7,15.56,24,2.6,.16,5,'TimingTower')
    for y in np.arange(9.1,14.7,.62):
        block('Steel',5.68,y,24,.08,.045,4.42,'TimingTower')
    for z in (22.5,24.2,25.1):
        block('Steel',5.68,11.75,z,.08,5.9,.045,'TimingTower')
    # Red timing booth above the pit canopy, visible just past the gantry.
    block('Steel',16,4.42,23,4.8,.24,4.2,'Office')
    block('Kerb',16,5.65,23,4.6,2.25,4,'Office')
    block('Dark',16,6.1,23,4.68,.84,4.08,'Office')
    block('Paint',16,6.85,23,5,.18,4.4,'Office')
    for x in (13.7,16,18.3):
        block('Paint',x,6.1,20.94,.1,.9,.12,'Office')
    # Pit exit canopy, red lower trim and a small elevated marker (7, 69 s).
    office(124,26.5,11,7,4.2,1.4)
    # Long white roof on the pit side of T1, aerial (906,823)-(915,784).
    # The uphill verge hides the lower part of the shutter bays.
    origin,axis,w=roof_axis((906,823),(915,784))
    hall=facade(origin+xyz(0,height[159],0),axis,1,'ExitHall')
    hall('Wall',0,1.35,0,w,9.3,7.6)
    hall('Paint',0,6.24,0,w+.88,.55,8.5)
    hall('Steel',0,6.56,0,w+.94,.11,8.58)
    hall('windows',0,4.55,-3.93,w-1,1.38,repeat=3)
    hall('Paint',0,3.76,-3.99,w,.17,.48)
    hall('Paint',0,5.37,-4,w,.17,.55)
    for x in np.linspace(-w*.4,w*.4,5):
        hall('shutter',x,1.27,-3.93,w/5-.42,3.65)
        hall('Paint',x-w/10+.08,2.9,-3.99,.22,6.3,.4)
    for z in (-1.8,.3,2.4):
        hall('Dark',-w/2-.04,4.55,z,.11,1.32,1.84)
    hall('Steel',-w/2-.31,3.74,.3,.7,.16,6.4)
    hall('Dark',-w/2-.04,1.28,-2.72,.12,3.3,1.16)
    for x in (118,126):
        for z in (max(15,pit_outer[x]+1.3),21):
            block('Paint',x,1.45,z,.35,9.5,.35,'Canopy')
    block('Paint',120,6.29,17.5,18,.32,10,'Canopy')
    block('Kerb',120,6.52,17.5,18.16,.14,10.16,'Canopy')
    block('Yellow',120,6.91,17.5,18.2,.64,10.2,'Canopy')
    block('Steel',112,2.8,23,.16,10,.16,'Canopy')
    block('Kerb',112,7.16,23,.26,1.4,1.46,'Canopy')
    block('Yellow',111.84,7.24,23,.12,1.03,1.17,'Canopy')
    straight_house(site)
    paddock_office()
    main_grandstand()
    straight_substand()

    # The 2nd hairpin mast is on the right beyond the fence end (3:08).
    # The final bend light stands by the green hall, past the trees (3:23).
    for i,side in [(180,-1),(563,-1),(745,1),(862,-1),(1155,1),(1743,-1),(1924,-1)]:
        if i==745:
            # At 2:57 the infield mast lines up with the signs on the
            # right and is well clear of the arch on the left.
            base=aerial(1079,1122)
            base[1]=site.ground_levels(base[None,[0,2]])[0]
        else:
            r=side*(width[i]+(left if side<0 else rightgap)[i]+3)
            base=pos(i,r)
        tip=base+xyz(0,15.8,0)
        strut(base-xyz(0,2.5,0),tip,.23,'Floodlight')
        box('Steel',tip,(2.44,1.14,.24),tangent[i],'Floodlight')
        for x in (-.9,-.3,.3,.9):
            dx,dz=tangent[i]*x-side*lateral[i]*.17
            box('Chalk',tip+xyz(dx,.02,dz),(.52,.82,.18),tangent[i],'Floodlight')

    # Distant pylons across the far hairpin and left of T1 (8-10 s).
    focus=xyz(80,0,170)
    feet=[focus+.84*(aerial(u,v)-focus) for u,v in [(1354,340),(1785,745)]]
    feet.insert(0,xyz(412,0,-42))
    previous={}
    for index,foot in enumerate(feet):
        span=feet[min(index+1,len(feet)-1)]-feet[max(0,index-1)]
        across=xyz(span[2],0,-span[0])/np.linalg.norm(span)
        def leg(k,i):
            r=4.4-.38*k
            return foot+xyz(r*(-1 if i in (0,3) else 1),-3.3+5*k,r*(-1 if i<2 else 1))
        for k in range(10):
            for i in range(4):
                j=(i+1)%4
                detail('Pylon','lattice',[leg(k,i),leg(k,j),leg(k+1,j),leg(k+1,i)],flip=True)
        for y,w in [(32,9),(38,11),(44,8)]:
            for side in (-1,1):
                end=foot+xyz(0,y,0)+across*side*w
                detail('Pylon','braces',[foot+xyz(0,y,0),end,end+xyz(0,.18,0),
                                         foot+xyz(0,y+2.5,0)])
                anchor=end-xyz(0,2,0)
                strut(end,anchor,.32,'Pylon')
                # Six conductors over the second hairpin (R35 2:14-2:19).
                if index:
                    start=previous[y,side]
                    sag=.033*np.linalg.norm(anchor-start)
                    a=start
                    for t in np.linspace(0,1,17)[1:]:
                        b=start+t*(anchor-start)-xyz(0,4*sag*t*(1-t),0)
                        up=xyz(0,.058,0)
                        quad('Steel',[a-up,b-up,b+up,a+up],name='PowerLine')
                        a=b
                previous[y,side]=anchor
    woodland(site)


def aerial(u,v):
    x,z=(np.array([u,v])-p[0])@basis*scale
    return xyz(x*rot[0]+z*rot[1],0,z*rot[0]-x*rot[1])


def woodland(site):
    from shapely import Polygon
    roofs=[]
    for (name,mat),parts in groups.items():
        if name not in ('Office','StraightHouse','Substand','FinalShed','FinalStand','TrackBuilding','DunlopBuilding',
                        'Workshop','Grandstand','Shelter','HomeRoof','TurnPost'):
            continue
        for pts,_,_ in parts:
            poly=Polygon(np.array(pts)[:,[0,2]])
            if poly.area>9:
                roofs.append(poly)
    random=np.random.default_rng(241)
    def axis(angle):
        return xyz(cos(angle),0,sin(angle))

    # Two perpendicular alpha-tested cards per tree, including trunk and
    # branches. Both faces reuse the same four vertices on export.
    total=deciduous=0
    for root,h,broadleaf in site.trees(roofs):
        total+=1
        angle=random.uniform(0,pi)
        radius=h*random.uniform(.34,.46)
        top=root+xyz(0,h,0)
        if broadleaf:
            mat='TreeSummer'
        else:
            # The isolated crown over the far hairpin is dark evergreen.
            u,v=site.pixels(root[[0,2]])
            mat='Tree4' if u>1400 and v<600 else 'Tree'+str(random.integers(2,5))
        deciduous+=broadleaf
        for theta in (angle,angle+pi/2):
            r=axis(theta)*radius
            if broadleaf:
                tile=random.integers(4)
                u,v=(tile%2)*.5,(tile//2)*.5
                span=.5
            else:
                u,v,span=0.,0.,1.
            u0,u1=(u,u+span) if random.random()<.5 else (u+span,u)
            quad(mat,[root-r,root+r,top+r,top-r],
                 [(u0,v),(u1,v),(u1,v+span),(u0,v+span)],'Woodland')
    print('trees',total,'deciduous',deciduous)
    for points,uv in site.tree_lines(roofs):
        quad('TreeBelt',points,uv,'TreeLine')


def two_sided(name,mat):
    return mat in ('Tuft','Acoustic','Metalwork') or name in (
        'Woodland','TreeLine','SafetyMesh','Cable','FencePost','FenceArm',
        'Windbreak','ScreenGrid','PowerLine')


def export(visibility):
    with (out/'Tsukuba.mtl').open('w') as f:
        for mat in sorted({m for _,m in groups}):
            rough,metal,spec={
                'Asphalt':(.74,0,.035),'Lane':(.65,0,.04),
                'Kerb':(.62,0,.04),'KerbRubber':(.71,0,.03),'Chalk':(.68,0,.04),
                'ChalkRubber':(.75,0,.03),'Mint':(.67,0,.04),
                'Paint':(.48,0,.04),'Grass':(.95,0,.022),'Stone':(.9,0,.03),
                'Dark':(.76,0,.025),'Armco':(.57,.15,.038),'Steel':(.48,.5,.04),
                'Glass':(.32,.08,.046),'Roof':(.58,.15,.037),
            }.get(mat,(.82,0,.035))
            f.write(f'newmtl {mat}\nKd 1 1 1\nKs {spec} {spec} {spec}\nMetallic {metal}\nRoughness {rough}\nd 1\nmap_Kd {mat}.dds\n')
            if mat in ('Tuft','Stone'): f.write('map_Ns Grass.dds\n')
            if mat=='Grass': f.write('map_Ns Stone.dds\n')
            if mat in ('Asphalt','Lane','Kerb','KerbRubber','Chalk','ChalkRubber','Mint'):
                f.write('map_Ns TC_Detail.dds\n')
            f.write('\n')
    with (out/'Tsukuba.obj').open('w',newline='\n') as f:
        f.write('mtllib Tsukuba.mtl\n')
        if visibility:
            for k in range(16):
                f.write(f'vc {min(1,(k+.1)/15):.5f} 1 1 1\n')
        index=1
        for (name,mat),qs in groups.items():
            batches=[]
            for count in (4,3):
                batch=[q for q in qs if len(q[0])==count]
                if not batch: continue
                pts,uvs,rev=map(np.asarray,zip(*batch))
                pts-=pos(-36)
                triangles=np.tile([[0,1,2],[0,2,3]][:count-2],(len(batch),1,1))
                triangles[rev]=triangles[rev,:,::-1]
                ii=np.arange(len(batch))[:,None,None]
                batches.append((pts[ii,triangles].reshape(-1,3,3),uvs[ii,triangles].reshape(-1,3,2)))
            p,uv=map(np.concatenate,zip(*batches))
            n=np.cross(p[:,1]-p[:,0],p[:,2]-p[:,0])
            norm=np.linalg.norm(n,axis=1)
            assert np.all(norm>1e-7),(name,mat)
            n/=norm[:,None]
            if name in ('#Road','#Edge','#Pit','#Kerb','#Runoff','#MC'):
                assert n[:,1].min()>.75,(name,mat,n[:,1].min())
            if mat=='Tuft':
                # Two-sided lighting ignores the card normal. Reuse all four
                # vertices for both faces rather than duplicating the back.
                n[1::2]=n[::2]
            vertices=np.concatenate((p,uv,np.repeat(n[:,None,:],3,axis=1)),axis=2).reshape(-1,8)
            unique,idx=np.unique(vertices.round(5),axis=0,return_inverse=True)
            if two_sided(name,mat):
                front=idx.reshape(-1,2,3)
                idx=np.concatenate((front,front[:,:,::-1]),axis=1)
            f.write('o '+name+'_'+mat+'\n')
            np.savetxt(f,unique[:,:3],fmt='v %.5f %.5f %.5f')
            np.savetxt(f,unique[:,3:5],fmt='vt %.5f %.5f')
            np.savetxt(f,unique[:,5:],fmt='vn %.5f %.5f %.5f')
            f.write('usemtl '+mat+'\n')
            ao=visibility.get((name,mat))
            if ao is not None:
                colors=ao[ii,triangles]+1
                for (a,b,c),(u,v,w) in zip(idx.reshape(-1,3)+index,colors.reshape(-1,3)):
                    f.write(f'f {a}/{a}/{a}/{u} {b}/{b}/{b}/{v} {c}/{c}/{c}/{w}\n')
                index+=len(unique)
                continue
            for a,b,c in idx.reshape(-1,3)+index:
                f.write(f'f {a}/{a}/{a} {b}/{b}/{b} {c}/{c}/{c}\n')
            index+=len(unique)
    print('vertices',index-1,'triangles',sum((len(q[0])-2)*(2 if two_sided(name,mat) else 1)
          for (name,mat),qs in groups.items() for q in qs))
    print('length',lengths(np.vstack([center,center[0]]))[-1], 'height range',np.ptp(height))

if __name__=='__main__':
    import sys
    if '--mesh-only' not in sys.argv: textures()
    rng=np.random.default_rng(42)
    roads()
    ground_wear()
    grass_clumps()
    barriers()
    track_furniture()
    surroundings()
    export({})
