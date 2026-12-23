"""Build the complete, local TC2000 material set. No external downloads."""
from pathlib import Path
from math import cos, sin, pi
import os
import shutil
import struct
import subprocess
import tempfile
import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

sources = Path(__file__).resolve().parent
out = sources.parent / 'Asset/Road/Tsukuba'
rng = np.random.default_rng(1101)
generated = set()


# BC1 punch-through alpha has exactly two states, even in the smallest mip.
CUTOUTS = ('Tree2','Tree3','Tree4','TreeSummer','TreeBelt','Net','Tuft','Metalwork')

# Pixel windows, left/top/right/bottom. Both atlases are 1024 square.
# Full-width strips tile only along U. Leave gutters between adjacent strips.
DETAILS = {
    'lattice':  ('Metalwork',0,10,1024,502),
    'rail':     ('Metalwork',0,528,1024,752),
    'braces':   ('Metalwork',0,784,1024,1008),
    'shutter':  ('SitePanel',8,8,504,504),
    'screen':   ('SitePanel',520,8,1016,504),
    'seat':     ('SitePanel',0,526,1024,647),
    'riser':    ('SitePanel',0,655,1024,749),
    'windows':  ('SitePanel',0,780,1024,1012),
}


def dds(name, im):
    # DDSD_PITCH | DDSD_MIPMAPCOUNT, BGRA8, tightly packed levels.
    im = im.convert('RGBA')
    if name in CUTOUTS:
        im.putalpha(im.getchannel('A').point(lambda a: 255 if a >= 128 else 0))
    else:
        im.putalpha(255)
    generated.add(name)
    levels = max(im.size).bit_length()
    header = [124, 0x2100f, im.height, im.width, 4*im.width, 0, levels] + [0]*11
    header += [32, 65, 0, 32, 0xff0000, 0xff00, 0xff, 0xff000000, 0x401008, 0, 0, 0, 0]
    with (out / (name+'.dds')).open('wb') as f:
        f.write(struct.pack('<4s31I', b'DDS ', *header))
        for k in range(levels):
            f.write(im.tobytes('raw', 'BGRA'))
            if k+1 < levels:
                im = im.resize(tuple(max(1, n//2) for n in im.size), Image.Resampling.LANCZOS)
    print(name, flush=True)


def opaque_bc7(path):
    # Mode 6 shares each endpoint's low bit across RGBA. Set both bits
    # for opaque blocks to avoid alpha=254 from RGB endpoint rounding.
    data=bytearray(path.read_bytes())
    blocks=np.frombuffer(data,dtype='u1',offset=148).reshape(-1,16)
    mode6=(blocks[:,0]&127)==64
    blocks[mode6,7] |= 255
    blocks[mode6,6] |= 254
    blocks[mode6,8] |= 1
    # Mode 7 has four endpoints, with alpha and shared bits at 74..97.
    mode7=blocks[:,0]==128
    blocks[mode7,9] |= 252
    blocks[mode7,10:12] |= 255
    blocks[mode7,12] |= 3
    path.write_bytes(data)


def compress_dds(names=None):
    texconv = shutil.which('texconv')
    if not texconv:
        raise RuntimeError('Install Microsoft DirectXTex texconv to write BC7 DDS files.')
    # Older installs may still contain unused DDS files, including the
    # previous solid tree parts. Only compress outputs of this build.
    files = sorted(out/(name+'.dds') for name in (generated if names is None else names))
    with tempfile.TemporaryDirectory(prefix='tsukuba_bc7_', dir=out) as temp:
        for cutout, fmt in ((True,'BC1_UNORM'), (False,'BC7_UNORM'), (None,'BC1_UNORM')):
            group = [p for p in files if (None if p.stem=='Net' else p.stem in CUTOUTS) == cutout]
            if not group:
                continue
            subprocess.run([
                texconv, '-nologo', '-gpu', os.environ.get('TEXCONV_GPU', '1'),
                '-f', fmt, '-m', '0', '-if', 'FANT',
                '--ignore-mips', *(['--keep-coverage','0.5'] if cutout else []), '-dx10',
                '-y', '-o', temp, *map(str, group),
            ], check=True)
        for source in files:
            converted = Path(temp) / source.name
            if not converted.exists():
                raise RuntimeError(f'texconv did not create {converted.name}')
        for source in files:
            if source.stem not in CUTOUTS:
                opaque_bc7(Path(temp) / source.name)
            os.replace(Path(temp) / source.name, source)


def noise(n, w, h=None):
    if h is None:
        h = w
    a = rng.standard_normal((h,w),dtype='f')
    if w==h==n:
        return a
    img = Image.fromarray(np.pad(a,2,mode='wrap'))
    return np.asarray(img.resize((n,n),Image.Resampling.BICUBIC,box=(2,2,w+2,h+2)))


def raster(a):
    return Image.fromarray(np.clip(a,0,255).astype('uint8'))


def tint(rgb, detail):
    return Image.merge('RGB',tuple(raster(detail+c) for c in rgb))


def material_field(index, n, patch):
    # Stochastic tiling: neighbouring patches overlap, including across UV seams.
    sheet = Image.open(sources/'TsukubaSurface.png').convert('RGB')
    x,y = sheet.width//2*(index%2), sheet.height//2*(index//2)
    src = np.array(sheet.crop((x+12,y+12,x+sheet.width//2-12,y+sheet.height//2-12)).convert('L'),dtype='f')
    src = (src-src.mean()) / src.std()
    step = patch*4//5
    overlap = patch-step
    fade = np.sin(np.linspace(0,np.pi/2,overlap,dtype='f'))
    weights = np.ones(patch,'f')
    weights[:overlap],weights[-overlap:] = fade,fade[::-1]
    weights = weights[:,None]*weights
    field = np.zeros((n,n),dtype='f')
    for i in range(0,n,step):
        for j in range(0,n,step):
            y,x = rng.integers(0,src.shape[0]-patch,2)
            sample = np.rot90(src[y:y+patch,x:x+patch],rng.integers(4))
            field[np.ix_((i+np.arange(patch))%n,(j+np.arange(patch))%n)] += sample*weights
    return field


def ground():
    # Cool neutral asphalt. The 158 selected video samples have an RGB
    # median of 130/129/136 in display space. The game lights linear values.
    for name,n in [('Asphalt',4096),('Lane',2048)]:
        a = material_field(0,n,320)*7.2
        a += noise(n,n)*2.1 + noise(n,70)*1.15 + noise(n,9,16)*1.6
        a += noise(n,16,450)*.92
        y = np.linspace(-1,1,n,dtype='f')[:,None]
        if name=='Asphalt':
            a -= np.exp(-((y+.006*noise(n,4,21))/.24)**2)*5.0
            for off in [-.077,.077]:
                a -= np.exp(-((y-off+.004*noise(n,7,24))/.038)**2)*2.1
        else:
            a += 2.0
        im = tint((56,55,60),a)
        d = ImageDraw.Draw(im,'RGBA')
        for _ in range(n//5):
            u,v = rng.integers(n,size=2)
            d.line((u,v,u+rng.integers(12,n//7),v+rng.integers(-3,4)),
                   (17,17,18,int(rng.integers(9,36))),int(rng.integers(1,4)))
        dds(name,im)
        del a,im,d

    terrain()


def terrain():
    global rng
    rng=np.random.default_rng(1537)
    # Short summer turf. Keep the dry/scuffed border in the existing soil
    # mask. The tile must also read well when there are no individual cards.
    n=4096
    grass = material_field(1,n,320)*17 + noise(n,230)*5
    sun = np.clip(.43+noise(n,10)*.2+noise(n,54)*.14,0,1)
    # A faint change of blade direction across adjacent mower passes.
    grass += 3.4*np.tanh(2.5*np.sin(8*pi*np.arange(n,dtype='f')/n))[None,:]
    im = Image.merge('RGB',tuple(raster(grass+c+sun*k) for c,k in
                                  [(43,44),(79,24),(29,16)]))
    dds('Grass',im)
    del grass,sun,im
    stone = material_field(2,2048,320)*37 + noise(2048,11)*6
    dds('Stone',tint((147,117,84),stone))


def curbs():
    global rng
    rng=np.random.default_rng(1002)
    n=2048
    y=np.linspace(1,0,n,dtype='f')[:,None]
    for name,base,load in [('Kerb',(190,37,36),.25),('Chalk',(223,223,213),.24),
                           ('KerbRubber',(155,27,30),.9),('ChalkRubber',(199,196,191),.78),
                           ('Mint',(21,128,95),.30),('Paint',(217,217,211),.12)]:
        grain = material_field(0,n,320)
        chipped = (grain+noise(n,300)*.45 + noise(n,28)*.6 > 2.06)
        fine = noise(n,n)*4+grain*10+noise(n,24)*4
        # Outer part of the red and white blocks stays visible through the scuffs.
        drift = y + .026*noise(n,4,11)
        grooves = np.exp(-((drift-.37)/.36)**2)
        abrasion = np.clip(load*grooves*(.92+.20*noise(n,9,96)+.25*noise(n,4,15)),0,.92)
        abrasion[chipped]=.84
        if name not in ('Paint','Mint'):
            # UV runs from joint to joint, and from white line to outer shoulder.
            # Keep the extra detail independent of the other material seeds.
            x=np.linspace(0,1,n,dtype='f')[None,:]
            joint=np.minimum(x,1-x)
            edge=np.minimum(y,1-y)
            bare=np.clip((grain+.07*fine+2.1*np.exp(-edge*24)
                          +1.8*np.exp(-joint*38)-2.6)*1.7,0,1)
            # Wear follows the tyre path over both colours. Surface pores and
            # fractured paint expose concrete under the darker rubber streaks.
            streaks=np.sin(510*drift+6*np.sin(103*drift))*.045
            abrasion=np.clip(abrasion*.82+load*grooves*streaks,0,.89)
            fine+=grain*3-48*np.exp(-joint*160)+9*np.exp(-((joint-.014)/.008)**2)
            fine-=14*np.exp(-edge*42)+10*np.exp(-((y-.85)/.12)**2)
            dds(name,Image.merge('RGB',tuple(raster(
                (c+(34-c)*abrasion)*(1-bare)+rock*bare+fine)
                for c,rock in zip(base,(132,125,116)))))
            continue
        dds(name,Image.merge('RGB',tuple(raster(c+(39-c)*abrasion+fine) for c in base)))


def tuft():
    # Four independent strips of cut grass with lighter tips and shaded roots.
    local=np.random.default_rng(2951)
    im=Image.new('RGBA',(2048,256),(64,91,35,0))
    d=ImageDraw.Draw(im)
    for row in range(4):
        for i in range(920):
            x=local.uniform(18,494)
            h=(87+26*np.sin(x*.031+row)+22*np.sin(x*.12))*local.uniform(.36,1.65)
            h*=min(1,x/58,(512-x)/58)
            bend=local.uniform(-.22,.27)*h
            x+=512*row
            w=local.uniform(1,4)
            t=local.uniform(0,1)
            tip=np.array([48+74*t,84+60*t,26+37*t])*local.uniform(.81,1.2)
            for j in range(5):
                a,b=j/5,(j+1)/5
                def pt(f,side):
                    return (x+bend*f*f+side*w*(1-f),255-h*f)
                d.polygon([pt(a,-1),pt(a,1),pt(b,1),pt(b,-1)],
                          fill=tuple((tip*(.45+.55*b)).astype(int))+(255,))
    dds('Tuft',im)


def leafy_trees():
    """Build the source cutouts once, also used on the distant treeline."""
    atlas = Image.open(sources/'TsukubaTrees.png').convert('RGBA')
    w = atlas.width//3
    for i in range(3):
        pixels=np.array(atlas.crop((i*w,0,(i+1)*w,atlas.height)))
        rgb=pixels[:,:,:3].astype('f')
        # Tint sunlit leaves without tinting the bark or changing the mask.
        leaf=np.clip((rgb[:,:,1]-rgb[:,:,2]-3)/23,0,1)
        pixels[:,:,:3]=np.clip(rgb+leaf[:,:,None]*[-14,6,4],0,255)
        yield Image.fromarray(pixels)


def foliage():
    tuft()
    for i,tree in enumerate(leafy_trees()):
        # Keep edge pixels clear of wrap sampling and preserve the alpha channel.
        canvas=Image.new('RGBA',(1024,1024))
        canvas.paste(tree.resize((1000,1000),Image.Resampling.LANCZOS),(12,12))
        dds('Tree'+str(i+2),canvas)


def armco():
    # Five metres of weathered silver-white coating. The folds cast their own
    # shadows in game; bake only narrow creases, grime and fastener recesses.
    import math
    local=np.random.default_rng(172012)
    w,h=4096,1024
    def field(nx,ny):
        a=local.standard_normal((ny,nx),dtype='f')
        return np.asarray(Image.fromarray(np.pad(a,2,mode='wrap')).resize(
            (w,h),Image.Resampling.BICUBIC,box=(2,2,nx+2,ny+2)))
    y=np.arange(h,dtype='f')[:,None]/h
    row=((1-y)*50)%16
    joint=np.minimum(row,16-row)
    grime=(y**4)*(18+field(90,4)*5)
    patina=field(72,12)*3.7+field(11,4)*4+field(15,614)*2+field(1015,307)*3
    patina+=local.standard_normal((h,w),dtype='f')*3
    patina-=grime+24*np.exp(-(joint/.66)**2)+10*np.exp(-((row-8)/.96)**2)
    im=tint((158,166,173),patina)
    d=ImageDraw.Draw(im)
    for tier in range(3):
        cy=round(h*(1-(tier*16+8)/50))
        seam=round(w*(.021+.002*tier))
        d.line((seam+2,cy-160,seam+2,cy+160),fill=(106,114,119),width=6)
        d.line((seam-2,cy-160,seam-2,cy+160),fill=(205,211,212),width=3)
        for cx,dy in [(0,0),(w,0),(w//2,0)]+[(x,y) for x in (40,w-40) for y in (-116,-48,48,116)]:
            r=14 if dy else 19
            z=cy+dy
            for j in range(16):
                x=cx+int(local.normal(0,5))
                d.line((x,z+5,x+local.integers(-2,3),z+local.integers(15,62)),
                       fill=(132,133,129),width=1)
            for size,offset,col in [(r+3,3,'#505962'),(r,0,'#bec7cc'),(r-3,0,'#707983')]:
                d.ellipse((cx-size,z-size+offset,cx+size,z+size+offset),fill=col)
            pts=[(cx+int(.69*r*math.cos(a*pi/3)),z+int(.73*r*math.sin(a*pi/3))) for a in range(6)]
            d.polygon(pts,fill='#a3acb3',outline='#525e66',width=2)
            d.line(pts[3:]+[pts[0]],fill='#dde2e4',width=2)
        for _ in range(43):
            px=local.integers(w)
            py=cy+local.choice([-1,1])*local.integers(59,104)
            d.line((px,py,px+local.integers(8,183),py+local.integers(-4,5)),
                   fill=local.choice(['#899298','#b7bec1','#a6adb1']).item(),width=int(local.integers(1,3)))
    dds('Armco',im)


def structures():
    global rng
    rng=np.random.default_rng(1515)
    n=1024
    y,x=np.ogrid[:n,:n]
    y,x=y.astype('f')/n,x.astype('f')/n
    # Rain-splashed concrete, painted pit wall and fabric-wrapped barriers.
    for name,base in [('Cement',(134,128,119)),('Wall',(196,197,194)),('Buffer',(129,75,39))]:
        patina=material_field(3,n,320)
        if name=='Buffer':
            wrinkles = np.sin(90*x+9*np.cos(y*4)+noise(n,21,4))
            a=patina*7 + noise(n,12,4)*9+wrinkles*5+noise(n,n)*5
            a[:,[19,20,492,493,1000,1001]]-=43
            a[:,:8]-=50
            a[:,506:516]-=29
            a[:20]+=20
        else:
            a=patina*(10 if name=='Cement' else 6)+noise(n,n)*3
            a-=np.maximum(0,noise(n,145,3))*8*y
            a-=np.maximum(0,noise(n,20,5))*7*np.exp(-y*6)
            a[:,:6]-=41
            a[:,6:10]+=11
        a-=np.exp((y-1)*8)*46
        im=tint(base,a)
        if name=='Cement':
            draw=ImageDraw.Draw(im,'RGBA')
            for i in (132,896):
                for j in (155,864):
                    draw.ellipse((i-7,j-7,i+7,j+7),fill=(37,33,30,120),outline=(227,215,198,120),width=2)
        dds(name,im)

    # Keep the seeded sequence for subsequent track materials.
    for nx,ny in [(110,7),(n,n),(5,5)]: noise(n,nx,ny)
    armco()
    rib=(x*36)%1
    a=113+noise(n,n)*3+noise(n,78,4)*6+noise(n,12,6)*5-23*y
    a+=np.where(rib<.18,-42,np.where(rib<.32,28,0))
    a[:,:17]-=42
    a[:,17:22]+=21
    a[-65:]-=15
    dds('Acoustic',tint((2,1,0),a))

    # Blue glass, reflected horizon, seals, top fascia and aluminium mullions.
    horizon=.58+noise(n,38,1)*.028
    a=63+noise(n,5)*3+noise(n,n)*1.7+31*y
    a-=np.where(y>horizon,35,0)
    a-=np.exp(-y*9)*39
    for i in range(0,n,256):
        a[:,i:i+256]+=rng.uniform(-6,6)
        a[:,i:i+7]=26
        a[:,i+7:i+12]=152
        a[:,i+12:i+17]=60
    a[:14]=51
    a[-20:]=140
    # Keep the legacy RNG sequence for the following materials.

    wire_mesh()
    # Keep the RNG sequence of the old water pass for later materials.
    noise(n,90,500)
    noise(n,10,93)
    noise(n,10)
    grooves=np.mod(y*10+np.abs(x-.5)*.7,1)
    a=noise(n,n)*3+noise(n,58)*1.7+4*np.cos(x*2*np.pi)
    a-=np.where((x*7)%1<.082,10,0)
    a-=np.where(grooves<.08,9,0)
    dds('Tread',tint((25,25,28),a))
    for mat,col in [('Steel',(117,125,132)),('Blue',(21,61,129)),('Dark',(26,27,31)),('Yellow',(219,127,20))]:
        a=noise(n,n)*2.8+noise(n,7)*2+noise(n,510,2)*1.25-y*5
        if mat=='Steel':
            a+=noise(n,4,310)*3.3
        if mat=='Blue':
            a[:18]+=16
            a[-12:]-=13
        dds(mat,tint(col,a))
    radial=((x-.5)**2+(y-.5)**2)**.5
    lens=80*np.exp(-radial*radial*6)+9*np.cos(radial*270)+noise(n,n)*4
    dds('Lamp',tint((157,10,3),lens))


def wire_mesh():
    # One bay wide, repeating every 1.7 m vertically. Neighbouring half
    # posts meet on the UV seam. A narrow side face shows at grazing angles.
    w,n=2048,1024
    mesh=Image.new('RGBA',(w,n))
    draw=ImageDraw.Draw(mesh)
    for i in range(-n,w+n,64):
        for slope in (-1,1):
            for dx,col,weight in [(-1,'#343b41',5),(0,'#8c9295',3),(1,'#ced2cf',1)]:
                draw.line((i+dx,0,i+dx+slope*n,n),col,weight)
    for y in range(0,n+1,256):
        draw.line((0,y,w,y),'#545c60',13)
        draw.line((0,y-2,w,y-2),'#9ca1a0',6)
    for x in (0,w):
        for i in range(-28,29):
            tone=round(75+63*np.sqrt(1-(i/28)**2)-i*.68)
            draw.line((x+i,0,x+i,n),(tone,tone+7,tone+12))
        for y in range(0,n+1,256):
            draw.rectangle((x-30,y-8,x+30,y+9),'#434b55')
            draw.rectangle((x-30,y-8,x+30,y+4),'#969ea3')
            draw.ellipse((x-5,y-6,x+5,y+4),'#505353')
    dds('Net',mesh)


def restaurant_material():
    # Continuous double stripe above the recessed glazing. Separate strips
    # let the same fascia follow both gable slopes and wrap the end wall.
    im=Image.new('RGB',(512,256),'#f2efe1')
    draw=ImageDraw.Draw(im)
    for y in (5,26):
        draw.rectangle((0,y,511,y+10),'#e35e36')
    draw.rectangle((0,44,511,48),'#aaa89c')
    for y in range(54,256):
        c=round(50+26*np.exp(-((y-151)/36)**2))
        draw.line((0,y,511,y),(c-7,c+1,c))
    for x in (4,92,171,256,341,420,507):
        draw.rectangle((x-4,54,x+5,255),'#262a2b')
        draw.rectangle((x-3,54,x+2,255),'#e2e1d5')
    for y in (134,238):
        draw.rectangle((0,y,511,y+4),'#e8e5d9')
    for side in (-1,1):
        for ink,width in [('#faf6e7',11),('#b02547',6)]:
            draw.line((256+side*10,76,256+side*112,121),ink,width)
    grain=np.random.default_rng(312).normal(0,3,(256,512,1))
    dds('Restaurant',raster(np.asarray(im,dtype='f')+grain))


def structure_details():
    """Track-facing steelwork, roller shutters, windows and seat planks."""
    frame=Image.new('RGBA',(1024,1024))
    draw=ImageDraw.Draw(frame)
    def steel(a,b,t):
        draw.line([a,b],'#474e50',t)
        draw.line([a,b],'#a6adb1',max(2,round(t*.74)))
        draw.line([a,b],'#c9ced1',max(1,round(t*.17)))

    # One truss bay, wrapped around a tapered transmission tower.
    for x in (0,1023):
        steel((x,9),(x,502),48)
        steel((x,10),(1023-x,502),18)
    for y in (10,502):
        steel((0,y),(1023,y),16)
    draw.rectangle((494,245,530,267),'#878e92')
    # Balcony rails and the exposed cross braces below grandstands.
    for x in range(0,1025,128):
        steel((x,529),(x,752),16 if x%512==0 else 10)
    for y in (534,621,735):
        steel((0,y),(1023,y),12)
    for x in (0,512):
        steel((x,786),(x+512,1006),13)
        steel((x,1006),(x+512,786),13)
    for y in (790,1001):
        steel((0,y),(1023,y),14)
    dds('Metalwork',frame)

    local=np.random.default_rng(3962)
    sheet=Image.new('RGB',(1024,1024),'#878b8c')
    draw=ImageDraw.Draw(sheet)
    # Front of a 5 m service bay, with slats and inset handles.
    draw.rectangle((0,0,511,511),'#4d565d')
    for j in range(22):
        y=16+j*22
        c=round(133+local.normal(0,3)-26*(j/21)**4)
        draw.rectangle((15,y,496,y+19),(c,c+4,c+7))
        draw.line((15,y+2,496,y+2),'#bdc2c3',2)
    for x in (92,378):
        draw.rectangle((x,404,x+42,418),'#353d40')
        draw.line((x,404,x+42,404),'#c4c8c8',3)
    # Four metres of vertical acoustic battens and retaining strips.
    for j in range(16):
        x=520+j*31
        c=int(local.integers(56,74))
        draw.rectangle((x,0,x+30,511),(c,c+2,c+1))
        draw.rectangle((x+11,0,x+16,511),'#575a5a')
        draw.rectangle((x+12,0,x+15,511),'#bdc0bd')
    for y in (28,180,332,484):
        draw.rectangle((513,y,1023,y+8),'#b4b8b4')
        draw.line((513,y+9,1023,y+9),'#333636',3)
    # Enamelled bench slats, light fascia and the dark reveal below the seat.
    draw.rectangle((0,512,1023,760),'#bec1bd')
    for y in (540,563,586,609):
        draw.rectangle((0,y,1023,y+21),'#234a93')
        draw.line((0,y+1,1023,y+1),'#5d80b3',3)
        draw.line((0,y+20,1023,y+20),'#122e5c',3)
        for x in range(54,1024,256):
            draw.ellipse((x,y+8,x+5,y+13),'#b2b6ab')
    draw.rectangle((0,648,1023,680),'#234782')
    draw.rectangle((0,681,1023,699),'#585e62')
    draw.line((0,748,1023,748),'#80878b',12)
    # Window ribbon, including seals, mullions, sill and a soft sky reflection.
    for x in range(0,1024,256):
        tint=int(local.integers(-9,10))
        for y in range(770,1024):
            c=round(40+min(38,(y-770)*.43)-31*(y>909)+tint)
            draw.line((x,y,x+255,y),(c-10,c+3,c+14))
        draw.rectangle((x+4,766,x+251,791),'#313940')
        draw.line((x+3,769,x+3,1023),'#d6d7d1',15)
        draw.line((x+14,779,x+14,1011),'#262929',7)
    draw.rectangle((0,995,1023,1023),'#d8d8cf')
    draw.line((0,992,1023,992),'#272b2f',5)
    grain=local.normal(0,4,(1024,1024))+local.normal(0,2,(1,1024))
    dds('SitePanel',raster(np.asarray(sheet,dtype='f')+grain[:,:,None]))


def print_text(im, label, ink, rect, font='arialbd.ttf', slant=0, tracking=0):
    face=ImageFont.truetype(font,350)
    mask=Image.new('L',(int(face.getlength(label))+len(label)*(tracking+10)+100,550))
    draw=ImageDraw.Draw(mask)
    x=30
    for ch in label:
        draw.text((x,410),ch,font=face,fill=255,anchor='ls')
        x+=face.getlength(ch)+tracking
    mask=mask.crop(mask.getbbox())
    if slant:
        mask=mask.transform((mask.width+int(slant*mask.height)+2,mask.height),
                            Image.Transform.AFFINE,(1,slant,-slant*mask.height,0,1,0),
                            Image.Resampling.BICUBIC)
    l,t,r,b=rect
    im.paste(ink,rect,mask.resize((r-l,b-t),Image.Resampling.LANCZOS))


def house_material():
    # Three elevations, the roadside board and a tiled roof in one atlas.
    im=Image.new('RGB',(512,512),'#e5e3d9')
    draw=ImageDraw.Draw(im)
    def window(x,y,w,h,panes):
        draw.rectangle((x-2,y-2,x+w+2,y+h+2),'#c3beb3')
        draw.rectangle((x,y,x+w,y+h),'#29272a')
        for k in range(panes):
            a=x+2+k*w//panes
            b=x+(k+1)*w//panes-2
            for j in range(3,h-1):
                v=45+int(j/h*40)+(k%2)*8
                draw.line((a,y+j,b,y+j),(v,v+1,v+4))
        draw.rectangle((x-3,y-5,x+w+3,y-3),'#f4f1e8')
    for x in (37,155,276,393):
        window(x,34,82,62,3)
    for x,w,h in [(25,29,57),(70,29,57),(134,54,58),(218,20,27),
                  (260,27,27),(313,29,27),(382,62,57)]:
        window(x,153,w,h,1 if w<40 else 2)
    for x,w in ((32,22),(115,92),(257,21),(322,93),(455,25)):
        window(x,269,w,77,1 if w<40 else 3)
    draw.rectangle((0,360,511,511),'#263f74')
    for y in range(360,512,10):
        for x in range(256,512,8):
            draw.rectangle((x,y,x+7,y+9),'#303139')
            draw.line((x+1,y,x+1,y+8),'#505156',2)
            draw.line((x,y+9,x+7,y+9),'#202128')
    print_text(im,'REVOLUTION',(234,192,82),(17,389,237,435))
    print_text(im,'RACING CAR MAINTENANCE',(235,235,224),(26,452,228,476))
    grain=np.random.default_rng(159).normal(0,3,(512,512,1))
    dds('TrackHouse',raster(np.asarray(im,dtype='f')+grain))


def panel(name,im):
    # Printed vinyl, fastener heads and overlap at sheet joins.
    w,h=im.size
    a=np.asarray(im,dtype='f')
    r=rng.standard_normal((h,w),dtype='f')*2
    r+=np.linspace(4,-7,h,dtype='f')[:,None]
    a+=r[:,:,None]
    a[-6:]*=.79
    a[:,0:4]*=.74
    im=raster(a)
    d=ImageDraw.Draw(im)
    for x in range(19,w,512):
        for y in [17,h-16]:
            d.ellipse((x-4,y-4,x+4,y+4),'#888787',outline='#b2b6b7')
    dds(name,im)


def sponge_covers():
    # Coated fabric stretched between stitched hems, with dirt at ground level.
    random=np.random.default_rng(912)
    y,x=np.mgrid[0:512,0:1536].astype('f')/np.array([511,1535],dtype='f')[:,None,None]
    light=random.normal(0,3,x.shape)
    for _ in range(45):
        u=random.uniform(0,1)
        v=y if random.random()<.5 else 1-y
        r=(x-u+random.uniform(-.14,.14)*v)/random.uniform(.003,.015)
        light+=45*r*np.exp(-r*r-5*v)
    light+=8*np.cos(31*x+2*np.sin(6*y))-49*y**9
    # Roll-off at the padded corners. A narrow glint at the upper fold
    # and darker shoulders carry the profile between the five mesh edges.
    side=np.minimum(x,1-x)
    light+=14*np.exp(-((y-.11)/.032)**2)-18*np.exp(-((y-.98)/.11)**2)
    light-=34*np.exp(-side*41)
    light+=5*np.cos(2*pi*(y-.41))
    edge=np.minimum(np.minimum(x,1-x)*3,np.minimum(y,1-y))
    light-=44*np.exp(-edge*65)
    light-=28*np.exp(-((edge-.041)/.004)**2)
    light+=17*np.exp(-((edge-.048)/.005)**2)
    def grain(w,h):
        field=Image.fromarray(random.standard_normal((h,w),dtype='f'))
        return np.asarray(field.resize((1536,512),Image.Resampling.BICUBIC))

    # Faded ink on the draped covers at T1. Warp the print with the sagging
    # middle of the canvas before applying mud and rubber streaks.
    stamp=Image.new('L',(1536,512))
    print_text(stamp,'TSUKUBA',255,(419,163,1124,269),'ariblk.ttf',.23)
    print_text(stamp,'CIRCUIT',255,(523,287,1025,348),'arialbd.ttf',.17,32)
    draw=ImageDraw.Draw(stamp)
    for j in range(3):
        y0=122+41*j
        for a,d in [(98,1),(1438,-1)]:
            draw.polygon([(a+38*d*j,y0),(a+281*d,y0+68),(a+274*d,y0+95)],255)
    sy=np.clip(((y-.083*np.sin(pi*x)**2+.023*np.sin(26*x))*511).astype('i'),0,511)
    ink=np.asarray(stamp)[sy,np.arange(1536)]/255.
    canvas=[(239,239,231),(201,177,139),(224,217,191),(231,225,209)]
    for name,base in [('SpongeGold',(159,87,49)),('SpongeIvory',(222,216,194))]:
        atlas=Image.new('RGB',(2048,2048))
        for row in range(4):
            # Dried mud, vertical rain streaks and fine grit thrown up by tyres.
            grit=grain(768,256)
            patch=grain(19,8)*.12+grain(98,32)*.08+grit*.07
            mud=np.clip(.12+.66*y**3+patch+.065*grain(310,5),0,.9)
            mud+=.48*(grit>2.55-1.28*y**3)
            cloth=light[:,:,None]+np.array(canvas[row] if name=='SpongeIvory' else base)
            if name=='SpongeIvory':
                fold=y-.16-.33*np.maximum(0,np.sin(pi*x))**.75
                cloth+=(11*np.sin(75*fold)*np.exp(-6*fold**2))[:,:,None]
                if row==3:
                    cloth-=(ink*np.clip(.79+grit*.083,0,1))[:,:,None]*[160,142,93]
            cloth+=(np.array([69,51,34])-cloth)*np.minimum(mud,.96)[:,:,None]
            # Offset, broken rubber scuffs rather than a continuous stripe.
            for _ in range((1,3,0,2)[row]):
                dx=x-random.uniform(.12,.88)
                dy=y-random.uniform(.35,.78)+dx*random.uniform(-.55,.55)
                dy+=.012*grain(17,4)
                r=(dx/random.uniform(.09,.32))**2+(dy/random.uniform(.03,.11))**2
                wear=np.clip(.68+.24*grain(24,130)+.18*grit,0,.96)*np.exp(-r)
                cloth+=(np.array([32,30,28])-cloth)*wear[:,:,None]
            atlas.paste(raster(cloth).resize((2048,512),Image.Resampling.LANCZOS),(0,row*512))
        dds(name,atlas)
    return {'SpongeGold','SpongeIvory'}


def wall_signs():
    global rng
    rng=np.random.default_rng(2045)
    paper='#eeeee8'
    blue='#133c86'
    im=Image.new('RGB',(2048,512),paper)
    print_text(im,'SEV','#172748',(96,116,1072,398),'arialbd.ttf',.24,8)
    draw=ImageDraw.Draw(im)
    for j,col in enumerate(('#192f73','#144996','#147ac4')):
        x=1120+j*260
        draw.polygon([(x,386),(x+110,126),(x+348,126),(x+238,386)],col)
    panel('Sev',im)
    im=Image.new('RGB',(2048,512),paper)
    draw=ImageDraw.Draw(im)
    for x in (85,1490):
        for j in range(3):
            y=123+45*j
            draw.polygon([(x+50*j,y),(x+464,y+74),(x+448,y+103)],blue)
    print_text(im,'TSUKUBA',blue,(560,132,1480,292),'ariblk.ttf',.25)
    print_text(im,'CIRCUIT',blue,(790,316,1320,385),'arialbd.ttf',.18,40)
    panel('Wing',im)
    im=Image.new('RGB',(2048,512),'#2166ab')
    print_text(im,'ASIA',paper,(230,74,1818,438),'ariblk.ttf',.12,18)
    panel('PitBlue',im)
    return {'Sev','Wing','PitBlue'}


def circuit_mark(im,rect,ink):
    # Narrow outlined TC monogram with two lines of lettering to its right.
    x,y,w,h=rect
    def point(u,v):
        return round(x+u*w),round(y+v*h)
    draw=ImageDraw.Draw(im)
    for line in [[(.01,.03),(.34,.03)],[(.01,.18),(.11,.18),(.06,.94),
            (.135,.94),(.184,.18),(.26,.18)],[(.46,.04),(.46,.19),(.386,.19),
            (.316,.26),(.271,.41),(.265,.61),(.299,.74),(.35,.81),(.419,.81),
            (.409,.96),(.321,.96),(.248,.89),(.198,.76),(.18,.57),(.2,.38),
            (.25,.21),(.337,.08),(.406,.04),(.46,.04)]]:
        draw.line([point(u,v) for u,v in line],ink,max(2,round(h*.047)),joint='curve')
    for label,v,r in [('TSUKUBA',.36,.99),('CIRCUIT',.7,.86)]:
        print_text(im,label,ink,(*point(.46,v),*point(r,v+.245)),'arialbd.ttf',.17)


def pit_signs():
    # Four prints share one atlas. Keep the gutters the colour of the print.
    white='#f9f8f1'
    im=Image.new('RGB',(2048,1024),'#123d8e')
    circuit_mark(im,(189,44,1670,266),white)
    draw=ImageDraw.Draw(im)
    draw.rectangle((0,370,2047,1023),'#17191f')
    draw.rectangle((0,603,2047,643),'#bf1823')
    print_text(im,'BATTLAX',white,(337,414,1711,571),'ariblk.ttf',.28)
    draw.rectangle((0,658,1023,1023),'#b40d1a')
    print_text(im,'Coca-Cola',white,(122,725,902,938),'georgiaz.ttf',.13)
    print_text(im,'MAZDA SPIRIT RACING',white,(1060,789,2012,893),'arialbd.ttf',0,24)
    dds('PitSigns',im)


def landmark_signs():
    global rng
    rng=np.random.default_rng(873)
    white='#f5f4ee'
    im=Image.new('RGB',(4096,256),'#123d8e')
    draw=ImageDraw.Draw(im)
    for x in (0,3072):
        circuit_mark(im,(187+x,31,650,191),white)
    for x in (1024,2368):
        draw.rectangle((x,0,x+703,255),'#e46a1d')
        draw.line([(x+218,0),(x+94,133),(x+128,224),(x+405,224),
                   (x+437,187),(x+351,151),(x+244,188),(x+174,129),(x+275,17)],
                  white,20,joint='curve')
        print_text(im,'course','#341f19',(x+244,69,x+429,121),'arialbd.ttf',.19)
        print_text(im,'2000','#251c15',(x+448,39,x+656,122),'arialbd.ttf',.18)
    draw.rectangle((1728,0,2367,255),white)
    for j in range(4):
        for k in range(j%2,6,2):
            draw.rectangle((1728+k*64,j*64,1791+k*64,j*64+63),'#17181d')
    circuit_mark(im,(2122,68,236,117),'#164287')
    panel('GateFace',im)

    # Unrolled sidewall. The mesh bends both the lettering and shoulder ribs.
    y=np.arange(512)[:,None]/511
    grain=rng.normal(0,3,(512,8192))+7*np.sin(4*y)-16*np.cos(2*pi*y)
    im=raster(grain[:,:,None]+np.array([46,51,56]))
    draw=ImageDraw.Draw(im)
    for h,ink,w in [(4,'#62676d',6),(82,'#535a60',4),(425,'#565c61',4),(500,'#42484d',8)]:
        draw.line((0,h,8191,h),ink,w)
    for x in range(0,8192,256):
        draw.polygon([(x,70),(x+175,36),(x+202,6),(x+227,6),(x+198,60),(x,82)],'#484d51')
    for x,w,b,t in [(2656,3280,96,407),(406,770,207,305),(7090,770,207,305)]:
        print_text(im,'DUNLOP','#30383d',(x-4,b-4,x+w+4,t+4),'georgiab.ttf',.23,14)
        print_text(im,'DUNLOP',white,(x,b,x+w,t),'georgiab.ttf',.23,14)
        r=t-b
        draw.polygon([(x-r-72,b),(x-45,b+r//2),(x-r-72,t),(x-r//2-72,b+r//2)],white)
    panel('TireFace',im)
    return {'GateFace','TireFace'}


def distance_boards():
    # The two-digit plate is narrower. Keep a common physical stroke width,
    # baseline and condensed numerals, with a half-height M on the right.
    for dist in (50,100,150,200):
        im=Image.new('RGB',(2048,512),'#286039')
        scale=2048/(730 if dist==50 else 950)
        for j,ch in enumerate(str(dist)):
            x=65+220*j
            l,r=(x+35,x+131) if ch=='1' else (x,x+161)
            print_text(im,ch,'#faf9e8',(round(l*scale),56,round(r*scale),448),'bahnschrift.ttf')
        print_text(im,'M','#faf9e8',(round(2048-183*scale),230,round(2048-65*scale),440))
        panel('M'+str(dist),im)


def signage():
    global rng
    rng=np.random.default_rng(1630)
    distance_boards()
    white='#f0eee5'
    red='#c72232'
    for name,base in [('Advan','#1c1b1e'),('Yokohama','#1e1e22'),('Potenza','#17181c'),
                       ('Bridgestone','#e6e5df'),('Circuit','#d9dfe0'),('Bridge','#242429'),
                       ('Dunlop','#efb71d'),('Slogan','#e7b224')]:
        im=Image.new('RGB',(2048,512),base)
        d=ImageDraw.Draw(im)
        if name=='Advan':
            d.polygon([(1128,430),(1354,48),(1946,48),(1720,430)],fill=red)
            print_text(im,'ADVAN',white,(103,156,1948,397),'ariblk.ttf',.28)
        elif name=='Yokohama':
            for x in (33,91,149):
                d.polygon([(x,92),(x+39,92),(x+183,245),(x+21,420),
                           (x-18,420),(x+142,245)],fill=red)
                d.polygon([(x+180,186),(x+267,92),(x+305,92),(x+200,206)],fill=red)
            print_text(im,'YOKOHAMA',white,(476,149,2002,362),'arialbd.ttf')
        elif name=='Bridgestone':
            print_text(im,'BRIDGESTONE','#202226',(70,135,1978,373),'ariblk.ttf',.23)
            d.polygon([(71,236),(93,126),(205,126)],fill=red)
        elif name=='Circuit':
            print_text(im,'TC','#125198',(85,94,492,400),'ariblk.ttf',.3)
            print_text(im,'TSUKUBA CIRCUIT','#174a8c',(518,156,1954,348),'arialbd.ttf',.19)
        elif name=='Potenza':
            print_text(im,'POTENZA',white,(131,123,1915,366),'ariblk.ttf',.29,12)
        elif name=='Slogan':
            print_text(im,'TAKING YOU BEYOND','#2b2521',(98,120,1950,365),'arialbd.ttf',.08,26)
        elif name=='Bridge':
            print_text(im,'DUNLOP',white,(53,71,1994,431),'ariblk.ttf',.15,38)
        else:
            d.polygon([(35,62),(326,256),(35,450),(88,256)],fill=red)
            d.ellipse((124,155,326,357),fill=white,outline='#1c1d21',width=9)
            print_text(im,'D','#16161b',(173,201,296,313),'ariblk.ttf',.14)
            print_text(im,'DUNLOP','#17181a',(369,117,1988,387),'ariblk.ttf',.17,16)
        panel(name,im)
    im=Image.new('RGB',(4096,256),'#164a9d')
    d=ImageDraw.Draw(im)
    # Blue end panels, warm orange centre and a six-row chequered field.
    for x in (0,3256):
        print_text(im,'TC',white,(80+x,49,315+x,204),'ariblk.ttf',.32)
        print_text(im,'TSUKUBA',white,(311+x,89,776+x,155),'arialbd.ttf',.21)
        d.polygon([(287+x,176),(725+x,176),(309+x,203)],fill=white)
    for x in (840,2304):
        d.rectangle((x,0,x+951,255),fill='#ed9e23')
        d.polygon([(x+30,231),(x+174,18),(x+389,18),(x+232,231)],fill='#f6c956')
        print_text(im,'TC 2000','#fdf4d2',(90+x,61,851+x,193),'ariblk.ttf',.22)
    for i in range(12):
        for j in range(6):
            x,y=1792+i*512//12,j*256//6
            d.rectangle((x,y,x+43,y+43),fill=white if (i+j)%2 else '#272b34')
    panel('Gantry',im)


def surface_detail():
    # Periodic 2.048 m aggregate tile, independent of the colour-map RNG.
    n = 2048
    local = np.random.default_rng(2000)
    def band(w):
        src = local.standard_normal((w,w),dtype='f')
        return np.asarray(Image.fromarray(np.pad(src,2,mode='wrap')).resize(
            (n,n), Image.Resampling.BICUBIC, box=(2,2,w+2,w+2)))
    grain = band(420) + .42*band(930)
    height = np.tanh(grain) + .35*band(180) + .1*band(1600)
    dx,dz = [np.roll(height,1,i)-np.roll(height,-1,i) for i in (1,0)]
    detail = np.stack((128+62*dx,128+62*dz,128+35*grain+28*band(42)),axis=2)
    dds('TC_Detail', Image.fromarray(detail.clip(0,255).astype('uint8')))


def pit_fittings():
    # Eight different insulated garage doors. Each cell has an inset sampling
    # margin to keep the optically dark joints away from adjacent mip tiles.
    local=np.random.default_rng(455)
    atlas=Image.new('RGB',(4096,2048),'#24282c')
    for k in range(8):
        x,y=k%4*1024,k//4*1024
        tile=Image.new('RGB',(1024,1024),'#24292d')
        d=ImageDraw.Draw(tile)
        c=int(local.integers(100,151))
        for j in range(24):
            v=32+j*40
            tone=c+int(local.integers(-4,5))-int(21*(j/24)**4)
            d.rectangle((44,v,980,v+36),fill=(tone,tone+3,tone+6))
            d.line((44,v+2,980,v+2),fill=(tone+29,)*3,width=4)
            d.line((44,v+34,980,v+34),fill=(tone-22,)*3,width=4)
        if k%3:
            for a in (92,397,702):
                d.rounded_rectangle((a,380,a+231,493),radius=14,fill='#272d34',outline='#abb1b2',width=6)
                d.rounded_rectangle((a+9,391,a+222,484),radius=9,fill='#364550')
                d.polygon([(a+10,460),(a+75,392),(a+166,392),(a+93,481),(a+10,481)],fill='#4d5960')
        for a in (35,955):
            d.rectangle((a,24,a+34,998),fill='#666969')
            d.line((a+3,26,a+3,996),fill='#c9cdcd',width=6)
            for v in range(79,990,156):
                d.ellipse((a+10,v,a+23,v+13),fill='#2d3336',outline='#c7c8c2',width=2)
        d.rectangle((74,969,949,996),fill='#303536')
        if k%2:
            d.rectangle((764,540,906,651),fill='#ddd4af')
            d.polygon([(834,548),(795,610),(877,610)],fill='#28282b')
            d.line((779,630,891,630),fill='#504845',width=7)
        arr=np.asarray(tile,dtype='f')
        patina=local.normal(0,4,(1024,1024)).astype('f')
        patina+=local.normal(0,3,(1,1024)).astype('f')
        arr=raster(arr+patina[:,:,None])
        atlas.paste(arr,(x,y))
    dds('Garage',atlas)
    numbers=Image.new('RGB',(2048,1024),'#183862')
    d=ImageDraw.Draw(numbers)
    for k in range(32):
        x,y=(k%8)*256,(k//8)*256
        d.rectangle((x+49,y+36,x+207,y+218),outline='#d4d8dc',width=7)
        print_text(numbers,f'{k+1:02d}','#f3f3ee',(x+61,y+64,x+195,y+190))
    dds('Bay',numbers)
    # Dirt on glass and narrow frame seals. Reflections are added at runtime.
    n=2048
    y,x=np.ogrid[:n,:n]
    def mottling(w,h):
        a=local.standard_normal((h,w),dtype='f')
        return np.asarray(Image.fromarray(a).resize((n,n),Image.Resampling.BICUBIC))
    value=72+8*mottling(18,4)+4*mottling(380,5)+2*mottling(n,n)
    value+=15*y/n-16*np.exp(-y/110)
    for j in range(4):
        a=j*512
        value[:,a:a+512]+=local.uniform(-11,10)
        value[:,a:a+11]=29
        value[:,a+11:a+21]=163
        value[:,a+21:a+29]=52
    value[:18]=35
    value[-22:]=133
    dds('Glass',tint((-19,1,17),value))


def corner_signs():
    # Separate artwork so the original surface noise stays reproducible.
    global rng
    rng=np.random.default_rng(1215)
    white,blue='#ecece5','#203b6a'
    im=Image.new('RGB',(2048,512),white)
    draw=ImageDraw.Draw(im)
    draw.polygon([(822,205),(962,40),(1080,40),(942,205)],blue)
    draw.polygon([(1055,109),(1114,40),(1240,205),(1128,205)],blue)
    print_text(im,'MATSUNAGA',blue,(487,246,1561,365),'arialbd.ttf',.18)
    print_text(im,'松永建設',blue,(790,397,1258,470),'meiryob.ttc',0,45)
    panel('Matsunaga',im)
    im=Image.new('RGB',(2048,512),'#16171c')
    ImageDraw.Draw(im).rectangle((492,0,1556,511),white)
    print_text(im,'GT','#202431',(685,43,1363,364),'ariblk.ttf',.28)
    print_text(im,'GRAN TURISMO','#202431',(612,398,1436,466),'arialbd.ttf')
    panel('GTBoard',im)
    im=Image.new('RGB',(2048,512),'#242959')
    ImageDraw.Draw(im).rectangle((0,412,2047,454),'#c32956')
    print_text(im,"WAKO'S",white,(84,65,1964,368),'ariblk.ttf',.25)
    panel('Wakos',im)
    im=Image.new('RGB',(512,512),white)
    ImageDraw.Draw(im).ellipse((12,12,500,500),outline='#c32732',width=46)
    print_text(im,'40','#22232a',(91,138,419,374),'arialbd.ttf')
    dds('PitLimit',im)
    return {'Matsunaga','GTBoard','Wakos','PitLimit'}


def track_boards():
    # R35 3:30. Approximate the Auto Race panel with a two-colour print.
    im=Image.new('RGB',(1024,512),'#ece9d8')
    draw=ImageDraw.Draw(im)
    draw.rectangle((0,183,1023,445),'#485859')
    for y in (201,219,239,376,422):
        draw.line((0,y,1023,y-46),'#adbab5',7)
    for x,y,w,c in [(546,51,166,'#99322b'),(779,105,106,'#344f75')]:
        draw.polygon([(x,y),(x+w,y),(x+w-126,420),(x-198,420)],c)
        draw.polygon([(x+w+8,y+23),(x+w+34,y+23),(x+w-81,420),(x+w-110,420)],c)
    draw.line((0,443,1023,443),'#222b30',6)
    print_text(im,'AUTO RACE','#353f45',(43,61,394,98),'arialbd.ttf',.12,24)
    print_text(im,'Auto Race','#f4f0e4',(31,218,988,413),'times.ttf',.06)
    # The three low panels in the infield (2:57) share this texture.
    # Keep a gutter between the two prints to avoid mip bleed.
    atlas=Image.new('RGB',(1024,512),'#ece9d8')
    atlas.paste(im.resize((1024,384),Image.Resampling.LANCZOS),(0,0))
    draw=ImageDraw.Draw(atlas)
    draw.rectangle((4,408,335,493),'#365985')
    draw.polygon([(4,408),(194,408),(90,493),(4,493)],'#68b6d3')
    draw.ellipse((133,420,195,483),'#dacf73')
    draw.rectangle((348,408,678,493),'#ba302e')
    print_text(atlas,'NGK','#fcf8f2',(383,420,643,481),'ariblk.ttf',.07)
    print_text(atlas,'NIPPO','#202329',(727,420,982,481),'timesbd.ttf')
    dds('TrackBoards',atlas)


def summer_trees():
    # Each quadrant contains a *whole* cutout. The central root is common
    # to both crossed cards, and has enough padding to survive the mip chain.
    local = np.random.default_rng(3214)
    atlas = Image.new('RGBA',(2048,2048))
    pen = ImageDraw.Draw(atlas)
    for tile in range(4):
        lines = []
        def grow(x,y,angle,length,width,depth):
            for _ in range(3):
                theta = angle+local.normal(0,.13)
                u = x+sin(theta)*length/3
                v = y-max(.12,cos(theta))*length/3
                lines.append((x,y,u,v,width,depth))
                x,y,width = u,v,width*.93
            if depth:
                turn = local.choice([-1,1])
                for bias in (.11,-.54):
                    a = angle*.87+turn*bias+local.normal(0,.19)
                    grow(x,y,a,length*local.uniform(.61,.83),width*.8,depth-1)
                if local.random()<.34:
                    grow(x,y,angle-turn*.94,length*.57,width*.58,depth-1)

        # A flared foot, slight lean, then forks at different levels.
        trunk = [(0,0),(0,-27),(local.uniform(-6,6),-105),
                 (local.uniform(-11,11),-184),(local.uniform(-18,18),-247)]
        for ((x,y),(u,v)),w in zip(zip(trunk,trunk[1:]),(34,26,22,18)):
            lines.append((x,y,u,v,w,9))
        for k,angle in enumerate(np.linspace(-1.12,1.12,9+tile)):
            x,y = trunk[2+(k+tile)%3]
            grow(x,y,angle,local.uniform(126,177),local.uniform(9,16),7)
        for sign in (-1,1):
            grow(0,-27,sign*.56,local.uniform(62,103),6,5)
        a = np.array(lines)
        sx = 416/abs(a[:,2]).max()
        sy = 895/abs(a[:,3]).max()
        cx = 512+(tile%2)*1024
        cy = 1008+(tile//2)*1024
        for x,y,u,v,w,d in lines:
            if d<2: continue
            tone = int(local.uniform(39,58)+1.7*(9-d))
            pen.line((cx+sx*x,cy+sy*y,cx+sx*u,cy+sy*v),
                     (tone+5,tone,tone-5,255),max(1,round(w*sx)))

        # Bake clusters of leaves at the branch tips. A shared, irregular
        # edge and varying light on each cluster survive the cutout mip chain.
        crown=np.full((1024,1024),-2.,'f')
        light=np.zeros_like(crown)
        for x,y in a[a[:,5]==1,2:4][::3]:
            x,y=round(512+sx*x),round(1008+sy*y)
            r=int(local.uniform(33,77))
            h=int(r*local.uniform(.65,1.1))
            yy,xx=np.ogrid[-h:h+1,-r:r+1]
            xx,yy=xx/r,yy/h
            patch=np.s_[y-h:y+h+1,x-r:x+r+1]
            profile=1.05-1.6*(xx*xx+yy*yy)
            bright=local.uniform(-14,10)+13*profile-11*yy-4*xx
            light[patch]=np.where(profile>crown[patch],bright,light[patch])
            np.maximum(crown[patch],profile,out=crown[patch])
        def field(n):
            small=local.standard_normal((n,n),dtype='f')
            return np.asarray(Image.fromarray(small).resize((1024,1024),Image.Resampling.BICUBIC))
        bunch=field(61)
        leaves=field(253)
        flecks=field(838)
        mask=crown+.29*bunch+.24*leaves+.09*flecks>.03
        sun=light+11*bunch+13*leaves+9*flecks+np.linspace(11,-24,1024)[:,None]
        colour=[(50,83,34),(61,96,37),(46,77,39),(58,91,43)][tile]
        canopy=raster(colour+sun[:,:,None]*[1.,1.,.57])
        canopy.putalpha(Image.fromarray(mask.astype('uint8')*255))
        atlas.alpha_composite(canopy,(cx-512,cy-1008))
    dds('TreeSummer',atlas)
    tree_belts(atlas)


def tree_belts(summer):
    """Four horizontally repeating woodland edges, using the close trees."""
    local = np.random.default_rng(841)
    evergreens = list(leafy_trees())
    broadleaf = [summer.crop((x,y,x+1024,y+1024)) for y in (0,1024) for x in (0,1024)]
    atlas = Image.new('RGBA',(2048,1024))
    # Keep clear space above and below the UV window for the lower mips.
    # From top to bottom: mixed trees, evergreens, broadleaf wood, low scrub.
    for row, deciduous in enumerate((.38,.12,.82,.24)):
        strip = Image.new('RGBA',(atlas.width,256))
        def plant(x, height, deciduous, tone):
            variants = broadleaf if deciduous else evergreens
            source = variants[local.integers(len(variants))]
            width = round(height*local.uniform(.61,1.04))
            tree = source.resize((width,height),Image.Resampling.LANCZOS)
            if local.random()<.5:
                tree = tree.transpose(Image.Transpose.FLIP_LEFT_RIGHT)
            # Desaturate distant leaves and give each crown a different tint.
            rgba = np.array(tree)
            rgb = rgba[:,:,:3].astype('f')
            tint = local.uniform(.90,1.07,3)
            rgb = (.67*rgb+.33*rgb.mean(axis=2,keepdims=True))*tone*tint
            rgba[:,:,:3] = np.clip(rgb+[5,6,7],0,255)
            tree = Image.fromarray(rgba)
            left = round(x-width/2)
            for u in (left-strip.width,left,left+strip.width):
                if -width<u<strip.width:
                    strip.alpha_composite(tree,(u,239-height))

        # Vary the spacing and height in clumps. The second rank is visible
        # in the gaps between crowns. Short plants hide the bases of the trunks.
        for count,scale,ratio,tone in [(31,.74,.06,.72),(26,1.,deciduous,.89),
                                       (48,.50,deciduous*.6,.72),(83,.30,0.,.65)]:
            knots = local.uniform(.68,1.03,10)
            for i in range(count):
                t = (i+local.uniform(.08,.92))/count
                h = np.interp(t*len(knots),np.arange(len(knots)),knots,period=len(knots))
                plant(t*strip.width,round(201*scale*h*local.uniform(.79,1.02)),
                      local.random()<ratio, tone*local.uniform(.83,1.12))
        # Continue below grade, including where a card spans a small hollow.
        ImageDraw.Draw(strip).rectangle((0,224,strip.width-1,239),fill=(32,35,27,255))
        atlas.paste(strip,(0,256*row))
    dds('TreeBelt',atlas)


def site_materials():
    # Keep roof changes independent of the road textures.
    local=np.random.default_rng(711)
    def field(w,h):
        grid=local.standard_normal((h,w),dtype='f')
        return np.asarray(Image.fromarray(np.pad(grid,2,mode='wrap')).resize(
            (1024,1024),Image.Resampling.BICUBIC,box=(2,2,w+2,h+2)))
    u=np.arange(1024,dtype='f')/1024
    # Four strips of standing seam sheet metal, with a dark fold and a lip.
    seam=(u*32)%1
    detail=field(1024,1024)*2+field(64,4)*4+field(12,3)*5
    detail+=np.where(seam<.085,-31,np.where(seam<.13,23,0))
    roof=np.empty((1024,1024,3),'f')
    for k,colour in enumerate(((164,168,167),(96,141,165),(131,79,72),(97,142,130))):
        roof[256*k:256*(k+1)]=colour
    dds('Roof',raster(roof+detail[:,:,None]))
    summer_trees()


def textures():
    generated.clear()
    surface_detail()
    global rng
    rng=np.random.default_rng(1101)
    ground()
    curbs()
    foliage()
    structures()
    structure_details()
    restaurant_material()
    house_material()
    signage()
    pit_fittings()
    wall_signs()
    sponge_covers()
    landmark_signs()
    pit_signs()
    corner_signs()
    track_boards()
    site_materials()
    compress_dds()

