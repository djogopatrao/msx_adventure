"""Desenha em docs/img os mapas do docs/bot-ai.md, com o que o lab.c gravou em out/botdoc."""
import sys, struct, os
import numpy as np
from PIL import Image, ImageDraw, ImageFont
sys.path.insert(0,'tools'); import gen_data as g
S='out/botdoc/'; OUT='docs/img/'
GW,GH=176,208; Z=3; FAR=10**9
tiles=open(S+'tiles.bin','rb').read(); pt=g.bload('chars/advchr.sc1')[:0x800]; spr=g.tiny_sprites('adv16tiny.spr')
PAL={0:(0,0,0),1:(0,0,0),2:(62,184,73),3:(116,208,125),4:(89,85,224),5:(128,118,241),6:(185,94,81),7:(101,219,239),8:(219,101,89),9:(255,137,125),10:(204,195,94),11:(222,208,135),12:(58,162,65),13:(183,102,181),14:(204,204,204),15:(255,255,255)}
ROOM={27:6,30:6,28:6,2:3,3:3,4:11,1:10,18:6,19:6,20:6,24:5,26:13,23:7,21:2,22:15}
BG=(222,224,226); INK=(32,38,46); BLUE=(20,90,200); RED=(200,40,40)
F=lambda n,b=False: ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSans%s.ttf'%('-Bold' if b else ''),n)
def room(r):
    im=Image.new('RGB',(160,192),BG); px=im.load(); col=PAL[ROOM[r]]
    if r==22: col=(250,250,250)
    for i in range(480):
        c=tiles[r*480+i]
        for k in range(64):
            if pt[c*8+k//8]>>(7-k%8)&1: px[i%20*8+k%8,i//20*8+k//8]=col if 128<=c<192 else (0,0,0)
    return im.resize((160*Z,192*Z),0)
def sprite(im,n,x,y,color,parts=1):
    d=ImageDraw.Draw(im)
    for p in range(parts):
        b=spr[(n+p)*32:(n+p)*32+32]
        for i in range(16):
            v=b[i]<<8|b[i+16]
            for k in range(16):
                if v>>(15-k)&1: d.rectangle([(x+k)*Z,(y+p*16+i)*Z,(x+k)*Z+Z-1,(y+p*16+i)*Z+Z-1],fill=color)
def player(im,x,y,color=(204,180,40)):
    ImageDraw.Draw(im).rectangle([x*Z,y*Z,(x+4)*Z-1,(y+8)*Z-1],fill=color,outline=INK)
cup=lambda im,x,y: sprite(im,8,x,y,(150,40,170))
dragon=lambda im,x,y,n=9: sprite(im,n,x,y,(190,140,0),3)
sword=lambda im,x,y: sprite(im,6,x,y,(110,80,0))
def heat(im,a,r):
    o=np.zeros((192,160),float)
    for ty in range(24):
        for tx in range(20): o[ty*8:ty*8+8,tx*8:tx*8+8]=a[r,ty,tx]
    m=max(o.max(),1); base=np.asarray(im.resize((160,192),0)).astype(float); al=(.75*o/40).clip(0,.8)[...,None]
    return Image.fromarray((base*(1-al)+np.array([225,40,30])*al).astype('uint8')).resize((160*Z,192*Z),0)
avoid=lambda n: np.fromfile(S+n+'.avoid','<i4').reshape(32,24,20)
cost=lambda n: np.fromfile(S+n+'.cost','<i4').reshape(32,GH,GW)
def path(n):
    out=[]
    for v in np.fromfile(S+n+'.path','<i4'): out.append((int(v)//(GW*GH),int(v)%GW-8,int(v)//GW%GH-8))
    return out
def legs(p):
    out=[]
    for q in p:
        if not out or out[-1][0]!=q[0]: out.append((q[0],[]))
        out[-1][1].append(q[1:])
    return out
def route(im,pts,color=BLUE,end=True,k0=1):
    d=ImageDraw.Draw(im); c=[((x+2)*Z,(y+4)*Z) for x,y in pts]
    if len(c)>1: d.line(c,fill='white',width=int(9*k0),joint='curve'); d.line(c,fill=color,width=int(5*k0),joint='curve')
    if end and len(c)>1:
        import math
        k=max(0,len(c)-4); (x0,y0),(x1,y1)=c[k],c[-1]; a=math.atan2(y1-y0,x1-x0)
        d.polygon([(x1+9*k0*math.cos(a),y1+9*k0*math.sin(a))]+[(x1+14*k0*math.cos(a+t),y1+14*k0*math.sin(a+t)) for t in (2.4,-2.4)],fill=color)
def sheet(name,panels,scale=1.0,cols=None):
    """panels: (titulo, imagem, legenda)"""
    cols=cols or len(panels); n=len(panels); rows=(n+cols-1)//cols
    w=int(160*Z*scale); h=int(192*Z*scale); gap=26; top=44; bot=34
    if any(p[2] for p in panels): bot=34+22*max(p[2].count('\n') for p in panels)
    else: bot=8
    o=Image.new('RGB',(cols*w+(cols+1)*gap,rows*(h+top+bot)+gap//2),'white'); d=ImageDraw.Draw(o)
    for i,(t,im,c) in enumerate(panels):
        x=gap+(i%cols)*(w+gap); y=(i//cols)*(h+top+bot)
        d.text((x,y+14),t,font=F(19,True),fill=INK)
        o.paste(im.resize((w,h),Image.LANCZOS),(x,y+top)); d.rectangle([x-1,y+top-1,x+w,y+top+h],outline=(120,125,130))
        d.multiline_text((x,y+top+h+8),c,font=F(17),fill=(70,76,84),spacing=4)
    o.save(OUT+name+'.png',optimize=True); print(name,o.size)
# 1 inundacao
p=path('flood'); c=cost('flood'); r=18; print('flood',[a for a,_ in legs(p)],len(p))
a=room(r); player(a,112,96); cup(a,8,144)
b=room(r); d=ImageDraw.Draw(b); v=c[r]; mx=int(v[v<FAR].max())
for y in range(0,192,4):
    for x in range(0,160,4):
        k=v[y+8,x+8]
        if k<FAR:
            t=min(k/mx,1); col=tuple(int(q*(1-t)+w*t) for q,w in zip((255,238,120),(110,20,110)))
            d.rectangle([x*Z+1,y*Z+7,x*Z+10,y*Z+16],fill=col)
player(b,112,96); cup(b,8,144)
e=room(r); route(e,legs(p)[0][1]); player(e,112,96); cup(e,8,144)
sheet('flood',[('1. The situation',a,'The bot (yellow) wants the trophy.'),('2. The flood',b,'Every spot it can reach, light = cheap,\ndark = expensive.'),('3. The route',e,'Followed backwards from the goal:\n%d steps.'%(len(p)-1))])
# 2 perigo
def scene(im,dr=9,me=True):
    dragon(im,76,72,dr); cup(im,136,88)
    if me: player(im,20,92)
A=heat(room(2),avoid('dragon2'),2); scene(A)
B=heat(room(2),avoid('armed'),2); scene(B); sword(B,28,92)
C=room(2); route(C,legs(path('dragon1'))[0][1]); scene(C)
sheet('danger',[('Level 2-3, empty-handed',A,'The redder, the more each step costs.'),('Level 2-3, with the sword',B,'Almost no fear: it hunts dragons.'),('Level 1',C,'It ignores danger and walks straight:\n%d steps.'%(len(path('dragon1'))-1))])
# 3 desvio
L=legs(path('dragon2')); P=[]
for i,(r,pts) in enumerate(L):
    im=room(r); im=heat(im,avoid('dragon2'),r); 
    route(im,pts,k0=1.6)
    if r==2: scene(im,9,i==0)
    P.append(('%d'%(i+1),im,''))
sheet('detour',P,.62)
# 4 corpo
Q=room(2); route(Q,legs(path('dead'))[0][1]); dragon(Q,76,72,15); cup(Q,136,88); player(Q,20,92)
d=ImageDraw.Draw(Q); d.rectangle([76*Z,72*Z,84*Z,106*Z],outline=RED,width=3)
T=room(2); route(T,legs(path('chase'))[0][1]); player(T,76,92,(255,255,255)); cup(T,84,92); sprite(T,7,20,40,(40,40,40)); player(T,20,140)
sheet('body_steal',[('A dead dragon is a wall',Q,'The route bends around the body (red box).'),('Stealing empty-handed',T,'A rival (white) has the trophy. Touching it\nmakes it fall, so the bot goes straight there.')])
# 5 corrida
def story(n,mark):
    P=[]
    for i,(r,pts) in enumerate(legs(path(n))):
        im=room(r); route(im,pts,k0=2); mark(im,r,i); P.append(('%d'%(i+1),im,''))
    return P
def m0(im,r,i):
    if r==2: sword(im,80,92)
    if r==26: cup(im,80,100)
    if i==0: player(im,40,100)
sheet('race_alone',story('race0',m0),.42)
sheet('race_rival',story('race1',m0)+[('Elsewhere',(lambda im:(cup(im,80,100),player(im,80,40,(255,255,255)),im)[2])(room(26)),'')],.42)
# 6 emboscada
def m1(im,r,i):
    if i==0: player(im,80,92); sword(im,88,92)
R24=room(24); player(R24,76,92,(255,255,255)); cup(R24,84,92)
sheet('ambush',[('The carrier, elsewhere',R24,'')]+[('Bot, room %d'%(i+1),im,'') for i,(t,im,_) in enumerate(story('gate',m1))],.62)
# 7 viagem
def m2(im,r,i):
    if i==0: player(im,76,164)
    if r==24: cup(im,76,100)
sheet('journey',story('world3',m2),.42)
