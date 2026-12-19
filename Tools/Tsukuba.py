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
# Hand picked centre samples. GSI seamlessphoto z18, origin tile (232957,102802).
marks = np.array([
 (329,751),(373,550),(414,362),(425,331),(443,304),(468,284),(496,273),
 (521,274),(544,284),(562,302),(572,324),(573,350),(565,380),
 (491,589),(481,624),(478,659),(480,691),(490,769),(490,809),(482,846),
 (464,888),(438,944),(434,971),(440,994),(455,1013),(478,1026),(502,1028),
 (524,1019),(541,1002),(548,980),(579,717),(586,694),(602,672),(624,657),
 (650,651),(687,650),(789,648),(833,643),(871,630),(908,609),(939,581),
 (986,521),(1022,474),(1049,432),(1070,390),(1108,229),(1117,213),(1132,201),
 (1150,195),(1169,195),(1188,202),(1204,216),(1213,235),(1214,255),(1204,284),
 (1187,316),(1169,342),(919,672),(666,1006),(618,1068),(580,1103),(532,1128),
 (477,1141),(422,1138),(374,1121),(334,1092),(306,1054),(290,1010),(286,963),
 (291,925)],float)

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
forward=np.array([.214,-.97684])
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

straighten(-98,184,32)
straighten(1286,1723,33)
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
    spans=[(184,223,55),(223,315,35),(413,467,-105),(505,555,75),
           (593,683,-25),(807,859,35),(919,990,-80),(1046,1119,-170),
           (1179,1256,25),(1256,1286,105),(1723,1852,100),(1852,1947,90)]
    # Linear blend through the junctions.
    nominal=np.zeros(L)
    for a,b,r in spans: nominal[a:b]=1/r
    fixed=(s<184)|((s>=1286)&(s<1723))|(s>=1947)
    def blend(k):
        v=smooth(k,5)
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
        A=np.vstack([J[::10].reshape(-1,len(basis)),H[::10]*23,np.eye(len(basis))*92])
        e=np.r_[(xy[1::10]-np.roll(reference,-1,axis=0)[::10]).ravel(),
                (yaw-headings)[::10]*23,coeff*92]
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
width=profile([(0,15),(135,15),(190,13),(302,13),(361,10),(524,10.2),
 (592,13),(690,13),(815,13),(956,13),(1060,10),(1110,10),(1180,13),
 (1250,13),(1310,10),(1690,10),(1740,10.7),(1910,10.7),(1985,15)])/2
bank=profile([(0,0),(145,0),(203,.05),(298,.05),(349,.015),(402,0),
 (436,-.03),(467,-.03),(514,.05),(548,.05),(573,0),(612,-.1),(659,-.1),
 (707,-.015),(761,0),(818,.05),(850,.05),(899,0),(938,-.015),(1090,-.015),
 (1145,0),(1193,.091),(1242,.091),(1287,.015),(1360,.012),(1670,.012),
 (1740,.05),(1899,.05),(1960,0)])
line=profile([(80,-.5),(170,-.64),(220,.2),(273,.73),(335,-.72),(410,-.2),
 (450,-.6),(515,.43),(566,.69),(630,-.71),(704,.66),(777,-.68),(843,.68),
 (899,-.48),(975,-.7),(1110,-.47),(1166,-.66),(1230,.68),(1306,-.55),
 (1560,-.15),(1700,-.67),(1778,.44),(1830,.28),(1907,.72),(1976,-.72)],13)
# Outer margin from pavement to barrier. Inner clearances limited in hairpins.
left=profile([(0,3),(130,4),(190,10),(240,19),(286,13),(337,6),(488,5),(555,7),
 (591,7),(616,12.5),(660,12.5),(679,8),(719,6),(784,7),(838,10),(892,6),(943,5),(1093,5),(1170,9),
 (1218,15),(1266,7),(1330,3.5),(1680,4),(1750,12),(1830,23),(1910,16),(1990,4)])
rightgap=profile([(0,2),(121,2),(180,5),(252,6),(337,5),(500,6),(570,9),
 (633,13),(691,7),(778,5),(850,6),(905,8),(946,16),(997,8),(1070,4),
 (1151,4),(1199,5),(1250,5),(1320,4),(1680,4),(1810,5),(1915,4),(1970,2)])
# Keep both sides of the narrow land between 80R and the back straight clear.
rightgap=np.minimum(rightgap,profile([(910,20),(965,6),(994,2.55),(1073,2.55),
 (1118,7),(1300,8),(1380,2.55),(1466,2.55),(1490,4),(1570,8)]))
# Motorcycle chicane visible 16:51–16:57, referenced to the aerial mosaic.
# The outer shoulder and the shortcut share cross sections with the car line.
def mc_profile(values):
    return smooth(np.interp(s,*np.array(values).T),2.2)

mc_outer=mc_profile([(870,6.55),(881,6.6),(890,9),(898,16),(907,26),
    (916,30),(923,30.6),(931,28.5),(942,21),(955,14),(969,9),(980,6.65),(995,6.55)])
mc_inner=mc_profile([(875,6.55),(898,6.55),(902,7.4),(909,13),(916,18.2),
    (923,19.4),(930,17.4),(942,10.7),(955,6.55),(990,6.55)])
mc_lo,mc_hi=880,980
mc=np.arange(mc_lo,mc_hi+1)
mc_outer[mc]=np.maximum(mc_outer[mc],width[mc]+.42)
mc_inner[mc]=np.maximum(mc_inner[mc],width[mc]+.08)
mc_margin=mc_profile([(875,4),(905,5),(925,4.5),(950,2),(974,1.5),(992,1.5)])
rightgap[mc]=np.maximum(rightgap[mc],mc_outer[mc]+mc_margin[mc]-width[mc])

kerbs={1:[(218,301),(508,548),(681,725),(816,862),(1190,1254),(1848,1919)],
      -1:[(302,363),(423,469),(606,682),(938,997),(1268,1320),(1965,2020)]}

def pos(i,r=0,y=0):
    j=i%L
    x,z=center[j]+lateral[j]*r
    return np.array([x,height[j]-bank[j]*r+y,z])

def xyz(x,y,z):
    return np.array([x,y,z],float)

groups=defaultdict(list)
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

def billboard(mat,c,dir,w,h,double=False):
    a=xyz(-dir[1],0,dir[0])*w*.5
    b=xyz(0,h*.5,0)
    quad(mat,[c-a-b,c+a-b,c+a+b,c-a+b])
    if double: quad(mat,[c+a-b,c-a-b,c-a+b,c+a+b])

def strip(name,mat,i,j,a,b,c,d,y=(0,0,0,0),tile=5,uv=None):
    if uv is None: uv=((i/tile,0),(i/tile,1),(j/tile,1),(j/tile,0))
    pts=[pos(i,a,y[0]),pos(i,b,y[1]),pos(j,d,y[2]),pos(j,c,y[3])]
    if mat in ('Grass','Stone'):
        # Fixed physical texel density even as the island and verges taper.
        span=9.0 if mat=='Grass' else 5.0
        uv=[(p[0]/span,p[2]/span) for p in pts]
    elif mat in ('Kerb','Chalk','ChalkRubber','KerbRubber'):
        # Offset each block to avoid perfectly aligned scuff repeats.
        offset=((i//2)*.38)%1
        uv=[(u+offset,v) for u,v in uv]
    quad(mat,pts,uv,name,b<a)

def rail(i,j,a,b,side,mat,low,high,name,tile=4):
    u,v=i/tile,j/tile
    quad(mat,[pos(i,a,low),pos(j,b,low),pos(j,b,high),pos(i,a,high)],
         [(u,0),(v,0),(v,1),(u,1)],name,side>0)

def rumble(name,mat,i,limits,a,b,c,d,peak):
    """A raised metre of kerb. Keep the boundary edges shared with coarse strips."""
    start,end=limits
    # Crossfall and a rounded, asymmetric ridge in the direction of travel.
    transverse=[(0,0),(.16,.18),(.40,.67),(.62,1),(.80,.65),(1,0)]
    along=[(0,.47),(.14,.70),(.36,.94),(.64,1),(.86,.89),(1,.47)]
    inner,outer=pos(i,a),pos(i,b)
    nxt,far=pos(i+1,c),pos(i+1,d)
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
    island=901<=i<954
    outside=892<=i<914 or 945<=i<973
    kerb='Chalk' if i//2%2 else 'Kerb'
    surface=['Paint','Grass' if 909<=i<936 else 'Mint',
             kerb if 907<=i<934 else 'Paint'] if island else ['Lane']*3
    surface+=['Lane']*3+['Paint',kerb if outside else 'Grass','Grass']
    a,b=rows(i),rows(i+1)
    for k,mat in enumerate(surface):
        heights=[0,0,0,0]
        if mat==kerb:
            if k==2:
                rumble('#MC',mat,i,(907,934),a[3],a[2],b[3],b[2],.055)
            else:
                limits=(892,914) if i<914 else (945,973)
                rumble('#MC',mat,i,limits,a[7],a[8],b[7],b[8],.060)
            continue
        uv=None
        if mat=='Lane':
            uv=[(i/12,a[k]/14),(i/12,a[k+1]/14),((i+1)/12,b[k+1]/14),((i+1)/12,b[k]/14)]
        strip('#MC',mat,i,i+1,a[k],a[k+1],b[k],b[k+1],heights,2,uv)

def track_details():
    # Brake deposits are shaded on #Road in TsukubaPS, with no raised decal.
    # Advertising follows the curved outer barrier. Keep the glyphs continuous.
    def board(i,w,mat,side,bottom,top,pit=False):
        def dist(j):
            if pit: return width[j]+rightgap[j]-.045
            return side*(width[j]+(left if side<0 else rightgap)[j]-.14)
        for j in range(i,i+w):
            u,v=(j-i)/w,(j+1-i)/w
            if side>0: u,v=1-u,1-v
            a,b=dist(j),dist(j+1)
            quad(mat,[pos(j,a,bottom),pos(j+1,b,bottom),pos(j+1,b,top),pos(j,a,top)],
                 [(u,0),(v,0),(v,1),(u,1)],flip=side>0)
    for k in range(9):
        board(196+13*k,13,'Yokohama' if k%3==0 else 'Advan',-1,1.15,4.05)
    for k in range(11):
        board(9+10*k,10,'Bridgestone' if k%2==0 else 'Potenza',1,.12,1.05,True)
    for k in range(8):
        board(802+10*k,10,'Dunlop',-1,1.16,2.32)
    for i in (614,660):
        r=width[i]+rightgap[i]+1.5
        for a in (-5,5):
            box('Steel',pos(i,r+.29,2.7)+xyz(tangent[i,0]*a,0,tangent[i,1]*a),(.25,5.6,.25),tangent[i])
        billboard('Bridgestone',pos(i,r,5.2),lateral[i],15,3.65)
    # Marshal shelter beside the chicane exit.
    i=959
    r=width[i]+rightgap[i]+1.35
    for y,sz,mat in [(1,(4,2.2,2.2),'Cement'),(3,(4,2.1,2.2),'Glass'),(4.23,(5,.23,3.4),'Steel')]:
        box(mat,pos(i,r,y),sz,tangent[i])
    # Inward-angled tops, back straight.
    for i in range(1290,1690,5):
        for side,gap in [(-1,left),(1,rightgap)]:
            r=side*(width[i]+gap[i])
            if side<0 and 1480<=i<1625: continue
            if side==1:
                rail(i,i+5,r,width[i+5]+gap[i+5],side,'Net',1,3.9,'SafetyMesh',2)
                box('Steel',pos(i,r,2.4),(.11,3.1,.11),tangent[i])
            beam(pos(i,r,3.85),pos(i,r-side*.45,4.55),.11)

GRASS_COUNT=224800

def grass_clumps():
    # Allocate in proportion to surface area, keeping the same road exclusions.
    local=np.random.default_rng(311)
    patches=np.asarray([pts for name in ('#Kerb','#Runoff','#MC')
                        for pts,_,_ in groups.get((name,'Grass'),[])
                        if np.linalg.norm(pts[0]-pts[1])>=.45])
    a,b,c,d=patches.transpose(1,0,2)
    weights=np.linalg.norm(np.cross(c-a,d-b),axis=1)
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
    pts=np.stack([lo,hi,hi+up,lo+up],axis=1)
    uv=np.tile([[0.,0.],[.25,0.],[.25,1.],[0.,1.]],(len(j),1,1))
    uv[:,:,0]+=local.integers(4,size=(len(j),1))*.25
    # Sort by small spatial cells to make consecutive index ranges cullable.
    cell=np.floor(lo[:,[0,2]]/8)
    order=np.lexsort((lo[:,0],cell[:,1],cell[:,0]))
    groups['Verge','Tuft']=list(zip(pts[order],uv[order],np.zeros(len(j),bool)))

def guardrail(i,a,b,side):
    # 17:12-13: three stacked pressed panels. The loader stores 50 UV
    # steps per tile. Align the six crests with those steps, top to bottom.
    profile=[(-.12,.018),(0,.018)]
    for row in range(3):
        for q,depth in [(1,.027),(3,.084),(5,.084),(7,.031),(8,.021),
                        (9,.031),(11,.084),(13,.084),(15,.027),(16,.018)]:
            # Truncation around world Y=0 merges two 13.92 mm cells.
            # Keep at least 29 mm between adjacent folds across that band.
            h=q*.021+{1:.008,7:-.008,9:.008,15:-.008}.get(q,0)
            profile.append((row*.336+h,depth))
    profile.extend([(1.04,.049),(1.04,-.098),(.99,-.098)])
    u=(i%5)*.2
    def edge(j,r):
        p=pos(j,r)
        across=xyz(lateral[j,0],0,lateral[j,1])*side
        return [p+xyz(0,h,0)-across*depth for h,depth in profile]
    start,end=edge(i,a),edge(i+1,b)
    for k in range(len(profile)-1):
        v,w=[max(0,min(1,round(y/.021)*.02)) for y,_ in profile[k:k+2]]
        if k==0: v,w=.02,0
        if k==32: v,w=.98,.92
        quad('Armco',[start[k],end[k],end[k+1],start[k+1]],
             [(u,v),(u+.2,v),(u+.2,w),(u,w)],'GuardBeam',side>0)
    # Post flanges and spacers behind the web, on a 5 m panel module.
    if i%5 in (0,2):
        t=.5 if i%5==2 else 0
        base=(1-t)*pos(i,a)+t*pos(i+1,b)
        along=(1-t)*tangent[i]+t*tangent[i+1]
        across=xyz(-along[1],0,along[0])*side
        for off,w,d in [(.035,.15,.042),(.108,.044,.111),(.176,.15,.036)]:
            box('Steel',base+across*off+xyz(0,.29,0),(w,1.47,d),along,'GuardPost')
        for row in range(3):
            box('Steel',base+xyz(0,.168+.336*row,0),(.12,.102,.052),along,'GuardPost')

def roads():
    track_details()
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
                apron=side==1 and (i<180 or i>=1940)
                green=(side==-1 and (i>=1950 or i<10 or 580<=i<606 or 762<=i<800)
                           or side==1 and (1919<=i<1965 or 103<=i<120))
                mat=paint if curb else ('Mint' if green else ('Cement' if apron else 'Grass'))
                bounds=(w+.16*side,w+1.05*side,v+.16*side,v+1.05*side)
                if curb:
                    peak=.082 if curb[0] in (218,606,816,1190) else .065
                    rumble('#Kerb',mat,i,curb,*bounds,peak)
                else:
                    strip('#Kerb',mat,i,i+1,*bounds,tile=2)
                for m in range(4):
                    stone=gap[i]>8 and m>0 and not (side<0 and 573<=i<=696)
                    mat='Cement' if apron else ('Stone' if stone else ('Mint' if side<0 and m==0 and (605<=i<=655 or i>=1965) else 'Grass'))
                    strip('#Runoff',mat,i,i+1,edge(i,m),edge(i,m+1),edge(j,m),edge(j,m+1),
                          tile=5)
            def pit_back(k):
                z=edge(k,4)+8
                if 0<=k<=141:
                    weight=max(0,min(1,k/3,(141-k)/10))
                    z+=(20.47-z)*weight
                return z
            # Paved pit lane behind the divider, open at both ends.
            if side==1 and (i>=1940 or i<180):
                a,b=edge(i,4),edge(j,4)
                strip('#Pit','Lane',i,i+1,a,a+4,b,b+4,tile=13)
                strip('#Pit','Lane',i,i+1,a+4,pit_back(i),b+4,pit_back(j),tile=13)
                strip('PitLine','Yellow',i,i+1,a+2,a+2.13,b+2,b+2.13,(.018,)*4)
                if i>=1985 or i<127:
                    rail(i,i+1,a,b,side,'Wall',-.08,1.1,'#Divider')
                    rail(i,i+1,a+.26,b+.26,-side,'Wall',-.08,1.1,'#Divider')
                    strip('DividerCap','Dark',i,i+1,a,a+.26,b,b+.26,(1.1,)*4)
            pit=8 if side==1 and (i>=1940 or i<180) else 0
            a,b=(pit_back(i),pit_back(j)) if pit else (edge(i,4),edge(j,4))
            wall='Wall' if i<190 or i>1920 else 'Armco'
            if gap[i]>9: wall='Wall'
            if (340<=i<565 or 706<=i<789 or 985<=i<1134 or
                side==1 and 1498<=i<1580 or side==-1 and 1670<=i<1750):
                wall='Buffer' if i//3%7 else 'Wall'
            if side==-1 and (172<=i<318 or 1134<=i<1280 or 797<=i<885): wall='Wall'
            if side==-1 and (135<=i<315 or 1118<=i<1270):
                rail(i,i+1,a,b,side,'Acoustic',1,5.35,'SoundWall',3)
                if i%4==0: box('Steel',pos(i,a+.075,3.2),(.12,4.4,.1),tangent[i])
            if side==1 and 864<=i<883: wall='Wall'
            # Both faces are visible from the neighbouring lane at the split.
            if 780<=i<1120 or 1320<=i<1600:
                rail(i,i+1,a,b,-side,wall,-.12,1.04,'RailBack')
                if side<0 or 1320<=i<1600:
                    rail(i,i+1,a,b,-side,'Net',1,3.9,'SafetyMesh',2)
            if wall=='Armco':
                rail(i,i+1,a,b,side,wall,-.12,1.04,'#BarrierProxy')
                guardrail(i,a,b,side)
            else:
                rail(i,i+1,a,b,side,wall,-.12,1.04,'#Barrier')
            rail(i,i+1,a,b,side,'Cement',-7,-.1,'Skirt')
            if not pit and not (side<0 and (584<=i<690 or 1480<=i<1625)) and (side==-1 or 315<i<770 or 1100<i<1290) and not (side<0 and (135<=i<315 or 1118<=i<1270)):
                rail(i,i+1,a,b,side,'Net',1,3.9,'SafetyMesh',2)
                if i%5==0: box('Steel',pos(i,a,2.4),(.11,3.1,.11),tangent[i])
            if i%5==0 and not pit:
                if side==-1 and not (580<=i<690 or 1480<=i<1625): rail(i,i+5,a,edge((i+5)%L,4),side,'Steel',3.87,3.94,'Cable')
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
    for i in range(-56,123,4):
        a=width[i]+rightgap[i]
        b=width[i+4]+rightgap[i+4]
        if -14<=i<=3 or 25<=i<=115:
            for face in (1,-1):
                rail(i,i+4,a+.09,b+.09,face,'Net',1.1,2.45,'PitMesh',2)
            beam(pos(i,a+.09,2.45),pos(i+4,b+.09,2.45),.068)
            box('Steel',pos(i,a+.09,1.82),(.085,1.51,.085),tangent[i])
    for i0 in (184,589,807,1180,1723):
        for n in (50,100,150,200):
            if n==200 and i0!=1723 or i0 in (589,807) and n>100: continue
            i=i0-n
            side=1 if i0==589 else -1
            a=side*(width[i]+(rightgap if side>0 else left)[i]-.35)
            billboard('M'+str(n),pos(i,a,2.24),tangent[i],1.82,1)
            box('Steel',pos(i,a,1.45),(.08,1.35,.08),tangent[i])
    for i in [12,335,642,956,1350,1850]:
        box('Dark',pos(i,-width[i]-left[i]+.8,5.4),(.25,.25,.25),name='@Camera%04d'%i)

def beam(a,b,size,mat='Steel'):
    # Square section strut in an arbitrary direction.
    axis=b-a
    axis/=np.linalg.norm(axis)
    u=np.cross(axis,xyz(0,1,0) if abs(axis[1])<.95 else xyz(1,0,0))
    u*=.5*size/np.linalg.norm(u)
    v=np.cross(axis,u)
    ring=[-u-v,u-v,u+v,-u+v]
    quad(mat,[a+r for r in reversed(ring)])
    quad(mat,[b+r for r in ring])
    for p,q in zip(ring,ring[1:]+ring[:1]):
        quad(mat,[a+p,a+q,b+q,b+p])

def signal(c,mat):
    def rim(k,r,x):
        t=k*pi/8
        return c+xyz(x,r*cos(t),r*sin(t))
    for k in range(16):
        def band(m,r,x,s,y):
            quad(m,[rim(k,r,x),rim(k+1,r,x),rim(k+1,s,y),rim(k,s,y)],flip=True)
        band('Steel',.16,0,.16,-.075)
        band('Dark',.16,-.075,.122,-.085)
        band(mat,.122,-.085,.066,-.109)
        if k<4 or k>=12:
            band('Dark',.16,-.075,.16,-.22)
            band('Dark',.153,-.22,.153,-.075)
    for k in range(4):
        quad(mat,[rim(4*k+j,.066,-.109) for j in (0,1,2,3)],flip=True)
        quad(mat,[rim(4*k+j,.066,-.109) for j in (0,3,4)]+[c+xyz(-.109,0,0)],flip=True)

def pit_panel(mat,i,z,y,w,h,index,columns,rows):
    # Inset each atlas rectangle by .02 UV, the simulator's coordinate step.
    a=index%columns/columns
    b=1-(index//columns+1)/rows
    x0,x1=a+.02,a+1/columns-.02
    y0,y1=b+.02,b+1/rows-.02
    c=pos(i,z,y)
    x=xyz(tangent[i,0],0,tangent[i,1])*w*.5
    up=xyz(0,h*.5,0)
    quad(mat,[c+x-up,c-x-up,c-x+up,c+x+up],[(x0,y0),(x1,y0),(x1,y1),(x0,y1)])

def windbreak():
    # Leaf masses sit on branches, rather than revolving towards the camera.
    local=np.random.default_rng(504)
    def limb(a,b,r1,r2,sides):
        d=b-a
        d/=np.linalg.norm(d)
        u=np.cross(d,xyz(1,0,0) if abs(d[0])<.9 else xyz(0,0,1))
        u/=np.linalg.norm(u)
        v=np.cross(d,u)
        ring=[u*cos(t)+v*sin(t) for t in np.arange(sides)*2*pi/sides]
        for k,(l,r) in enumerate(zip(ring,ring[1:]+ring[:1])):
            x,y=k/sides,(k+1)/sides
            quad('Bark',[a+r1*l,a+r1*r,b+r2*r,b+r2*l],
                 [(x,0),(y,0),(y,1),(x,1)],'Branch')
    def spray(c,r,angle,lean):
        cell=local.integers(4)
        x,y=(cell%2)*.5,(cell//2)*.5
        u=xyz(-sin(angle),0,cos(angle))*r
        v=xyz(cos(angle)*sin(lean),cos(lean),sin(angle)*sin(lean))*r*local.uniform(.72,1.04)
        uv=[(x,y),(x+.5,y),(x+.5,y+.5),(x,y+.5)]
        for flip in (False,True):
            quad('TreeCrown',[c-u-v,c+u-v,c+u+v,c-u+v],uv,'Leaves',flip)
    def tree(p,h):
        stem=p+xyz(local.uniform(-.5,.5),h*.59,local.uniform(-.5,.5))
        limb(p-xyz(0,1.3,0),stem,h*.029,h*.012,7)
        phase=local.uniform(0,2*pi)
        for j in range(8):
            a=j*2.4+phase
            radial=xyz(cos(a),0,sin(a))
            root=p+(stem-p)*(.51+j*.066)
            tip=p+radial*h*local.uniform(.17,.29)*(1-j*.076)+xyz(0,h*(.53+j*.061),0)
            limb(root,tip,h*.008,h*.0015,4)
            r=h*local.uniform(.21,.29)
            for angle,lean in [(a,.14),(a+1.4,-.33),(a+.3,1.09)]:
                spray(tip+radial*local.uniform(-.32,.32),r,angle,lean)
    # Tall canopy on the left at 17:33-36. Keep the infield side of the
    # straight clear of the motorcycle lane behind the fence.
    for start,end,side,step in [(1484,1621,-1,4),(1158,1228,-1,6),
                                (787,829,-1,7),(880,907,-1,6),(664,690,1,7)]:
        gap=left if side<0 else rightgap
        for i in range(start,end,step):
            distance=width[i]+gap[i]+local.uniform(5,11)
            h=local.uniform(8.8,14.5)
            p=pos(i,side*distance)
            p[1]=height[i]-.45
            if np.min(np.linalg.norm(center-p[[0,2]],axis=1)-width)<7: continue
            tree(p,h)
    for i in range(1479,1623):
        p=pos(i,-width[i]-left[i]-local.uniform(2.95,4.6),local.uniform(.65,1.32))
        for angle in (0,1.47,2.8):
            spray(p,local.uniform(1.15,2.35),angle,local.uniform(-.34,.35))

def roadside():
    # High twin lamps and the low service building on the right, 17:33-36.
    for i,side in [(1294,1),(1334,1),(1378,1),(1422,1),(1466,1),(1511,1),
                   (1557,1),(1603,1),(1649,1),(1694,1),(1507,-1),(1666,-1)]:
        r=side*(width[i]+(left if side<0 else rightgap)[i]+.65)
        base=pos(i,r)
        tip=base+xyz(0,10.3,0)
        direction=xyz(tangent[i,0],0,tangent[i,1])
        beam(base-xyz(0,2,0),tip,.155)
        beam(base-xyz(0,.5,0),base+xyz(0,1.4,0),.25)
        for sign in (-1,1):
            end=tip+direction*sign*1.84+xyz(0,.54,0)
            beam(tip-xyz(0,.39,0),end,.087)
            box('Dark',end,(.84,.2,.43),tangent[i])
            box('Paint',end-xyz(0,.12,0),(.76,.07,.37),tangent[i])
    # Soft barriers sit in front of the steel containment system.
    for i in range(1500,1578,3):
        r=width[i]+rightgap[i]
        box('Wall' if i%21==0 else 'Buffer',pos(i,r+.09,.42),(2.97,.88,.19),tangent[i])
    for i in (1568,1590):
        r=width[i]+rightgap[i]+11
        for y,dims,mat in [(1.4,(21,5.6,6),'Wall'),(4.45,(22,.44,7),'Steel'),
                            (3.05,(20.6,1.3,6.12),'Glass')]:
            box(mat,pos(i,r,y),dims,tangent[i])
        for j in (-9,-6,-3,0,3,6,9):
            box('Paint',pos(i+j,r-3.12,3),(.12,2.1,.12),tangent[i])
        billboard('Circuit' if i==1568 else 'Potenza',pos(i,r-3.23,5.2),lateral[i],17,1.64)
    # Distant lattice steel towers visible beyond the second hairpin.
    for x,z,h in [(279,383,32),(365,247,34),(85,339,29)]:
        def leg(k,t):
            half=2.85-2.36*t
            return xyz(x+half*(1 if k%4<2 else -1),-3+t*h,z+half*(1 if k%4 in (1,2) else -1))
        for k in range(4):
            beam(leg(k,0),leg(k,1),.16)
            for j in range(7):
                a,b=j/7,(j+1)/7
                beam(leg(k,a),leg(k+1,b),.083)
                beam(leg(k,b),leg(k+1,a),.083)
                beam(leg(k,b),leg(k+1,b),.1)
        for f,w in [(.64,6),(.78,5),(.92,4)]:
            for sign in (-1,1):
                arm=xyz(x+sign*w,h*f-3,z)
                beam(arm,xyz(x,h*f-3,z),.16)
                beam(arm,xyz(x,h*f-.8,z),.11)
                beam(arm,arm-xyz(0,.92,0),.17,'Dark')

def scenery():
    windbreak()
    roadside()
    # Roofed pits with open bays, fascia, service doors and numbering bands.
    for k in range(32):
        i=4+k*4
        for a,y,sz,m in [(20.5,1.55,(3.93,3.4,.24),'Dark'),(19,3.45,(4,.46,6.6),'Wall'),
                         (16,3.8,(4,.52,.13),'Blue'),(17,1.5,(.18,3.45,.21),'Wall'),
                         (17.4,3.2,(3.8,.08,.15),'Steel')]:
            box(m,pos(i,a,y),sz,tangent[i],name='#Garage' if a==17 else 'Scenery')
        for z,y,sz,mat in [(18,3.12,(2.25,.09,.22),'Paint'),
                            (20.31,2.86,(3.9,.32,.24),'Steel'),
                            (16.02,3.36,(4,.1,.2),'Dark')]:
            box(mat,pos(i,z,y),sz,tangent[i])
        if i>=44:
            for y in (4.42,4.96):
                beam(pos(i-2,16.5,y),pos(i+2,16.5,y),.065)
            for j in (i-2,i):
                beam(pos(j,16.5,3.62),pos(j,16.5,4.99),.075)
            beam(pos(i,17,2.39),pos(i,16.08,3.29),.11)
    for i in (-7,):
        for y,sz,m in [(1.6,(15,4.2,9),'Cement'),(4,(16,.8,10),'Blue'),
                       (5.5,(15,2.3,9),'Glass'),(6.9,(17,.6,11),'Wall'),(8.2,(12,2.1,8),'Glass'),
                       (9.5,(14,.55,10),'Paint'),(10,(13,.46,9),'Blue')]:
            box(m,pos(i,21,y),sz)
        for x in range(-13,1,2):
            box('Paint',pos(x,16.45,5.52),(.13,2.45,.18))
        for x in range(-12,0,2):
            box('Paint',pos(x,16.95,8.2),(.1,2.17,.14))
        for y in (5.07,7.85):
            box('Steel',pos(i,16.43 if y<6 else 16.93,y),(15 if y<6 else 12,.075,.11))
        box('Steel',pos(i,21,12),(.1,5,.1))
    for i in (-43,-23,15,35,55,75,95,115):
        billboard('Circuit',pos(i,-width[i]-left[i]+.23,.55),-lateral[i],8,.83)
    # Window divisions and edge beams on the officials' booth.
    for x in range(-10,-3):
        box('Steel',pos(x,-13.45,6.87),(.065,2.35,.09))
    # Glazed upper storey and canopy over the first pit boxes.
    for i in range(4,44,4):
        for z,y,size,mat in [(19,5.32,(4,2.62,5.7),'Glass'),(19,6.8,(4,.26,6.5),'Wall'),
                             (16.08,5.4,(.14,2.66,.17),'Paint'),(15.85,4.35,(4,.27,.32),'Steel')]:
            box(mat,pos(i,z,y),size,tangent[i])
    for i in [6,20,34]: billboard('Bridgestone',pos(i,15.97,6),lateral[i],11,1.13)
    box('Blue',pos(-7,21,10.45),(14,1.1,10))
    billboard('Circuit',pos(-7,15.94,10.48),(0,1),12,1)
    # Pit fascia, rain gutter, garage dividers, recessed roller shutters.
    for k in range(32):
        i=4+4*k
        for z,y,dims,mat in [(15.68,3.13,(4,.10,.17),'Steel'),
                              (15.74,3.64,(4,.09,.16),'Paint'),
                              (18.77,1.52,(.16,3.26,3.4),'Cement')]:
            box(mat,pos(i,z,y),dims,tangent[i],name='#Garage' if z==18.77 else 'Scenery')
        # The wall sits on the bay boundary. Centre each shutter between walls.
        j=i+2
        opening=(0,.08,1.64,0,2.25,.61,0,1.93,0,1.12,0)[k%11]
        pit_panel('Garage',j,20.13,(2.98+opening)*.5,3.84,2.98-opening,(k*5+k//4)%8,4,2)
        box('Steel',pos(j,20.08,opening+.035),(3.84,.07,.09),tangent[j])
        box('Dark',pos(j,20.26,1.48),(3.86,3,.095),tangent[j],name='#Garage')
        # Floor paint, side trim and a transverse drain just inside each bay.
        for z,depth,mat in [(16.6,.09,'Paint'),(17.1,.14,'Dark'),(17.23,.06,'Steel')]:
            strip('GarageTrim',mat,i,i+4,z,z+depth,z,z+depth,(.021,)*4)
        for side in (-1,1):
            pt=pos(j,20.06,1.48)+xyz(tangent[j,0],0,tangent[j,1])*side*1.85
            box('Steel',pt,(.084,3,.13),tangent[j])
        if k%4 in (1,2):
            point=pos(j,18.95,.55)+xyz(tangent[j,0],0,tangent[j,1])*1.21
            box('Blue' if k%4==2 else 'Dark',point,(1.02,1.04,.64),tangent[j],name='#Garage')
            box('Steel',point+xyz(0,.56,0),(1.07,.07,.68),tangent[j])
            for h in (.39,.21,.03,-.15):
                box('Steel',point+xyz(0,h,-.34),(.85,.045,.05),tangent[j])
        box('Wall',pos(i,15.68,2.85),(.46,.63,.115),tangent[i])
        pit_panel('Bay',i,15.60,2.85,.44,.48,k,8,4)
        if k>=10:
            box('Paint',pos(i,16.27,1.52),(.32,3.26,.37),tangent[i],name='#Garage')
            beam(pos(i,16.27,2.02),pos(i,15.73,3.32),.20,'Wall')
        if k%4==1:
            box('Paint',pos(i,15.79,1.72),(.12,3.5,.12),tangent[i],name='#Garage')
        # The first ten bays have a glazed gallery above the roof.
        if k<10:
            box('Steel',pos(i+2,16.09,5.34),(.065,2.54,.12),tangent[i])
            box('Dark',pos(i,16.01,4.84),(4,.07,.1),tangent[i])
    # Trackside timing post on the divider, seen just beyond the line.
    i=9
    z=width[i]+rightgap[i]+.15
    for mat,y,sz in [('Steel',2.43,(.21,3.05,.20)),('Paint',1.46,(2.24,.13,.86)),
                     ('Lamp',2.08,(2.12,1.12,.74)),('Paint',2.72,(2.38,.14,.92)),
                     ('Steel',3.28,(.26,1.08,.28)),('Dark',3.86,(.56,.78,.77))]:
        box(mat,pos(i,z,y),sz,tangent[i])
    for y in (3.6,3.85,4.1):
        box('Steel',pos(i,z,y)-xyz(.335,0,0),(.18,.04,.78))
    for j in range(46,126,8):
        face='Bridgestone' if j%16==14 else 'Potenza'
        billboard(face,pos(j,15.63,3.89),lateral[j],7.86,.91)
    # Vertical aerials and roof-edge safety rail on the timing tower.
    for j in (-11,-7,-4):
        beam(pos(j,19,10.68),pos(j,19,12.8+(j%3)*.68),.065)
    for j in range(-13,0,2):
        beam(pos(j,16.15,10.95),pos(j,16.15,11.89),.06)
    for y in (11.44,11.87):
        beam(pos(-13,16.15,y),pos(-1,16.15,y),.065)
    # Timing gantry and start lights.
    for z in (-9.5,10.25):
        for x in (-.69,.69):
            box('Steel',xyz(x,3.2,z),(.22,6.7,.22))
        for y in range(1,7): box('Steel',xyz(0,y,z),(1.45,.12,.15))
        for y in range(1,6):
            dx=.64*(-1)**y
            beam(xyz(dx,y,z),xyz(-dx,y+1,z),.105)
    for k in range(26):
        z=-9.5+k*.76
        beam(xyz(-.65,5.84,z),xyz(.65,5.84,z+.76),.075)
    box('Wall',xyz(0,6.6,0),(1.38,1.28,20.8))
    billboard('Gantry',xyz(-.72,6.6,0),(1,0),20.8,1.28)
    box('Dark',xyz(-.5,5.12,8.15),(.5,1.8,1.27))
    for k in range(-1,2):
        for y in (4.62,5.1,5.58):
            signal(xyz(-.75,y,8.15+k*.38),'Lamp' if y<4.8 else 'Dark')
    # Stepped grandstands. Offset from local track edge.
    for i,span,rows in [(-12,38,13),(46,32,10),(1820,48,9)]:
        dist=-width[i]-left[i]-3.2
        base=pos(i,dist)
        u=tangent[i]
        v=xyz(lateral[i,0],0,lateral[i,1])
        f=xyz(u[0],0,u[1])
        for k in range(rows):
            h=1.35+.41*k
            c=base-v*k*.82
            box('Cement',c+xyz(0,(h-3)/2,0),(span,h+3,.85),u)
            for a in [-1,0,1]:
                box('Blue',c+xyz(0,h+.13,0)+a*f*span/3,(span/3-1.3,.15,.4),u)
        for a in np.linspace(-span/2,span/2,8):
            c=base-v*(rows-1)*.82+f*a
            box('Steel',c+xyz(0,h*.5+1.7,0),(.16,h+3.4,.16),u)
            beam(c+xyz(0,h+1.52,0),c+v*2.3+xyz(0,h+3.24,0),.115)
            beam(c+xyz(0,h+3.22,0),base+f*a+v*.79+xyz(0,h+3.22,0),.14)
        for a in (-span/2,-span/6,span/6,span/2):
            start=base+f*a
            step=xyz(0,.41,0)-v*.82
            for k in range(0,rows,3):
                beam(start+k*step+xyz(0,1.3,0),start+k*step+xyz(0,2.35,0),.065)
            beam(start+xyz(0,2.35,0),start+step*(rows-1)+xyz(0,2.35,0),.075)
        box('Wall',base-v*rows*.38+xyz(0,h+3.45,0),(span+1,.32,rows*.92),u)
        box('Blue',base+v*.8+xyz(0,h+3.48,0),(span+1,.45,.2),u)
    # Low uncovered bleachers on the OUTSIDE of the first hairpin.
    i=633
    f=xyz(tangent[i,0],0,tangent[i,1])
    v=xyz(lateral[i,0],0,lateral[i,1])
    root=pos(i,width[i]+rightgap[i]+2.9)
    for row in range(6):
        c=root+v*row*.79
        h=1.35+.39*row
        box('Cement',c+xyz(0,(h-4)/2,0),(25,h+4,.82),tangent[i])
        for k in (-1,0,1):
            box('Blue',c+f*8.3*k+xyz(0,h+.14,0),(7.25,.17,.4),tangent[i])
    for k in range(-12,13,3):
        c=root+v*4.3+f*k
        beam(c+xyz(0,3,0),c+xyz(0,4.5,0),.085)
    for y in (4,4.5):
        c=root+v*4.3+xyz(0,y,0)
        beam(c-12*f,c+12*f,.075)
    # Glazed officials' booth under the main stand canopy.
    for y,sz,mat in [(5.6,(8,.25,3.6),'Wall'),(6.87,(7.8,2.35,3.4),'Glass'),(8.15,(8.6,.29,4),'Paint')]:
        box(mat,pos(-7,-15.2,y),sz)
    for x in (-10,-4):
        box('Paint',pos(x,-13.8,2.8),(.18,5.7,.18))
    # Fascia, braces and verticals on the front edge of the main canopy.
    for x in range(-30,7,6):
        box('Paint',pos(x,-12.72,5.02),(.145,10,.145))
        box('Steel',pos(x,-17.6,9.46),(.165,.18,10.5))
    box('Steel',pos(-12,-12.65,9.37),(38,.15,.16))
    for z in np.arange(-9.5,10,.85):
        box('Steel',xyz(0,5.84,z),(1.4,.17,.08))
    box('Steel',xyz(-.68,5.79,0),(.09,.09,20.7))
    # Semi-elliptical tyre bridge across the exit of Dunlop.
    i=873
    def arch(t,r,x):
        return pos(i,r*cos(t),.16+.78*r*sin(t))+xyz(*[tangent[i,0]*x,0,tangent[i,1]*x])
    for k in range(40):
        a,b=k*pi/40,(k+1)*pi/40
        for x in (-1.6,1.6):
            for r,h,mat in [(10,13.2,'Dark')]:
                quad(mat,[arch(a,r,x),arch(a,h,x),arch(b,h,x),arch(b,r,x)],flip=x>0)
        for r in (10,13.2):
            quad('Tread',[arch(a,r,-1.6),arch(a,r,1.6),arch(b,r,1.6),arch(b,r,-1.6)],flip=r==10)
        if 12<=k<28:
            u=(k-12)/16
            quad('Bridge',[arch(a,10.18,-1.64),arch(b,10.18,-1.64),arch(b,12.5,-1.64),arch(a,12.5,-1.64)],
                 [(1-u,0),(1-u-.0625,0),(1-u-.0625,1),(1-u,1)],flip=True)
    # Yellow infill below the white lettering. The chord clears the track by 6.4 m.
    for k in range(12,28):
        a,b=k*pi/40,(k+1)*pi/40
        l,r=arch(a,10,-1.59),arch(b,10,-1.59)
        h=pos(i,0,6.38)[1]
        low_l,low_r=l.copy(),r.copy()
        low_l[1]=low_r[1]=h
        quad('Yellow',[low_l,low_r,r,l],flip=True)
    billboard('Slogan',pos(i,0,6.97)-xyz(tangent[i,0]*1.66,0,tangent[i,1]*1.66),tangent[i],8.5,.86)
    for side in (-1,1):
        for j in (870,872,874,876):
            r=side*(width[j]+(rightgap if side>0 else left)[j]+.12)
            box('Wall',pos(j,r,.57),(1.96,1.2,.48),tangent[j])
    for i in (182,320,458,586,690,795,902,1123,1280,1470,1700,1925):
        a=-width[i]-left[i]-2.3
        for y,sz,m in [(1,(3.4,3.8,2.8),'Wall'),(3.6,(3.4,1.5,2.8),'Glass'),(4.5,(4,.29,3.3),'Blue')]:
            box(m,pos(i,a,y),sz,tangent[i])
    # Painted handrails along the front of the stand.
    for i in (3,45):
        for dx in range(-15,16,3):
            box('Steel',pos(i+dx,-13,1.48),(.07,1.85,.07))
        for y in (1.86,2.41): box('Steel',pos(i,-13,y),(31,.06,.06))
    # Paddock, warehouses and service buildings.
    for x,z,w,d0,h in [(55,33,40,11,4),(107,41,30,9,5),(-49,40,23,8,4),
                      (174,38,32,10,4),(32,-61,65,18,6),(144,-79,43,23,7),
                      (228,-50,36,17,7),(-219,130,50,17,8),(-220,24,42,32,6)]:
        box('Wall',xyz(x,(h-4)/2,z),(w,h+4,d0))
        box('Steel',xyz(x,h,z),(w+1,.48,d0+1))
        for a in range(-w//2+4,w//2-2,6):
            box('Glass',xyz(x+a,h-1.8,z-d0/2-.09),(5,1.8,.1))
    # Infield water and oval, visible beyond the catch fencing.
    quad('Water',[xyz(x,-.8,z) for x,z in [(-106,24.5),(-106,43.5),(-60,43.5),(-60,24.5)]])
    for k in range(96):
        def oval(t,r):
            return xyz(207+(78+r)*cos(t),-.46,180+(69+r)*sin(t))
        a,b=k*pi/48,(k+1)*pi/48
        quad('Lane',[oval(a,0),oval(b,0),oval(b,18),oval(a,18)])
        quad('Wall',[oval(a,18),oval(b,18),oval(b,18)+[0,1,0],oval(a,18)+[0,1,0]])
    # Secondary spectator roof below the main grandstand, visible from the grid.
    for x in range(-53,-32,4):
        box('Steel',pos(x,-14.3,1.85),(.11,3.95,.11))
        beam(pos(x,-14.3,3.8),pos(x,-19.8,3.25),.15)
        beam(pos(x,-14.3,2.7),pos(x,-15.65,3.68),.095)
    box('Wall',pos(-43,-17.1,3.88),(21,.19,6.25))
    # Distant canopy and scattered trees, outside the race surface.
    for _ in range(1450):
        x,z=rng.uniform([-266,-132],[406,418])
        j=np.argmin(np.sum((center-[x,z])**2,axis=1))
        delta=np.array([x,z])-center[j]
        if np.linalg.norm(delta)<width[j]+max(left[j],rightgap[j])+9: continue
        if -202<x<280 and -66<z<260 and (z<123 or x>45): continue
        # Leave gaps in the skyline along the open sections of the circuit.
        if z<0 and x>0 and rng.random()<.76: continue
        if 1290<j<1480 and rng.random()<.87: continue
        if 1480<=j<=1620 and np.linalg.norm(delta)<24: continue
        size=rng.uniform(9,23)
        root=xyz(x,-3.8+size/2,z)
        mat='Tree'+str(rng.integers(2,5))
        t=rng.uniform(0,pi)
        for angle in [t,t+pi/2]:
            billboard(mat,root,(cos(angle),sin(angle)),size*1.05,size,True)
    terrain()

def terrain():
    """Partition the background on the same integer grid as the OBJ loader."""
    import shapely as geo
    origin=pos(-36)[[0,2]]
    extent=np.array([[-300,-160],[420,440]],float)
    scale=max(abs(extent-origin).max(),max(abs(np.asarray(q[0])-pos(-36)).max()
              for qs in groups.values() for q in qs))
    scale=np.float32(round(scale,5))
    def grid(points):
        a=np.asarray(points)-origin
        return np.trunc(a.round(5).astype('f')/scale*32767).astype(int)
    def world(k):
        # Stay just inside each truncation cell, including straight sections
        # that become slightly non-collinear after 16-bit quantization.
        return origin+np.clip(k+.02*np.sign(k),-32767,32767)*scale/32767
    def surface(region,mat,y,span):
        # Triangulate only the exposed polygons, preserving holes and edges.
        for tri in geo.constrained_delaunay_triangles(region).geoms:
            coords=np.asarray(tri.exterior.coords)[:3]
            pts=np.array([world(k) for k in coords])
            if tri.exterior.is_ccw: pts=pts[::-1]
            quad(mat,[xyz(x,y,z) for x,z in pts],(pts-extent[0])/span,'Terrain')
    bounds=geo.box(*grid(extent).ravel())
    pond=geo.box(*grid(np.array([[-106,24.5],[-60,43.5]])).ravel())
    pad=geo.box(*grid(np.array([[-56.5,15.5],[148.5,46.5]])).ravel())
    ring=grid(np.array([q[0][:2] for q in groups['Scenery','Lane']])[:,:,[0,2]])
    outer=grid(np.array([q[0][3] for q in groups['Scenery','Lane']])[:,[0,2]])
    oval=geo.Polygon(outer,[ring[:,0]])
    # Each consecutive pair of skirt panels follows the two outer edges
    # of the course, including the wider pit lane and the MC bypass.
    edges=grid(np.array([q[0][:2] for q in groups['Skirt','Cement']])[:,:,[0,2]])
    sections=geo.polygons(edges.reshape(L,4,2)[:,[0,1,3,2]])
    track=geo.union_all(sections,grid_size=1)
    paved=geo.difference(pad,track,grid_size=1)
    # At cuts through a barrier segment use its nearest existing endpoint.
    # Rounding an intersection separately would introduce a T-junction.
    from shapely.ops import nearest_points
    def align(xy):
        for i,q in enumerate(xy):
            pt=geo.Point(q)
            if pt.distance(track.boundary)<1:
                xy[i]=nearest_points(pt,vertices)[1].coords[0]
        return xy
    vertices=geo.MultiPoint(edges.reshape(-1,2))
    paved=geo.remove_repeated_points(geo.transform(paved,align))
    surface(paved,'Cement',-.79,6)
    # Close elevated edges down to the lawn so low cameras cannot see under them.
    for region,y,mat in [(pond,-.8,'Cement'),(paved,-.79,'Cement'),(oval,-.46,'Wall')]:
        for polygon in geo.get_parts(geo.orient_polygons(region)):
            for loop in [polygon.exterior,*polygon.interiors]:
                line=np.asarray(loop.coords)
                for a,b in zip(line,line[1:]):
                    if region is paved and track.covers(geo.Point((a+b)/2)): continue
                    x,z=world(a)
                    u,v=world(b)
                    quad(mat,[xyz(x,y,z),xyz(u,y,v),xyz(u,-3.4,v),xyz(x,-3.4,z)],name='TerrainSide')
    covered=geo.union_all([track,paved,pond,oval],grid_size=1)
    grass=geo.difference(bounds,covered,grid_size=1)
    surface(grass,'Grass',-3.4,8)
    patches=geo.polygons(grid(np.array([q[0] for mat in ('Grass','Cement')
                                      for q in groups['Terrain',mat]])[:,:,[0,2]]))
    union=geo.union_all([track,pond,oval,*patches])
    assert bounds.area==union.area
    assert geo.area(patches).sum()+oval.area+pond.area+track.area==union.area
    print('removed projected overlap (m2)',round((covered.area+pad.area-paved.area)*(float(scale)/32767)**2,2))

def bake_visibility(executable):
    # Cast rays against opaque architecture only. Ignore alpha cutouts and
    # coplanar markings. Apply visibility to indirect light at receiving vertices.
    import subprocess,tempfile
    if not executable: return {}
    triangles=[]
    samples={}
    for key,qs in groups.items():
        name,mat=key
        if name.startswith('@') or mat.startswith('Tree') or mat in ('Net','Tuft'):
            continue
        if name in ('Grid','PitLine','#BarrierProxy','#Road','#Edge','#Kerb','Skirt'): continue
        if name=='#MC' or name=='#Runoff':
            if mat not in ('Grass','Mint','Stone','Cement','Lane'): continue
        pts=np.asarray([q[0] for q in qs if len(q[0])==4])
        if len(pts)==0: continue
        if name not in ('#MC','#Runoff','#Pit'):
            triangles.append(pts[:,[[0,1,2],[0,2,3]]].reshape(-1,3,3))
        if len(pts)!=len(qs): continue
        normals=np.cross(pts[:,1]-pts[:,0],pts[:,2]-pts[:,0])
        normals/=np.linalg.norm(normals,axis=1)[:,None]
        normals[np.array([q[2] for q in qs],dtype=bool)]*=-1
        if name in ('GuardBeam','#Barrier','#Divider','RailBack','SoundWall'):
            # Fence posts intersect the top rim. Sample in front of the post
            # instead of interpolating a fully enclosed endpoint over a metre.
            pts=pts+.115*normals[:,None,:]
        samples[key]=np.concatenate((pts,np.repeat(normals[:,None,:],4,axis=1)),axis=2)
    tri=np.concatenate(triangles).astype('f')
    rays=np.concatenate(list(samples.values())).reshape(-1,6).astype('f')
    with tempfile.TemporaryDirectory() as tmp:
        src,dst=Path(tmp)/'scene.bin',Path(tmp)/'light.bin'
        with src.open('wb') as f:
            np.array([len(tri),len(rays)],'i').tofile(f)
            tri.tofile(f)
            rays.tofile(f)
        subprocess.run([executable,src,dst],check=True)
        ao=np.fromfile(dst,'f')
    assert len(ao)==len(rays) and np.all((ao>=0)&(ao<=1))
    print('ambient visibility',len(ao),ao.mean(),flush=True)
    # R is decoded as pow(R,4). Keep a diffuse bounce floor.
    packed=np.rint(15*(.075+.925*ao)**.25).astype(int).reshape(-1,4)
    result={}
    i=0
    for key,points in samples.items():
        result[key]=packed[i:i+len(points)]
        i+=len(points)
    return result

def export(visibility):
    with (out/'Tsukuba.mtl').open('w') as f:
        for mat in sorted({m for _,m in groups}):
            rough,metal,spec={
                'Water':(.25,0,.02),'Glass':(.28,0,.045),'Steel':(.43,.77,.04),
                'Armco':(.57,.15,.038),'Asphalt':(.74,0,.035),'Lane':(.65,0,.04),
                'Kerb':(.62,0,.04),'KerbRubber':(.71,0,.03),'Chalk':(.68,0,.04),
                'ChalkRubber':(.75,0,.03),'Mint':(.67,0,.04),'Tread':(.81,0,.025),
                'Paint':(.48,0,.04),'Grass':(.95,0,.022),'Stone':(.9,0,.03),
                'Lamp':(.32,0,.04),'Blue':(.52,0,.04),'Dark':(.76,0,.025),
            }.get(mat,(.82,0,.035))
            f.write(f'newmtl {mat}\nKd 1 1 1\nKs {spec} {spec} {spec}\nMetallic {metal}\nRoughness {rough}\nd 1\nmap_Kd {mat}.dds\n')
            if mat=='Tuft': f.write('map_Ns Grass.dds\n')
            if mat=='Glass': f.write('Clearcoat 1\n')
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
            if name=='GuardBeam':
                # Smooth the stamped bends across neighbouring metre sections.
                # The top flange and its return retain their crisp folds.
                pts=vertices[:,:3].round(5)
                smooth=np.tile(np.repeat(np.arange(34)<32,6),len(qs)//34)
                _,key=np.unique(pts[smooth],axis=0,return_inverse=True)
                key=key.ravel()
                avg=np.zeros((key.max()+1,3))
                np.add.at(avg,key,vertices[smooth,5:])
                vertices[smooth,5:]=(avg/np.linalg.norm(avg,axis=1)[:,None])[key]
            unique,idx=np.unique(vertices.round(5),axis=0,return_inverse=True)
            if mat=='Tuft':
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
    print('vertices',index-1,'triangles',sum(len(q[0])-2 for qs in groups.values() for q in qs)+2*GRASS_COUNT)
    print('length',lengths(np.vstack([center,center[0]]))[-1], 'height range',np.ptp(height))

if __name__=='__main__':
    import sys
    if '--mesh-only' not in sys.argv: textures()
    rng=np.random.default_rng(42)
    roads()
    scenery()
    grass_clumps()
    import os
    default=out.parents[2]/'.codex-review-build'/'tsukuba_ao.exe'
    executable=os.environ.get('TSUKUBA_AO',default if default.is_file() else None)
    if not executable:
        print('No AO baker found. Building without ambient visibility. See Tsukuba README.')
    export(bake_visibility(executable))
