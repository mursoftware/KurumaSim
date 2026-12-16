"""Build the complete, local TC2000 material set. No external downloads."""
from pathlib import Path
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


def dds(name, im):
    # DDSD_PITCH | DDSD_MIPMAPCOUNT, BGRA8, tightly packed levels.
    im = im.convert('RGBA')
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


def compress_dds():
    texconv = shutil.which('texconv')
    if not texconv:
        raise RuntimeError('Install Microsoft DirectXTex texconv to write BC7 DDS files.')
    files = sorted(out.glob('*.dds'))
    with tempfile.TemporaryDirectory(prefix='tsukuba_bc7_', dir=out) as temp:
        subprocess.run([
            texconv, '-nologo', '-gpu', os.environ.get('TEXCONV_GPU', '1'),
            '-f', 'BC7_UNORM', '-m', '0', '-if', 'FANT',
            '--ignore-mips', '--keep-coverage', '0.5', '-sepalpha', '-dx10',
            '-y', '-o', temp, *map(str, files),
        ], check=True)
        for source in files:
            converted = Path(temp) / source.name
            if not converted.exists():
                raise RuntimeError(f'texconv did not create {converted.name}')
        for source in files:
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

    braking()
    terrain()


def braking():
    global rng
    rng=np.random.default_rng(1702)
    # 17:02. Multiple arcs with soft ends and separated rubber filaments.
    w,h = 2048,1024
    u = np.linspace(0,1,w,dtype='f')[None,:]
    v = np.arange(h,dtype='f')[:,None]
    ink = np.zeros((h,w),'f')
    for i in range(27):
        center = rng.uniform(75,936) + rng.uniform(-34,34)*u + 39*u*(1-u)
        start,end = rng.uniform(.01,.44),rng.uniform(.59,.99)
        falloff = np.clip(np.minimum(u-start,end-u)*11,0,1)
        r = (v-center)/rng.uniform(3,14)
        ink = np.maximum(ink,falloff*np.exp(-r**2)*rng.uniform(.17,.48))
    mark = tint((42,41,45),noise(2048,2048)[:h]*5)
    strength = ink*np.clip(1+noise(2048,240,1550)[:h]*.46,0,1.5)
    mark.putalpha(raster(np.where(strength>.025,127+strength*127,0)))
    dds('Braking',mark)


def terrain():
    global rng
    rng=np.random.default_rng(1537)
    # Fine and dormant grass intermix on the photographed verges.
    n=4096
    grass = material_field(1,n,320)*19 + noise(n,230)*4
    straw = np.clip(.5+noise(n,10)*.22+noise(n,54)*.13,0,1)
    im = Image.merge('RGB',tuple(raster(grass+c+straw*k) for c,k in
                                  [(64,65),(73,31),(29,24)]))
    dds('Grass',im)
    del grass,straw,im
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
            fine[:9] -= 24
            fine[:,-8:] -= 25
            fine[:,-14:-9] += 12
        dds(name,Image.merge('RGB',tuple(raster(c+(39-c)*abrasion+fine) for c in base)))


def foliage():
    atlas = Image.open(sources/'TsukubaTrees.png').convert('RGBA')
    w = atlas.width//3
    for i in range(3):
        tree=atlas.crop((i*w,0,(i+1)*w,atlas.height))
        # Keep edge pixels clear of wrap sampling and preserve the alpha channel.
        canvas=Image.new('RGBA',(1024,1024))
        canvas.paste(tree.resize((1000,1000),Image.Resampling.LANCZOS),(12,12))
        dds('Tree'+str(i+2),canvas)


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

    # Pressed galvanised rail with bright lips, folded ribs, seams and bolts.
    profile=np.interp(np.arange(n)/n,
        [0,.02,.04,.09,.17,.20,.27,.32,.36,.41,.49,.54,.59,.67,.73,.79,.83,.91,.975,1],
        [61,135,191,156,122,82,64,91,161,201,156,108,60,95,179,182,141,95,61,40])
    a=profile.astype('f')[:,None]+noise(n,110,7)*3+noise(n,n)*4+noise(n,5)*4
    a[:,0:5]-=46
    a[:,5:9]+=26
    im=tint((9,21,36),a)
    draw=ImageDraw.Draw(im)
    for i in [19,493,1002]:
        for j in [266,637]:
            draw.ellipse((i-5,j-12,i+6,j+23),fill='#48515a')
            draw.ellipse((i-5,j-16,i+4,j+11),fill='#b6c1ca',outline='#656c76',width=2)
    dds('Armco',im)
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
    dds('Glass',tint((-17,2,14),a))

    # Wire links use continuous diagonals and small specular edges.
    mesh=Image.new('RGBA',(n,n))
    draw=ImageDraw.Draw(mesh)
    for i in range(-n,2*n,64):
        for slope in (-1,1):
            for dx,col,weight in [(-1,'#343b41',5),(0,'#8c9295',3),(1,'#ced2cf',1)]:
                draw.line((i+dx,0,i+dx+slope*n,n),col,weight)
    dds('Net',mesh)
    ripple=noise(n,90,500)*3+noise(n,10,93)*8+noise(n,10)*3
    dds('Water',tint((33,60,62),ripple))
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


def signage():
    global rng
    rng=np.random.default_rng(1630)
    for dist in (50,100,150,200):
        im=Image.new('RGB',(2048,512),'#e6e4d8')
        d=ImageDraw.Draw(im)
        d.rounded_rectangle((24,12,2024,500),radius=32,outline='#232f43',width=12)
        pad=414 if dist==50 else 196
        print_text(im,str(dist),'#152030',(pad,67,2048-pad,443),'bahnschrift.ttf',0,7)
        panel('M'+str(dist),im)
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
            for x in [64,105,146]:
                d.polygon([(x,103),(x+31,103),(x+119,229),(x+173,103),(x+206,103),
                           (x+135,273),(x+135,413),(x+101,413),(x+101,270)],fill=red)
            print_text(im,'YOKOHAMA',white,(391,143,1965,372),'ariblk.ttf')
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


def textures():
    global rng
    rng=np.random.default_rng(1101)
    ground()
    curbs()
    foliage()
    structures()
    signage()
    compress_dds()

