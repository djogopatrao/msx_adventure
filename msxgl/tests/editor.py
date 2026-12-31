#!/usr/bin/env python3
"""Testa o editor de fases (tools/editor): desenha uma fase no Chromium com o mouse (editor.js), compila e joga no
openMSX, abrindo dois castelos e levando a taca: uma vez com a fechadura branca e outra com a verde. Confere a tela
de cada sala e, com a chave verde, o ima e o morcego. Leva uns 30 s.

uso: editor.py [MAQUINA]      # nao rode junto com outro build de MSX
"""
import base64,json,os,re,shutil,subprocess,sys
os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)),'..'))
T='out/edtest/'
MACHINE=sys.argv[1] if len(sys.argv)>1 else 'C-BIOS_MSX2+'
os.makedirs(T,exist_ok=True)
for f in ('data.js','editor.js'): shutil.copy('tools/editor/'+f,T)
shutil.copy('tests/editor.js',T+'drive.js')
open(T+'drive.html','w').write(open('tools/editor/index.html').read().replace('</html>','<script src="drive.js"></script></html>'))
page=subprocess.run(['chromium','--headless','--disable-gpu','--window-size=1500,1000','--virtual-time-budget=8000','--dump-dom','file://'+os.path.abspath(T+'drive.html')],capture_output=True,text=True,timeout=60).stdout
found=re.search(r'<pre id="r">(.*?)</pre>',page,re.S)
print(found.group(1) if found else 'FAIL: a pagina nao respondeu')
if not found or 'FAIL' in found.group(1) or 'CRASH' in found.group(1): sys.exit(1)
open(T+'level.json','wb').write(base64.b64decode(re.search(r'id="lev">([^<]+)',page).group(1)))
sys.path[:0]=['tools','tools/editor']
L=json.load(open(T+'level.json')); R={r['id']:r for r in L['rooms']}
# deixa o castelo 5 alcancavel: 4 -leste-> 7 -norte-> 5
R[4]['exits'].update(s=None,e=7); R[7]['exits'].update(n=5,w=4); R[5]['exits']['s']=7
for i in range(480):
    x,y=i%20,i//20
    if y>21 and 0<x<19: R[4]['tiles'][i]=128
    if x==19 and 8<=y<14: R[4]['tiles'][i]=32
    if x==0 and 8<=y<14: R[7]['tiles'][i]=32
U,D,LF,RT=0x20,0x40,0x10,0x80
GREEN,DOOR_GREEN=19,20
# (x, y, tecla, passos)
ROUTE=[(76,165,D,20),(32,100,U,8),(76,20,U,20),(76,160,U,40),(76,120,U,6),(76,176,D,16),(76,165,D,20),(136,88,RT,20),(136,88,RT,20),(136,88,RT,20),(76,20,U,20),(68,160,U,40),(68,170,U,4),(20,130,0x41,3),(76,120,U,45),(76,176,D,30),(76,165,D,20),(20,88,LF,20),(20,88,LF,20),(20,88,LF,20),(76,20,U,20),(76,160,U,40),(76,120,U,30)]
open(T+'conf.xml','w').write("<!DOCTYPE settings SYSTEM 'settings.dtd'>\n<settings><settings/></settings>\n")

def build(name):
    L['name']=name; json.dump(L,open(T+name+'.json','w'))
    subprocess.run([sys.executable,'tools/editor/build_level.py',T+name+'.json'],check=True)
    return {n:int(v,16) for v,n in re.findall(r'\s([0-9A-F]{8})\s+(\w+)',open('out/levels/'+name+'/build/msx_adventure/msxgl/out/adventure.map').read())}

def run(name,s,plan,pokes=()):
    """Joga e devolve um estado por passo. pokes: (objeto, posicao no Object, bytes, valor), no primeiro passo."""
    O=s['_g_Objects']
    tcl='''set renderer none
set throttle off
set mute on
set out [open $::env(OUT) w]
proc rd {a k} { binary scan [debug read_block memory $a $k] H* h; return $h }
proc vr {a k} { binary scan [debug read_block VRAM $a $k] H* h; return $h }
proc wr {a k v} { for {set i 0} {$i<$k} {incr i} { debug write memory [expr {$a+$i}] [expr {($v>>(8*$i))&255}] } }
proc keys {m} { keymatrixup 8 0xF1; if {$m} {keymatrixdown 8 $m} }
set phase 0; set k 0; set c 0
set PLAN {%s}
proc step {} { global phase k c PLAN out
 if {[machine_info time]<20} return
 if {$phase==0} { set phase 1; wr %d 1 0; wr %d 2 76; wr %d 2 160; wr %d 2 1; return }
 if {$phase==1} { if {[rd %d 1] ne "01"} return; set phase 2; foreach p {%s} { wr {*}$p } }
 puts $out "$k [rd %d 1] [rd %d 1] [rd %d %d] [vr 0x1800 768] [vr 0x1E00 128]"
 if {$k>=[llength $PLAN]} { close $out; exit }
 lassign [lindex $PLAN $k] x y m n
 if {$c==0} { wr %d 2 $x; wr %d 2 $y; keys $m }
 incr c; if {$c>=$n} { set c 0; incr k; keys 0 } }
debug set_bp %d {} step
after time 12 {keymatrixdown 8 1}
after time 12.3 {keymatrixup 8 1}
after time 200 {puts $out TIMEOUT; close $out; exit}
'''%(' '.join('{%d %d %d %d}'%p for p in plan),O+14*13+6,O+14*13,O+14*13+2,O+14*13+4,s['_g_PlayerRoom'],' '.join('{%d %d %d}'%(O+o*13+f,k,v) for o,f,k,v in pokes),
     s['_g_PlayerRoom'],s['_g_BatHeld'],O,13*21,s['_g_PlayerX'],s['_g_PlayerY'],s['_Tick'])
    f=T+name; open(f+'.tcl','w').write(tcl)
    r=subprocess.run(['openmsx','-setting',T+'conf.xml','-machine',MACHINE,'-cart','out/levels/'+name.split('.')[0]+'/adventure.rom','-romtype','Normal4000','-script',f+'.tcl'],env=dict(os.environ,OUT=f+'.out'),capture_output=True,text=True,timeout=60)
    out=[]
    for l in open(f+'.out'):
        w=l.split()
        if len(w)<6: sys.exit('FAIL '+l+r.stderr[-300:])
        ob=bytes.fromhex(w[3])
        le=lambda q: int.from_bytes(ob[q:q+2],'little',signed=True)
        out.append(dict(room=int(w[1],16),bat=int(w[2],16),nt=bytes.fromhex(w[4]),sat=bytes.fromhex(w[5]),obj=[dict(x=le(i*13),y=le(i*13+2),room=ob[i*13+6]) for i in range(21)]))
    return out

def route(name,s):
    seen=set(); rooms=[]; trophy=[]
    states=run(name,s,ROUTE)
    for q in states:
        room,nt=q['room'],q['nt']
        if rooms[-1:]!=[room]: rooms.append(room)
        if trophy[-1:]!=[q['obj'][5]['room']]: trophy.append(q['obj'][5]['room'])
        if room in R and all((nt[i//20*32+i%20]>127)==(R[room]['tiles'][i]>127) for i in range(480)): seen.add(room)
    want=set(R)-{r for r in R if R[r]['dark']}      # no labirinto invisivel so se ve o que esta perto
    print(name,'salas:',rooms); print(name,'taca:',trophy); print(name,'telas iguais ao editor:',sorted(seen))
    if not want<=seen or rooms[-1]!=0 or trophy[-2:-1]!=[1]: sys.exit('FAIL '+name)
    return states

def green(x): return x['obj'][GREEN]
route('white-lock',build('white-lock'))
# A mesma fase com a fechadura verde
R[5]['castle']['key']=3
L['objects'][GREEN].update({k:L['objects'][1][k] for k in ('room','x','y')}); L['objects'][1]['room']=None
s=build('green-lock')
states=route('green-lock',s)
here=[q for q in states if q['room']==7 and green(q)['room']==7][1:]
if not here or here[0]['sat'][24*4:24*4+3]!=bytes([green(here[0])['y'],green(here[0])['x'],5*4]): sys.exit('FAIL: a chave verde nao aparece')
still=[(76,160,0,40)]
m=run('green-lock.magnet',s,still,[(GREEN,6,1,1),(GREEN,0,2,20),(GREEN,2,2,160),(4,6,1,1),(4,0,2,130),(4,2,2,160)])
print('ima: chave de x',green(m[0])['x'],'para',green(m[-1])['x'])
if not green(m[-1])['x']>green(m[0])['x']+20: sys.exit('FAIL ima')
b=run('green-lock.bat',s,still,[(GREEN,6,1,1),(GREEN,0,2,16),(GREEN,2,2,60),(10,6,1,1),(10,0,2,130),(10,2,2,60),(10,4,2,0xFFFF)])
print('morcego carrega:',sorted({q['bat'] for q in b}-{255}))
if GREEN not in {q['bat'] for q in b}: sys.exit('FAIL morcego')
print('ok')
