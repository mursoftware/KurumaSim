"""Generate the four-wheel Tsukuba circuit, in metres. Python 3.12, NumPy, Pillow."""
from pathlib import Path
import numpy as np
if __package__:
    from .tsukuba_materials import textures
else:
    from tsukuba_materials import textures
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

def box(mat,c,size,dir=(1,0),name='Scenery'):
    x,y,z=np.array(size)/2
    u=xyz(dir[0],0,dir[1])*x
    v=xyz(-dir[1],0,dir[0])*z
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

GRASS_COUNT=224800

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
    # Redistribute the existing blade budget towards intact, denser grass.
    local=np.random.default_rng(311)
    patches,coords=map(np.asarray,zip(*[(pts,uv) for name in ('#Kerb','#Runoff','#MC')
                        for pts,uv,_ in groups.get((name,'Grass'),[])
                        if np.linalg.norm(pts[0]-pts[1])>=.45]))
    cover=np.clip(1-(coords[:,:,0]+200)/10,0,1)
    a,b,c,d=patches.transpose(1,0,2)
    weights=np.linalg.norm(np.cross(c-a,d-b),axis=1)*cover.mean(1)**2.6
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
    angle=local.uniform(0,pi,len(j))
    half=local.uniform(.145,.235,len(j))
    du=half*np.cos(angle)/length
    dv=half*np.sin(angle)/depth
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
    up=np.column_stack([local.uniform(-.009,.029,len(j)),local.uniform(.085,.165,len(j)),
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
                strip('#Edge','Paint',i,i+1,w,w+.16*side,v,v+.16*side)
                apron=side==1 and (i<pit_exit or i>=pit_entry or join_start<=i<1565)
                green=(side==-1 and (i>=1950 or i<10 or 580<=i<606 or 762<=i<800)
                           or side==1 and (862<=i<866 or 1919<=i<1965 or 103<=i<120))
                mat=paint if curb else ('Mint' if green else ('Cement' if apron else 'Grass'))
                bounds=(w+.16*side,w+1.05*side,v+.16*side,v+1.05*side)
                if curb:
                    peak=.082 if curb[0] in (218,606,816,1190) else .065
                    rumble('#Kerb',mat,i,curb,*bounds,peak)
                else:
                    strip('#Kerb',mat,i,i+1,*bounds,tile=2)
                for m in range(4):
                    stone=gravel[side][0][[i,j]].max()>0 and m in (1,2)
                    mat='Cement' if apron else ('Stone' if stone else ('Mint' if side<0 and m==0 and (605<=i<=655 or i>=1965) else 'Grass'))
                    # Green shoulder behind the exit kerbs (33 s and 64 s).
                    if side==1 and m==0 and (852<=i<862 or 1919<=i<1955):
                        mat='Mint'
                    strip('#Runoff',mat,i,i+1,edge(i,m),edge(i,m+1),edge(j,m),edge(j,m+1),
                          tile=5)
            if side==1 and (i>=join_start or i<pit_exit):
                a,b=edge(i,4),edge(j,4)
                for t in (0,.5):
                    strip('#Pit','Lane',i,i+1,a+t*pit_depth[i],a+(t+.5)*pit_depth[i],
                          b+t*pit_depth[j],b+(t+.5)*pit_depth[j],tile=13)
                if i>=pit_entry or i<pit_exit:
                    def guide(k):
                        # Follow the narrow throat, independent of garage depth.
                        lane=rightgap[k]+min(2,.45*pit_depth[k])
                        if k>=pit_entry:
                            u=min(1,(k-pit_entry)/(1965-pit_entry))
                        else:
                            u=min(1,(pit_exit-k)/(pit_exit-127))
                        return width[k]+.2+(lane-.2)*u*u*(3-2*u)
                    x,y=guide(i),guide(j)
                    strip('PitLine','Yellow',i,i+1,x,x+.13,y,y+.13,(.018,)*4)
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
    # Separate padded blocks follow the bank and curve of the verge.
    section=[(.21,-.04,0),(.68,-.04,0),(.75,.055,.07),(.78,.46,.5),
             (.75,.86,.93),(.66,.94,1),(.22,.94,1),(.14,.86,.93),(.14,.045,.06)]
    bounds=np.rint(np.linspace(start,end,round((end-start)/3)+1)).astype(int)
    random=np.random.default_rng(7200+start+side)
    cover=0
    for a,b in zip(bounds,bounds[1:]):
        mid=(a+b)//2
        pale=(side<0 and (195<=mid<352 or 1158<=mid<1272)
              or side>0 and 550<=mid<670)
        mat='SpongeIvory' if pale or mid//3%7==0 else 'SpongeGold'
        cover=(cover+random.integers(1,4))%4
        mirror=random.random()<.5
        def cloth(u,v):
            return (1-u if mirror else u,(cover+.025+.95*v)/4)
        scale=random.uniform(.91,1.05)
        tilt=random.uniform(-.09,.09)
        thickness=random.uniform(-.055,.065)
        sag=random.uniform(.015,.115)
        dent=random.uniform(.025,.145)
        impact=random.uniform(.18,.82)
        ends=random.uniform(.024,.084,2)
        for k in range(a,b+1):
            u=(k-a)/(b-a)
            inset=.026 if k==a else (-.026 if k==b else 0)
            along=xyz(tangent[k,0],0,tangent[k,1])
            across=-side*xyz(lateral[k,0],0,lateral[k,1])
            base=pos(k,side*offsets[k])+inset*along
            pinch=ends[int(k==b)] if inset else 0
            crush=dent*np.exp(-((u-impact)/.24)**2)
            ring=[]
            for d,h,v in section:
                front=(d-.14)/.64
                depth=d+front*(thickness-pinch-crush*4*v*(1-v))
                top=h*(scale+tilt*(u-.5))-v*v*(pinch+sag*4*u*(1-u)*front)
                ring.append(base+across*depth+xyz(0,top,0))
            if k in (a,b):
                for n in range(1,len(section)-1):
                    ids=(0,n,n+1)
                    quad(mat,[ring[t] for t in ids],[cloth(section[t][0],section[t][2]) for t in ids],
                         'Sponge',flip=(k==b) != (side>0))
            if k>a:
                for n,(_,_,v) in enumerate(section):
                    m=(n+1)%len(section)
                    w=section[m][2]
                    if v==w:
                        v,w=.25,.75
                    quad(mat,[prev[n],ring[n],ring[m],prev[m]],
                         [cloth(last,v),cloth(u,v),cloth(u,w),cloth(last,w)],'Sponge',side>0)
            prev,last=ring,u


def barriers():
    # Stations on the four-wheel centreline. The bike takes the MC spur
    # at 34-38 s, so use corner landmarks rather than elapsed lap fraction.
    fences={-1:[(0,121),(300,386),(738,876),(984,1080),(1284,1500),(1872,L)],
             1:[(395,582),(970,1152),(1276,1540)]}
    cushions={-1:[(185,383),(461,536),(688,825),(980,1280),(1296,1385),(1608,1850)],
               1:[(302,480),(550,800),(962,1152)]}
    # side, first station, end, module length, bottom, top, material
    signs=[(-1,0,120,4,.09,.91,'Wing'),(-1,1965,L,4,.09,.91,'Wing'),
           (-1,195,239,11,1.1,3.85,'Yokohama'),
           (-1,239,299,12,1.1,3.85,'Advan'),
           (1,582,606,6,1.1,2.55,'Sev'),
           (1,606,622,16,1.1,4.45,'Bridgestone'),
           (1,624,636,12,1.1,4.1,'Circuit')]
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
            fenced=any(a<=i<b for a,b in fences[side])
            # Solid noise screens at T1 entry and second hairpin (8, 44-46 s).
            if side<0 and (121<=i<195 or 1144<=i<1272 or 1304<=i<1368):
                top=2.45 if i>=1304 else 3.85
                panel('SoundWall','Acoustic',[(-.13,.94),(-.13,top)])
                panel('SoundWall','Steel',[(-.12,top-.08),(-.12,top)])
            for where,start,end,span,low,high,mat in signs:
                if side==where and start<=i<end:
                    advert(mat,(i-start)%span,span,low,high)
                    if low>1 and (i-start)%3==0:
                        box('Steel',point(i,0,high/2),(.11,high,.11),tangent[i],'SignPost')
            if fenced:
                panel('SafetyMesh','Net',[(-.05,.99),(-.05,3.12),(.31,3.85)],2)
                panel('Cable','Steel',[(.31,3.81),(.31,3.86)])
            if i%4==0:
                box('Steel',point(i,-.05,1.55 if fenced else .5),
                    (.095,3.2 if fenced else 1.08,.095),tangent[i],'GuardPost')
                if fenced:
                    arm=[(-.09,3.12),(.27,3.85),(.36,3.85),(.0,3.12)]
                    for shift in (-.045,.045):
                        delta=shift*xyz(tangent[i,0],0,tangent[i,1])
                        quad('Steel',[point(i,d,h)+delta for d,h in arm],
                             name='GuardPost',flip=shift*side<0)
            if side==1 and (i>=1970 or i<121):
                outer=offsets
                offsets=width+rightgap
                panel('#Divider','Wall',wall)
                if i<120:
                    advert('PitBlue' if i%12<4 else 'Wing',i%4,4,.09,.91)
                offsets=outer

def strut(a,b,size,name):
    axis=(b-a)/np.linalg.norm(b-a)
    u=np.cross(axis,xyz(0,1,0) if abs(axis[1])<.95 else xyz(1,0,0))
    u*=size*.5/np.linalg.norm(u)
    v=np.cross(axis,u)
    ring=[-u-v,u-v,u+v,-u+v]
    quad('Steel',[a+r for r in reversed(ring)],name=name)
    quad('Steel',[b+r for r in ring],name=name)
    for p,q in zip(ring,ring[1:]+ring[:1]):
        quad('Steel',[a+p,a+q,b+q,b+p],name=name)


def sign_face(name,mat,c,direction,w,h):
    a=xyz(-direction[1],0,direction[0])*w*.5
    b=xyz(0,h*.5,0)
    quad(mat,[c-a-b,c+a-b,c+a+b,c-a+b],name=name)


def start_gate():
    def p(x,y,z):
        return pos(0)+xyz(x,y,z)
    for z in (-10.94,9.5):
        for x in (-.49,.49):
            box('Wall',p(x,3,z),(.23,6.25,.24),name='Gate')
        for y in range(1,6):
            dx=.49*(-1)**y
            strut(p(dx,y,z),p(-dx,y+1,z),.09,'Gate')
    box('Wall',p(0,6.66,-.65),(1.22,1.32,22),name='Gate')
    for side in (-1,1):
        sign_face('Gate','GateFace',p(.65*side,6.66,-.65),(-side,0),22,1.32)
        box('Steel',p(.53*side,5.94,-.65),(.12,.13,22),name='Gate')
    for z in np.arange(-11,10,.8):
        box('Steel',p(0,5.93,z),(1.16,.13,.09),name='Gate')
    # At 4.96 s the signal remains ahead after passing under the banner.
    mast=14
    box('Wall',p(mast,2.45,9.5),(.26,5.2,.26),name='StartSignal')
    box('Paint',p(mast,4.44,8.91),(.84,.16,1.96),name='StartSignal')
    box('Dark',p(mast,5.24,8.53),(.62,1.44,1.36),name='StartSignal')
    for z in (8.22,8.84):
        for y in (4.94,5.57):
            for k in range(16):
                def lens(t,r):
                    return p(mast-.36,y+r*sin(t),z+r*cos(t))
                a,b=k*pi/8,(k+1)*pi/8
                quad('Mint' if y<5 else 'Dark',
                     [lens(a,.245),lens(b,.245),lens(b,.025),lens(a,.025)],
                     name='StartSignal')
            box('Dark',p(mast-.46,y+.255,z),(.34,.035,.55),name='StartSignal')


def dunlop_arch():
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


def track_furniture():
    start_gate()
    dunlop_arch()
    streetlights()
    for turn,side,count in [(184,-1,3),(589,1,2),(807,-1,2),(1180,-1,3),(1723,-1,4)]:
        for n in range(50,50*count+1,50):
            i=turn-n
            r=side*(width[i]+(left if side<0 else rightgap)[i]-1.15)
            c=pos(i,r,2.25)
            box('Steel',c-xyz(0,1.14,0),(.11,2.46,.11),tangent[i],'BrakeBoard')
            box('Dark',c,(.13,.84,2),tangent[i],'BrakeBoard')
            sign_face('BrakeBoard','M'+str(n),c-.1*xyz(tangent[i,0],0,tangent[i,1]),
                      tangent[i],1.96,.8)
    for i in range(810,864,9):
        c=pos(i,-width[i]-left[i]+.6,2.06)
        box('Steel',c,(8.94,1.72,.14),tangent[i],'TrackSign')
        sign_face('TrackSign','Dunlop',c+.11*xyz(lateral[i,0],0,lateral[i,1]),
                  -lateral[i],8.9,1.68)
        for d in (-3,3):
            box('Steel',c+xyz(d*tangent[i,0],-1.16,d*tangent[i,1]),
                (.12,2.5,.12),tangent[i],'TrackSign')


def surroundings():
    # Continue the verge behind the walls down to a common grass plane.
    def surface(points,mat='Grass'):
        quad(mat,points,[(v[0]/9,v[2]/9) for v in points],'Ground')

    # Keep the exported extent below 480 m for signed 16-bit road heights.
    for x in range(-364,440,12):
        for z in range(-354,474,12):
            surface([xyz(x+u,-3,z+v) for u,v in ((0,0),(0,12),(12,12),(12,0))])
    for side,gap in [(-1,left),(1,rightgap)]:
        offset=width+gap
        if side>0:
            offset=offset+np.where((s>=join_start)|(s<pit_exit),pit_depth,0)
        def edge(i):
            a=pos(i,side*offset[i],-.05)
            b=pos(i,side*(offset[i]+6))
            b[1]=-3.1
            return a,b
        for i in range(L):
            a,b=edge(i)
            c,d=edge((i+1)%L)
            surface([a,b,d,c] if side>0 else [c,d,b,a])

    # Main straight, X along the grid, positive Z towards the paddock.
    def block(mat,x,y,z,w,h,d,name='PitBuilding'):
        box(mat,xyz(x,y,z),(w,h,d),name=name)

    block('Cement',43,-1.65,33,142,3.3,24)
    for start,n,z in [(-24,7,16),(11,20,21.5)]:
        length=n*5
        x=start+length/2
        block('Wall',x,1.8,z+6,length,4.6,8)
        block('Paint',x,4.17,z+4.8,length+.6,.32,11)
        block('Yellow',x,4.44,z-.65,length+.6,.28,.18)
        block('Kerb',x,4.64,z-.65,length+.6,.12,.18)
        for j in range(n):
            u=start+j*5
            block('Dark',u+2.5,1.88,z+1.94,4.68,3.68,.16)
            block('Wall',u+.14,1.85,z+.45,.28,4.4,.8)
            block('Steel',u+2.5,3.63,z+.46,4.7,.28,.32)
            block('Lamp',u+2.5,3.44,z+.46,2.2,.07,.15)

    def office(x,z,w,d,h,base=0):
        block('Wall',x,(h+base-3.4)/2,z,w,h+base+3.4,d,'Office')
        block('Dark',x,h+base-1.28,z,w+.12,1.45,d+.12,'Office')
        for u in np.linspace(-w/2,w/2,int(w/2)+1):
            for side in (-1,1):
                block('Paint',x+u,h+base-1.28,z+side*d/2,.12,1.55,.24,'Office')
        block('Steel',x,h+base+.12,z,w+1.3,.25,d+1.4,'Office')
        block('Paint',x,h+base-.08,z,w+.9,.18,d+1,'Office')

    office(32,27,16,8,4,4.4)
    # Red timing booth above the pit canopy, visible just past the gantry.
    block('Steel',16,4.42,23,4.8,.24,4.2,'Office')
    block('Kerb',16,5.65,23,4.6,2.25,4,'Office')
    block('Dark',16,6.1,23,4.68,.84,4.08,'Office')
    block('Paint',16,6.85,23,5,.18,4.4,'Office')
    for x in (13.7,16,18.3):
        block('Paint',x,6.1,20.94,.1,.9,.12,'Office')
    office(121,19,10,7,5,1.4)
    office(98,-20,17,10,6,.6)
    office(-50,-32,26,9,4)
    office(3,48,25,8,5)

    # Separate cantilever roofs with stepped benches and aisle breaks.
    for x,w,z in [(-11,32,-16.5),(54,46,-12.5)]:
        def stand(mat,u,y,r,a,b,c):
            block(mat,x+u,y,z-r,a,b,c,'Grandstand')
        for row in range(10):
            h=.82+.39*row
            r=.42+.82*row
            stand('Cement',0,(h-3.3)/2,r,w,h+3.3,.82)
            for u in (-w/3,0,w/3):
                stand('Mint',u,h+.15,r,w/3-1.15,.26,.42)
                stand('Steel',u,h+.36,r+.22,w/3-1.15,.34,.08)
        for u in np.linspace(-w/2+.3,w/2-.3,7):
            stand('Steel',u,5.3,7.8,.24,6.4,.24)
            strut(xyz(x+u,5.6,z-7.8),xyz(x+u,8.2,z-2),.16,'Grandstand')
            stand('Steel',u,8.24,4.1,.18,.32,9.6)
            stand('Steel',u,1.25,0,.08,1.3,.08)
        stand('Steel',0,1.86,0,w,.09,.09)
        stand('Wall',0,8.52,4.1,w+1,.24,9.8)
        stand('Steel',0,8.58,-.8,w+1,.31,.12)
        # Exposed roof purlins and cross rails on the front safety railing.
        for r in (1,3,5,7):
            stand('Steel',0,8.31,r,w,.2,.12)
        for h in (1.16,1.51):
            stand('Steel',0,h,0,w,.045,.045)

    # Trackside floodlight banks above the safety fences.
    for i in (180,745,1110,1630):
        base=pos(i,-width[i]-left[i]-3)
        tip=base+xyz(0,17,0)
        strut(base-xyz(0,8,0),tip,.32,'Floodlight')
        box('Steel',tip,(3.6,1.6,.28),tangent[i],'Floodlight')
        for x in (-1.3,-.43,.43,1.3):
            dx,dz=tangent[i]*x+lateral[i]*.24
            for y in (-.38,.38):
                box('Lamp',tip+xyz(dx,y,dz),(.72,.62,.23),tangent[i],'Floodlight')

    # Transmission line visible across the far hairpin.
    for u,v in [(1354,340),(1785,745)]:
        # Compress the distant landscape about the circuit centre.
        focus=xyz(80,0,170)
        foot=focus+.84*(aerial(u,v)-focus)
        def leg(k,i):
            r=4.4-.38*k
            return foot+xyz(r*(-1 if i in (0,3) else 1),-3.3+5*k,r*(-1 if i<2 else 1))
        for k in range(10):
            for i in range(4):
                j=(i+1)%4
                strut(leg(k,i),leg(k+1,i),.26,'Pylon')
                strut(leg(k,i),leg(k,j),.14,'Pylon')
                strut(leg(k,i),leg(k+1,j),.14,'Pylon')
                strut(leg(k,j),leg(k+1,i),.14,'Pylon')
        for y,w in [(32,9),(38,11),(44,8)]:
            for side in (-1,1):
                end=foot+xyz(0,y,side*w)
                for dy in (0,2.5):
                    strut(foot+xyz(0,y+dy,0),end,.22,'Pylon')
                strut(end,end-xyz(0,2,0),.32,'Pylon')


def aerial(u,v):
    x,z=(np.array([u,v])-p[0])@basis*scale
    return xyz(x*rot[0]+z*rot[1],0,z*rot[0]-x*rot[1])


def woodland():
    # Aerial pixels: endpoints and full width of each wooded strip.
    belts=[
        (1190,1230,1370,1365,143), (1138,1279,1330,1422,101),
        (1265,1198,1430,1298,44), (1080,1330,1175,1198,27),
        (1582,1340,1695,990,54), (1704,978,1736,780,23),
        (1230,412,1513,566,41), (1380,509,1448,556,45),
        (1585,663,1683,691,19), (1710,486,1772,688,25),
        (670,650,720,739,65), (490,590,656,620,76),
        (394,373,451,664,111), (429,1130,686,1200,57),
        (365,1161,405,1380,106), (431,1185,504,1303,44),
        (714,1645,831,1551,74), (747,298,819,224,39),
        (898,556,949,383,13), (621,828,718,890,20),
    ]
    random=np.random.default_rng(241)
    occupied=[]
    for u,v,a,b,depth in belts:
        start=aerial(u,v)
        axis=aerial(a,b)-start
        length=np.linalg.norm(axis)
        axis/=length
        across=xyz(-axis[2],0,axis[0])
        rows=max(1,round(depth*scale/6))
        for row in range(rows):
            for along in np.arange(0,length,6):
                offset=((row+random.uniform(.15,.85))/rows-.5)*depth*scale
                root=start+axis*(along+random.uniform(-2,2))+across*offset
                x,z=root[[0,2]]
                h=random.uniform(10,18)
                radius=h*random.uniform(.34,.49)
                if not (-364+radius<x<440-radius and -354+radius<z<474-radius):
                    continue
                delta=root[[0,2]]-center
                gap=np.where((delta*lateral).sum(1)>0,rightgap,left)
                if np.any(np.linalg.norm(delta,axis=1)<width+gap+radius+3):
                    continue
                if any((x-i)**2+(z-j)**2<16 for i,j in occupied):
                    continue
                occupied.append((x,z))
                root[1]=-3.5
                top=root+xyz(0,h,0)
                angle=random.uniform(0,pi)
                mat='Tree'+str(random.integers(2,5))
                for theta in (angle,angle+pi/2):
                    r=xyz(cos(theta),0,sin(theta))*radius
                    quad(mat,[root-r,root+r,top+r,top-r],name='Woodland')
    print('trees',len(occupied))


def export(visibility):
    with (out/'Tsukuba.mtl').open('w') as f:
        for mat in sorted({m for _,m in groups}):
            rough,metal,spec={
                'Asphalt':(.74,0,.035),'Lane':(.65,0,.04),
                'Kerb':(.62,0,.04),'KerbRubber':(.71,0,.03),'Chalk':(.68,0,.04),
                'ChalkRubber':(.75,0,.03),'Mint':(.67,0,.04),
                'Paint':(.48,0,.04),'Grass':(.95,0,.022),'Stone':(.9,0,.03),
                'Dark':(.76,0,.025),'Armco':(.57,.15,.038),'Steel':(.48,.5,.04),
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
            if mat=='Tuft' or name=='Woodland':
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
    print('vertices',index-1,'triangles',sum((len(q[0])-2)*(2 if mat=='Tuft' or name=='Woodland' else 1)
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
    woodland()
    export({})
