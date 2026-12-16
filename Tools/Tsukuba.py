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
 (617,5),(675,5),(719,6),(784,7),(838,10),(892,6),(943,5),(1093,5),(1170,9),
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
    def h(j):
        lo,hi=(892,914) if j<930 else (945,973)
        return .045*max(0,min(1,(j-lo)/3,(hi-j)/3))
    for k,mat in enumerate(surface):
        heights=[0,0,0,0]
        if k==7: heights=[0,h(i),h(i+1),0]
        if k==8: heights=[h(i),0,0,h(i+1)]
        uv=None
        if mat=='Lane':
            uv=[(i/12,a[k]/14),(i/12,a[k+1]/14),((i+1)/12,b[k+1]/14),((i+1)/12,b[k]/14)]
        strip('#MC',mat,i,i+1,a[k],a[k+1],b[k],b[k+1],heights,2,uv)

def track_details():
    # Localised braking streaks, particularly visible at 17:02.
    for start,end,offset in [(109,184,-.46),(512,580,.47),(1100,1180,-.37),(1620,1716,-.49)]:
        for i in range(start,end):
            l=width[i]*offset
            r=width[i+1]*offset
            u,v=(i-start)/(end-start),(i+1-start)/(end-start)
            strip('Rubber','Braking',i,i+1,l-2.4,l+2.4,r-2.4,r+2.4,
                  (.018,)*4,uv=[(u,0),(u,1),(v,1),(v,0)])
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
            box('Steel',pos(i,r,2.7)+xyz(tangent[i,0]*a,0,tangent[i,1]*a),(.25,5.6,.25),tangent[i])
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
            if side==1:
                rail(i,i+5,r,width[i+5]+gap[i+5],side,'Net',1,3.9,'SafetyMesh',2)
                box('Steel',pos(i,r,2.4),(.11,3.1,.11),tangent[i])
            for j in range(3):
                box('Steel',pos(i,r-side*(j+.5)*.15,4+j*.22),(.1,.28,.19),tangent[i])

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
                curb=any(start<=i<end for start,end in kerbs[side])
                paint='Kerb' if i//2%2 else 'Chalk'
                # Distinct worn apex blocks at T1, hairpins and Dunlop.
                if curb and ((side<0 and 610<=i<662) or
                             (side>0 and (248<=i<290 or 830<=i<858 or 1200<=i<1240))):
                    paint+='Rubber'
                strip('#Edge','Paint',i,i+1,w,w+.16*side,v,v+.16*side)
                def lift(k):
                    return .058*max([0]+[min(1,(k-a)/2,(b-k)/2) for a,b in kerbs[side]])
                h,t=lift(i),lift(j)
                apron=side==1 and (i<180 or i>=1940)
                green=(side==-1 and (i>=1950 or i<10 or 580<=i<606 or 762<=i<800)
                           or side==1 and (1919<=i<1965 or 103<=i<120))
                mat=paint if curb else ('Mint' if green else ('Cement' if apron else 'Grass'))
                strip('#Kerb',mat,i,i+1,w+.16*side,w+1.05*side,v+.16*side,v+1.05*side,(0,h,t,0),2)
                for m in range(4):
                    stone=gap[i]>8 and m>0
                    mat='Cement' if apron else ('Stone' if stone else ('Mint' if side<0 and m==0 and (605<=i<=655 or i>=1965) else 'Grass'))
                    strip('#Runoff',mat,i,i+1,edge(i,m),edge(i,m+1),edge(j,m),edge(j,m+1),
                          (h if not m else 0,0,0,t if not m else 0),5)
            # Paved pit lane behind the divider, open at both ends.
            if side==1 and (i>=1940 or i<180):
                a,b=edge(i,4),edge(j,4)
                for k in range(2):
                    strip('#Pit','Lane',i,i+1,a+4*k,a+4*k+4,b+4*k,b+4*k+4,tile=13)
                strip('PitLine','Yellow',i,i+1,a+2,a+2.13,b+2,b+2.13,(.018,)*4)
                if i>=1985 or i<127:
                    rail(i,i+1,a,b,side,'Wall',-.08,1.1,'#Divider')
                    rail(i,i+1,a+.26,b+.26,-side,'Wall',-.08,1.1,'#Divider')
                    strip('DividerCap','Dark',i,i+1,a,a+.26,b,b+.26,(1.1,)*4)
            pit=8 if side==1 and (i>=1940 or i<180) else 0
            a,b=edge(i,4)+pit,edge(j,4)+pit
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
            rail(i,i+1,a,b,side,wall,-.12,1.04,'#Barrier')
            rail(i,i+1,a,b,side,'Cement',-7,-.1,'Skirt')
            if not pit and (side==-1 or 315<i<770 or 1100<i<1290) and not (side<0 and (135<=i<315 or 1118<=i<1270)):
                rail(i,i+1,a,b,side,'Net',1,3.9,'SafetyMesh',2)
                if i%5==0: box('Steel',pos(i,a,2.4),(.11,3.1,.11),tangent[i])
            if i%5==0 and not pit:
                if side==-1: rail(i,i+5,a,edge((i+5)%L,4),side,'Steel',3.87,3.94,'Cable')
    # Start line, staggered grid and yellow wheel markers.
    strip('Grid','Paint',0,1,-7.5,7.5,-7.5,7.5,(.019,)*4)
    for k in range(13):
        i=-6-7*k
        a=(-1)**k*3.5
        for x in [a-1.25,a+1.25]:
            strip('Grid','Paint',i-2,i,x,x+.12,x,x+.12,(.02,)*4)
        box('Paint',pos(i,a,.02),(.14,.025,2.6),tangent[i])
        box('Yellow',pos(i-1,a,.019),(.11,.024,1.2),tangent[i])
    for i in range(-56,123,4):
        a=width[i]+rightgap[i]
        b=width[i+4]+rightgap[i+4]
        if -14<=i<=3 or 25<=i<=115:
            rail(i,i+4,a+.09,b+.09,1,'Net',1.1,2.45,'PitMesh',2)
            box('Steel',pos(i,a+.09,1.82),(.085,1.51,.085),tangent[i])
    for i0 in (184,589,807,1180,1723):
        for n in (50,100,150,200):
            if n==200 and i0!=1723 or i0 in (589,807) and n>100: continue
            i=i0-n
            side=1 if i0==589 else -1
            a=side*(width[i]+(rightgap if side>0 else left)[i]-.35)
            billboard('M'+str(n),pos(i,a,2.24),tangent[i],1.82,1)
            box('Steel',pos(i,a,1.45),(.08,1.35,.08),tangent[i])
    for i in [12,162,245,335,475,562,642,775,847,956,1082,1220,1350,1550,1740,1850,1950]:
        box('Dark',pos(i,-width[i]-left[i]+.8,5.4),(.25,.25,.25),name='@Camera%04d'%i)

def scenery():
    # Roofed pits with open bays, fascia, service doors and numbering bands.
    for k in range(32):
        i=4+k*4
        for a,y,sz,m in [(20.5,1.55,(3.93,3.4,.24),'Dark'),(19,3.45,(4,.46,6.6),'Wall'),
                         (16,3.8,(4,.52,.13),'Blue'),(17,1.5,(.18,3.45,.21),'Wall'),
                         (17.4,3.2,(3.8,.08,.15),'Steel')]:
            box(m,pos(i,a,y),sz,tangent[i])
        if k%3==0:
            box('Steel',pos(i,16.5,4.48),(.08,1.18,.08))
            box('Steel',pos(i,16.5,5),(12,.08,.08))
    for i in (-7,):
        for y,sz,m in [(1.6,(15,4.2,9),'Cement'),(4,(16,.8,10),'Blue'),
                       (5.5,(15,2.3,9),'Glass'),(6.9,(17,.6,11),'Wall'),(8.2,(12,2.1,8),'Glass'),
                       (9.5,(14,.55,10),'Paint'),(10,(13,.46,9),'Blue')]:
            box(m,pos(i,21,y),sz)
        for x in range(-13,1,2):
            box('Paint',pos(x,16.45,5.52),(.13,2.45,.18))
        box('Steel',pos(i,21,12),(.1,5,.1))
    for i in (-43,-23,15,35,55,75,95,115):
        billboard('Circuit',pos(i,-width[i]-left[i]+.23,.55),-lateral[i],8,.83)
    # Glazed upper storey and canopy over the first pit boxes.
    for i in range(4,44,4):
        for z,y,size,mat in [(19,5.32,(4,2.62,5.7),'Glass'),(19,6.8,(4,.26,6.5),'Wall'),
                             (16.08,5.4,(.14,2.66,.17),'Paint'),(15.85,4.35,(4,.27,.32),'Steel')]:
            box(mat,pos(i,z,y),size,tangent[i])
    for i in [6,20,34]: billboard('Bridgestone',pos(i,15.97,6),lateral[i],11,1.13)
    box('Blue',pos(-7,21,10.45),(14,1.1,10))
    billboard('Circuit',pos(-7,15.94,10.48),(0,1),12,1)
    # Timing gantry and start lights.
    for z in (-9.5,10.25):
        for x in (-.69,.69):
            box('Steel',xyz(x,3.2,z),(.22,6.7,.22))
        for y in range(1,7): box('Steel',xyz(0,y,z),(1.45,.12,.15))
    box('Wall',xyz(0,6.6,0),(1.38,1.28,20.8))
    billboard('Gantry',xyz(-.72,6.6,0),(1,0),20.8,1.28)
    box('Dark',xyz(-.5,5.12,8.15),(.5,1.8,1.27))
    for k in range(-1,2):
        for y in (4.62,5.1,5.58):
            box('Lamp' if y<4.8 else 'Dark',xyz(-.78,y,8.15+k*.38),(.08,.27,.26))
    # Stepped grandstands. Offset from local track edge.
    for i,span,rows in [(-12,38,13),(46,32,10),(645,26,8),(831,27,8),(1820,48,9)]:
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
        box('Wall',base-v*rows*.38+xyz(0,h+3.45,0),(span+1,.32,rows*.92),u)
        box('Blue',base+v*.8+xyz(0,h+3.48,0),(span+1,.45,.2),u)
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
    box('Water',xyz(-83,-.96,34),(46,.32,19))
    box('Cement',xyz(46,-.94,31),(205,.3,31))
    for k in range(96):
        def oval(t,r):
            return xyz(207+(78+r)*cos(t),-.46,180+(69+r)*sin(t))
        a,b=k*pi/48,(k+1)*pi/48
        quad('Lane',[oval(a,0),oval(b,0),oval(b,18),oval(a,18)])
        quad('Wall',[oval(a,18),oval(b,18),oval(b,18)+[0,1,0],oval(a,18)+[0,1,0]])
    # Distant canopy and scattered trees, outside the race surface.
    for _ in range(1450):
        x,z=rng.uniform([-266,-132],[406,418])
        j=np.argmin(np.sum((center-[x,z])**2,axis=1))
        delta=np.array([x,z])-center[j]
        if np.linalg.norm(delta)<width[j]+max(left[j],rightgap[j])+9: continue
        if -202<x<280 and -66<z<260 and (z<123 or x>45): continue
        if z<0 and x>0 and rng.random()<.76: continue
        size=rng.uniform(9,23)
        root=xyz(x,-3.8+size/2,z)
        mat='Tree'+str(rng.integers(2,5))
        t=rng.uniform(0,pi)
        for angle in [t,t+pi/2]:
            billboard(mat,root,(cos(angle),sin(angle)),size*1.05,size,True)
    for x in range(-300,410,40):
        for z in range(-160,420,40):
            quad('Grass',[xyz(x,-3.4,z),xyz(x,-3.4,z+40),xyz(x+40,-3.4,z+40),xyz(x+40,-3.4,z)],
                 [(0,0),(0,5),(5,5),(5,0)])

def export():
    with (out/'Tsukuba.mtl').open('w') as f:
        for mat in sorted({m for _,m in groups}):
            rough=.23 if mat in ('Water','Glass') else (.54 if mat in ('Steel','Armco') else .82)
            f.write(f'newmtl {mat}\nKd 1 1 1\nKs 0.35 0.35 0.35\nMetallic 0\nRoughness {rough}\nd 1\nmap_Kd {mat}.dds\n\n')
    with (out/'Tsukuba.obj').open('w',newline='\n') as f:
        f.write('mtllib Tsukuba.mtl\n')
        index=1
        for (name,mat),qs in groups.items():
            pts,uvs,rev=map(np.asarray,zip(*qs))
            pts-=pos(-36)
            triangles=np.tile([[0,1,2],[0,2,3]],(len(qs),1,1))
            triangles[rev]=triangles[rev,:,::-1]
            ii=np.arange(len(qs))[:,None,None]
            p=pts[ii,triangles].reshape(-1,3,3)
            uv=uvs[ii,triangles].reshape(-1,3,2)
            n=np.cross(p[:,1]-p[:,0],p[:,2]-p[:,0])
            norm=np.linalg.norm(n,axis=1)
            assert np.all(norm>1e-7),(name,mat)
            n/=norm[:,None]
            if name in ('#Road','#Edge','#Pit','#Kerb','#Runoff','#MC'):
                assert n[:,1].min()>.75,(name,mat,n[:,1].min())
            vertices=np.concatenate((p,uv,np.repeat(n[:,None,:],3,axis=1)),axis=2).reshape(-1,8)
            unique,idx=np.unique(vertices.round(5),axis=0,return_inverse=True)
            f.write('o '+name+'_'+mat+'\n')
            np.savetxt(f,unique[:,:3],fmt='v %.5f %.5f %.5f')
            np.savetxt(f,unique[:,3:5],fmt='vt %.5f %.5f')
            np.savetxt(f,unique[:,5:],fmt='vn %.5f %.5f %.5f')
            f.write('usemtl '+mat+'\n')
            for a,b,c in idx.reshape(-1,3)+index:
                f.write(f'f {a}/{a}/{a} {b}/{b}/{b} {c}/{c}/{c}\n')
            index+=len(unique)
    print('vertices',index-1,'triangles',sum(map(len,groups.values()))*2)
    print('length',lengths(np.vstack([center,center[0]]))[-1], 'height range',np.ptp(height))

if __name__=='__main__':
    import sys
    if '--mesh-only' not in sys.argv: textures()
    rng=np.random.default_rng(42)
    roads()
    scenery()
    export()
