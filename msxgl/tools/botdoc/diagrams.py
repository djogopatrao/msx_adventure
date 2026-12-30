"""Desenha em docs/img os dois diagramas do docs/bot-ai.md, com o Chromium."""
import subprocess, os
OUT=os.path.abspath('docs/img'); W=os.path.abspath('out/botdoc')
css='''<style>body{margin:0;background:#fff;font-family:"DejaVu Sans",sans-serif;color:#20262e}
text{font-size:19px}.t{font-weight:bold}.s{font-size:16px;fill:#4a525c}.b{fill:#eef3fb;stroke:#2b5fb0;stroke-width:2}.g{fill:#e9f6ea;stroke:#2f8a3e;stroke-width:2}.o{fill:#fdf3e1;stroke:#c07f13;stroke-width:2}
.l{stroke:#4a525c;stroke-width:2.5;fill:none;marker-end:url(#a)}.y{font-size:16px;font-weight:bold;fill:#2f8a3e}.n{font-size:16px;font-weight:bold;fill:#b03030}</style>'''
mk='<defs><marker id="a" markerWidth="9" markerHeight="9" refX="7" refY="4" orient="auto"><path d="M0,0L8,4L0,8z" fill="#4a525c"/></marker></defs>'
def box(x,y,w,h,c,lines):
    o='<rect class="%s" x="%d" y="%d" width="%d" height="%d" rx="10"/>'%(c,x,y,w,h); n=len(lines); y0=y+h/2-(n-1)*12+6
    for i,t in enumerate(lines): o+='<text class="%s" x="%d" y="%d" text-anchor="middle">%s</text>'%('t' if i==0 else 's',x+w/2,y0+i*24,t)
    return o
line=lambda d: '<path class="l" d="%s"/>'%d
txt=lambda x,y,t,c='s',a='start': '<text class="%s" x="%d" y="%d" text-anchor="%s">%s</text>'%(c,x,y,a,t)
def save(name,w,h,body):
    f='%s/%s.html'%(W,name); open(f,'w').write('<meta charset=utf-8>%s<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d">%s%s</svg>'%(css,w,h,mk,body))
    subprocess.run(['chromium','--headless','--disable-gpu','--hide-scrollbars','--force-device-scale-factor=1.5','--window-size=%d,%d'%(w,h),'--screenshot=%s/%s.png'%(OUT,name),'file://'+f],check=True,stderr=subprocess.DEVNULL,stdout=subprocess.DEVNULL)
b=''
top=[('g',['Look around','this screen, plus','what it remembers']),('b',['1. Mark danger','dragons, swords,','magnets']),('b',['2. Flood the map','cost of reaching','every position']),('b',['3. Pick a goal','trophy, sword,','rival, home...'])]
for i,(c,l) in enumerate(top):
    b+=box(20+i*265,20,220,100,c,l)
    if i: b+=line('M%d,70H%d'%(20+i*265-45,20+i*265-4))
b+=box(815,190,220,100,'b',['4. Follow the route','presses arrow keys,','one step at a time'])+line('M925,120V186')
b+=box(415,190,290,100,'g',['The normal game code','moves the player: walls,','weight and speed all apply'])+line('M815,240H709')
b+=line('M415,240H130V124')+txt(145,232,'the world changes, repeat')
save('loop',1056,310,b)
b=''; Q=[('Am I carrying the trophy?','Take it home'),('Do I have the sword, and is a dragon|or rival within easy reach?','Attack it'),('Does a rival have the trophy?','Chase, or wait at their gate'),('Will a rival I can see reach|the trophy well before me?','Get the sword (or attack|the rival if I have it)'),('Do I remember where the trophy|is, and can I get there?','Go for the trophy')]
for i,(q,a) in enumerate(Q):
    y=20+i*105; q=q.split('|'); lv=' (level 2-3)' if i in (1,3) else ''
    b+=box(20,y,430,72,'o',q[:1] if len(q)==1 else ['','']) 
    if len(q)>1: b+=''.join('<text class="t" x="235" y="%d" text-anchor="middle">%s</text>'%(y+32+k*24,t) for k,t in enumerate(q))
    a=a.split('|'); b+=box(560,y,330,72,'g',a[:1] if len(a)==1 else ['',''])
    if len(a)>1: b+=''.join('<text class="t" x="725" y="%d" text-anchor="middle">%s</text>'%(y+32+k*24,t) for k,t in enumerate(a))
    b+=line('M450,%d H556'%(y+36))+txt(503,y+26,'yes','y','middle')
    if i in (1,3): b+=txt(905,y+42,'levels 2-3')
    if i==2: b+=txt(905,y+42,'level 1: wander')
    b+=line('M235,%d V%d'%(y+72,y+101))+txt(248,y+95,'no','n')
b+=box(20,545,430,72,'g',['Search the rooms, one by one'])+txt(560,575,'(if the trophy is stuck in a wall, it gets')+txt(560,599,'the magnet, which can pull it out)')
save('decision',1056,637,b)
