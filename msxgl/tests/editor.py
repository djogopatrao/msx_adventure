#!/usr/bin/env python3
"""Testa o editor de fases (tools/editor): desenha uma fase no Chromium com o mouse (editor.js), compila e joga no
openMSX, abrindo dois castelos e levando a taca. Confere a tela de cada sala. Leva uns 20 s.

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
L['name']='Play test'; json.dump(L,open(T+'play.json','w'))
subprocess.run([sys.executable,'tools/editor/build_level.py',T+'play.json'],check=True)
B='out/levels/play-test/build/msx_adventure/msxgl/'
s={n:int(v,16) for v,n in re.findall(r'\s([0-9A-F]{8})\s+(\w+)',open(B+'out/adventure.map').read())}
O=s['_g_Objects']; U,D,LF,RT=0x20,0x40,0x10,0x80
# (x, y, tecla, passos) x=None: continua de onde esta
plan=[(76,165,D,20),(32,100,U,8),(76,20,U,20),(76,160,U,40),(76,120,U,6),(76,176,D,16),(76,165,D,20),(136,88,RT,20),(136,88,RT,20),(136,88,RT,20),(76,20,U,20),(68,160,U,40),(68,170,U,4),(20,130,0x41,3),(76,120,U,45),(76,176,D,30),(76,165,D,20),(20,88,LF,20),(20,88,LF,20),(20,88,LF,20),(76,20,U,20),(76,160,U,40),(76,120,U,30)]
tcl='''set renderer none
set throttle off
set mute on
set out [open $::env(OUT) w]
proc rd {a k} { binary scan [debug read_block memory $a $k] H* h; return $h }
proc wr {a k v} { for {set i 0} {$i<$k} {incr i} { debug write memory [expr {$a+$i}] [expr {($v>>(8*$i))&255}] } }
proc keys {m} { keymatrixup 8 0xF1; if {$m} {keymatrixdown 8 $m} }
set phase 0; set k 0; set c 0
set PLAN {%s}
proc step {} { global phase k c PLAN out
 if {[machine_info time]<20} return
 if {$phase==0} { set phase 1; wr %d 1 0; wr %d 2 76; wr %d 2 160; wr %d 2 1; return }
 if {$phase==1} { if {[rd %d 1] ne "01"} return; set phase 2 }
 puts $out "$k [rd %d 1] [rd %d 2] [rd %d 2] [rd %d %d] [binary scan [debug read_block VRAM 0x1800 768] H* h; set h]"
 if {$k>=[llength $PLAN]} { close $out; exit }
 lassign [lindex $PLAN $k] x y m n
 if {$c==0} { wr %d 2 $x; wr %d 2 $y; keys $m }
 incr c; if {$c>=$n} { set c 0; incr k; keys 0 } }
debug set_bp %d {} step
after time 12 {keymatrixdown 8 1}
after time 12.3 {keymatrixup 8 1}
after time 200 {puts $out TIMEOUT; close $out; exit}
'''%(' '.join('{%d %d %d %d}'%p for p in plan),O+14*13+6,O+14*13,O+14*13+2,O+14*13+4,s['_g_PlayerRoom'],s['_g_PlayerRoom'],s['_g_PlayerX'],s['_g_PlayerY'],O,13*19,s['_g_PlayerX'],s['_g_PlayerY'],s['_Tick'])
open(T+'p.tcl','w').write(tcl)
open(T+'conf.xml','w').write("<!DOCTYPE settings SYSTEM 'settings.dtd'>\n<settings><settings/></settings>\n")
r=subprocess.run(['openmsx','-setting',T+'conf.xml','-machine',MACHINE,'-cart','out/levels/play-test/adventure.rom','-romtype','Normal4000','-script',T+'p.tcl'],env=dict(os.environ,OUT=T+'p.out'),capture_output=True,text=True,timeout=60)
seen=set(); rooms=[]; trophy=[]
for l in open(T+'p.out'):
    f=l.split()
    if len(f)<6: print(l,r.stderr[-300:]); continue
    room=int(f[1],16); nt=bytes.fromhex(f[5]); ob=bytes.fromhex(f[4])
    if rooms[-1:]!=[room]: rooms.append(room)
    if trophy[-1:]!=[ob[5*13+6]]: trophy.append(ob[5*13+6])
    if room in R:
        got=[nt[y*32+x] for y in range(24) for x in range(20)]
        bad=[i for i in range(480) if (got[i]>127)!=(R[room]['tiles'][i]>127)]
        if len(bad)==0: seen.add(room)
want=set(R)-{r for r in R if R[r]['dark']}          # no labirinto invisivel so se ve o que esta perto
print('salas:',rooms); print('taca:',trophy); print('telas iguais ao editor:',sorted(seen))
if not want<=seen or rooms[-1]!=0 or trophy[-2:-1]!=[1]: sys.exit('FAIL')
print('ok')
