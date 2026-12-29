#!/usr/bin/env python3
"""Compara o porte com a ROM original (msxbas2rom), passo a passo, no openMSX.

As duas ROMs recebem as mesmas teclas e as mesmas mudancas de estado em cada passo do jogo. No
comeco de cada passo sao comparados a tabela de sprites, a tela, as cores, o jogador e os
objetos. O passo e reconhecido no original pela escrita do TIME=0 (linha 200) e no porte pela
entrada em Tick(). O sorteio do morcego no porte e trocado pelo que o original sorteou.

Precisa de uma maquina com BASIC (a ROM original nao roda no C-BIOS). O porte pode rodar em outra
maquina (--port-machine; no MSX2 ele usa a tela 4) e como .COM (--com, com --ext msxdos2 se a
maquina nao tiver o DOS 2).

uso: compara.py [--machine M] [--port-machine M] [--com] [--ext E] [--ticks N] [--seeds A-B] [--show]
"""
import argparse
import contextlib
import io
import multiprocessing
import os
import random
import re
import shutil
import struct
import subprocess
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
PORT = os.path.join(HERE, '..', 'dist', 'adventure.rom')
COM = os.path.join(HERE, '..', 'dist', 'ADVENT.COM')
OUT = os.path.join(HERE, '..', 'out')
DOS_FILES = os.path.join(os.environ.get('MSXGL_ROOT', os.path.expanduser('~/Documentos/MSXgl-djogopatrao')),
                         'tools', 'build', 'DOS')
DOS_DELAY = 18      # segundos a mais ate o titulo
ORIG = os.path.join(HERE, '..', '..', 'adventur.rom')

# Variaveis do original na RAM (adventur.rom)
REF = dict(RP=0xC066, XP=0xC05E, YP=0xC060, DOTS=0xC054)
REF_OBJ = dict(room=0xC0A4, x=0xC258, y=0xC27E, attr=0xC07C, sprite=0xC300, color=0xC32A, w=0xC2A6)
PORT_OBJ = dict(x=(0, 2), y=(2, 2), attr=(4, 2), room=(6, 1), color=(9, 1), sprite=(10, 1), w=(12, 1))
OBJ_SIZE, NOBJ = 13, 19
RIGHT, DOWN, UP, LEFT, SPACE = 0x80, 0x40, 0x20, 0x10, 0x01

TCL = r'''
set renderer none
set throttle off
set mute on
set out [open $::env(OUT) w]
set phase 0
set n 0
set looppc -1
proc rd {a k} { binary scan [debug read_block memory $a $k] H* h; return $h }
proc vr {a k} { binary scan [debug read_block VRAM $a $k] H* h; return $h }
proc wr {a k v} { if {$v eq "RP"} { set v [debug read memory $::RP] };  for {set i 0} {$i < $k} {incr i} { debug write memory [expr {$a+$i}] [expr {($v >> (8*$i)) & 255}] } }
proc keys {m} { keymatrixup 8 0xF1; if {$m} {keymatrixdown 8 $m} }
proc start_pokes {} { foreach p $::STARTPOKES { wr {*}$p } }
# Tela, cores e sprites no formato da tela 1. Na tela 4, "erro" se a tabela de cores nao tiver uma
# so cor para cada 8 tiles, ou se um sprite tiver mais de uma cor.
proc video {} {
  if {([debug read {VDP regs} 0] & 14) != 4} { return "[vr 0x1B00 128] [vr 0x1800 768] [vr 0x2000 32]" }
  set sat ""; set ct ""
  for {set i 0} {$i < 32} {incr i} {
    set c [vr [expr {0x1C00 + 16*$i}] 16]
    if {$c ne [string repeat [string range $c 0 1] 16]} { return "erro erro erro" }
    append sat [vr [expr {0x1E00 + 4*$i}] 3] [string range $c 0 1]
    set c [vr [expr {0x2000 + 64*$i}] 64]
    if {$c ne [string repeat [string range $c 0 1] 64]} { return "erro erro erro" }
    append ct [string range $c 0 1]
  }
  if {[debug read {VDP regs} 3] != 0x9F} { return "erro erro erro" }
  return "$sat [vr 0x1800 768] $ct"
}
proc step {} {
  global phase n out
  if {[machine_info time] < 20 + $::DELAY} return
  if {$phase == 0} { set phase 1; start_pokes; return }
  if {$phase == 1} {
    if {[rd $::RP 1] ne $::STARTROOM || [rd $::XP 1] ne "4c" || [rd $::YP 1] ne "a0" || ![LEVELUP]} return
    set phase 2
  }
  puts $out "$n [format %.4f [machine_info time]] [rd $::RP 1] [rd $::XP 2] [rd $::YP 2] [OBJ] [video] [debug read {VDP regs} 1]"
  if {$n >= $::TICKS} { close $out; exit }
  if {[info exists ::PK($n)]} {
    # nao tira o jogador de um labirinto invisivel: as paredes escondidas so existem na tela
    set dark [expr {[debug read memory $::RP] in $::DARK}]
    foreach p $::PK($n) { if {!$dark || [lindex $p 0] ni [list $::RP $::XP $::YP]} { wr {*}$p } }
  }
  if {[info exists ::KEY($n)]} { keys $::KEY($n) }
  incr n
}
after time [expr {12 + $DELAY}] {keymatrixdown 8 1}
after time [expr {12.3 + $DELAY}] {keymatrixup 8 1}
# o .COM tem um menu depois do titulo: espaco de novo
if {$DELAY} { after time [expr {14 + $DELAY}] {keymatrixdown 8 1}; after time [expr {14.3 + $DELAY}] {keymatrixup 8 1} }
after time 600 {puts $::out TIMEOUT; close $::out; exit}
'''


def symbols(com):
    folder = os.path.join(OUT, 'dos') if com else OUT
    m = {n: int(v, 16) for v, n in re.findall(r'\s([0-9A-F]{8})\s+(\w+)', open(os.path.join(folder, 'adventure.map')).read())}
    # funcao estatica: endereco no .sym, relativo ao inicio do modulo
    sym = open(os.path.join(folder, 'object.sym')).read()
    rel = {n: int(v, 16) for n, v in re.findall(r'(_\w+)\s+([0-9A-F]{4,8}) ?[GR]', sym)}
    alt = {n: int(v, 16) for n, v in re.findall(r'\d+ (_\w+)\s+([0-9A-F]+)', sym)}
    rel.update(alt)
    m['ChooseBat'] = m['_Object_Collide'] + rel['_ChooseBatTarget'] - rel['_Object_Collide']
    return m


class Side:
    def __init__(self, port, com=False):
        self.port, self.com = port, com
        if port:
            s = symbols(com)
            self.sym = s
            self.vars = dict(RP=s['_g_PlayerRoom'], XP=s['_g_PlayerX'], YP=s['_g_PlayerY'], DOTS=s['_g_PacDots'])
        else:
            self.vars = REF

    def here(self, name):
        """Condicao do breakpoint: no DOS o BIOS ocupa os mesmos enderecos durante a interrupcao."""
        if not self.com:
            return ''
        a = self.sym[name]
        code = open(COM, 'rb').read()[a - 0x100:a - 0x100 + 4]
        return '[rd 0x%X 4] eq "%s"' % (a, code.hex())

    def addr(self, obj, field):
        if self.port:
            off, size = PORT_OBJ[field]
            return self.sym['_g_Objects'] + OBJ_SIZE * obj + off, size
        return REF_OBJ[field] + 2 * obj, 2

    def poke(self, p):
        """('RP'|'XP'|'YP'|'DOTS', valor) ou (objeto, campo, valor); valor 'RP' = sala do jogador"""
        if len(p) == 2:
            return '{0x%X %d %d}' % (self.vars[p[0]], 1 if self.port and p[0] == 'RP' else 2, p[1])
        return '{0x%X %d %s}' % (*self.addr(p[0], p[1]), p[2])

    def objects(self, text):
        b = bytes.fromhex(text)
        out = []
        for o in range(NOBJ):
            d = {}
            for i, f in enumerate(REF_OBJ):
                if self.port:
                    off, size = PORT_OBJ[f]
                    raw = b[o * OBJ_SIZE + off:o * OBJ_SIZE + off + size]
                    d[f] = struct.unpack('<h' if size == 2 else 'b', raw)[0]
                else:
                    d[f] = struct.unpack_from('<h', b, i * 38 + 2 * o)[0]
            out.append(d)
        return out

    def run(self, sc, args, bat=None):
        tcl = ['set DELAY %d' % (DOS_DELAY if self.com else 0), TCL, 'set TICKS %d' % sc['ticks'],
               'set DARK {%s}' % ' '.join(map(str, dark_rooms(sc['game']))),
               'set STARTROOM %02x' % (0 if sc['game'] == 0 else 1)]
        tcl += ['set %s 0x%X' % kv for kv in self.vars.items()]
        # a taca no castelo leva ao nivel 0 recem-carregado; o portal, ao jogo pedido
        if sc['game'] == 0:
            start = [(5, 'room', 0)]
        else:
            start = [(14, 'room', 0), (14, 'x', 76), (14, 'y', 160), (14, 'attr', sc['game'])]
        tcl.append('set STARTPOKES {%s}' % ' '.join(self.poke(p) for p in start))
        for t, ps in sc['pokes'].items():
            tcl.append('set PK(%d) {%s}' % (t, ' '.join(self.poke(p) for p in ps)))
        for t, k in sc['keys'].items():
            tcl.append('set KEY(%d) %d' % (t, k))
        # fase carregada: a taca/portal voltou ao valor da tabela
        obj, field = (5, 'room') if sc['game'] == 0 else (14, 'room')
        a, _ = self.addr(obj, field)
        tcl.append('proc LEVELUP {} { expr {[rd 0x%X 1] ne "00"} }' % a)
        if self.port:
            tcl.append('proc OBJ {} { rd 0x%X %d }' % (self.sym['_g_Objects'], OBJ_SIZE * NOBJ))
            tcl.append('debug set_bp 0x%X {%s} step' % (self.sym['_Tick'], self.here('_Tick')))
            for t, v in (bat or {}).items():
                tcl.append('set BAT(%d) %d' % (t, v))
            tcl.append('''debug set_bp 0x%X {%s} {
  if {$::phase == 2 && [info exists ::BAT([expr {$::n-1}])]} {
    set sp [reg SP]; set ret [expr {[debug read memory $sp] + 256*[debug read memory [expr {$sp+1}]]}]
    debug set_bp -once $ret {} "wr 0x%X 2 $::BAT([expr {$::n-1}])"
  }
}''' % (self.sym['ChooseBat'], self.here('ChooseBat'), self.addr(10, 'attr')[0]))
        else:
            tcl.append('proc OBJ {} { return %s }' % ''.join('[rd 0x%X 38]' % a for a in REF_OBJ.values()))
            tcl.append('''debug set_watchpoint write_mem 0xFC9E {[reg PC] >= 0x4000 && [reg PC] < 0xC000} {
  if {[machine_info time] > 19 && $::looppc < 0} { set ::looppc [reg PC] }
  if {[reg PC] == $::looppc} step
}''')
        with tempfile.TemporaryDirectory() as tmp:
            script, out, conf = (os.path.join(tmp, f) for f in ('t.tcl', 'out.txt', 'settings.xml'))
            open(script, 'w').write('\n'.join(tcl))
            open(conf, 'w').write("<!DOCTYPE settings SYSTEM 'settings.dtd'>\n<settings><settings/></settings>\n")
            if self.com:
                disk = os.path.join(tmp, 'disk')
                os.mkdir(disk)
                for f in ('MSXDOS.SYS', 'COMMAND.COM', 'MSXDOS2.SYS', 'COMMAND2.COM'):
                    shutil.copy(os.path.join(DOS_FILES, f), disk)
                shutil.copy(COM, disk)
                open(os.path.join(disk, 'AUTOEXEC.BAT'), 'w').write('ADVENT\r\n')
                media = [a for e in args.ext for a in ('-ext', e)] + ['-diska', disk]
            else:
                media = ['-cart', PORT if self.port else ORIG, '-romtype', 'Normal4000' if self.port else 'Normal0000']
            machine = args.port_machine if self.port and args.port_machine else args.machine
            r = subprocess.run([args.openmsx, '-setting', conf, '-machine', machine, *media, '-script', script], env=dict(os.environ, OUT=out), timeout=900,
                               capture_output=True, text=True)
            lines = open(out).read().split('\n')
            erros = [l for l in r.stderr.splitlines() if 'ALSA' not in l and l.strip()]
            if erros and args.show:
                print('  openMSX:', erros[:3])
        if any('TIMEOUT' in l for l in lines) or not lines[0]:
            raise SystemExit('a execucao nao terminou (%s): %s' % ('porte' if self.port else 'original', r.stderr[-800:]))
        states = []
        for l in lines:
            if not l:
                continue
            n, t, rp, xp, yp, obj, sat, nt, ct, r1 = l.split()
            if 'erro' in (sat, nt, ct):
                raise SystemExit('passo %s: cores da tela 4 fora do esperado' % n)
            le = lambda h: struct.unpack('<h', bytes.fromhex(h))[0]
            states.append(dict(t=float(t), RP=int(rp, 16), XP=le(xp), YP=le(yp), obj=self.objects(obj),
                               sat=bytes.fromhex(sat), nt=bytes.fromhex(nt), ct=bytes.fromhex(ct),
                               on=bool(int(r1) & 0x40)))
        return states


# As telas do original tem 769 bytes (as do dragao gigante, menos): o que o SCREEN LOAD escreve
# depois da tela cai no sprite 0, e o cursor some por um passo. O porte nao repete isso.
SPILL = (b'\xD1', b'\0\0\0\0')


def visible(sat):
    """Sprites que aparecem: de 192 a 239 ficam inteiros fora da tela."""
    out = {}
    for i in range(32):
        y, x, p, c = sat[i * 4:i * 4 + 4]
        if not 192 <= y < 240:
            out[i] = (x, y, p >> 2, c)
    return out


def carried(obj):
    """Objetos na posicao em que o morcego carrega."""
    b = obj[10]
    return {i for i in range(10) if (obj[i]['room'], obj[i]['x'], obj[i]['y']) == (b['room'], b['x'] + b['w'] + 4, b['y'])}


def bat_choices(ref):
    """Objeto que o morcego passou a perseguir em cada passo do original."""
    out = {}
    for n in range(len(ref) - 1):
        after = ref[n + 1]['obj']
        a = after[10]['attr']
        if a >= 0:
            out[n] = a
        elif a == -300:       # alcancou no mesmo passo: e o objeto que passou a estar ao lado dele
            now, before = carried(after), carried(ref[n]['obj'])
            if now:
                out[n] = min(now - before or now)
    return out


def swallowed(s):
    return any(o['attr'] == -2 and o['room'] == s['RP'] for o in s['obj'][7:10])


def dark_rooms(game):
    rows = open(os.path.join(HERE, '..', '..', ('ROOM0.CSV', 'ROOM1.CSV', 'ROOM2.CSV', '', 'ROOM3.csv')[game]),
                encoding='utf-8', errors='replace').read().splitlines()[1:]
    return {i for i, r in enumerate(rows) if int(r.split(',')[6]) & 2}


def diff(a, b, smeared):
    out = []
    for k in ('RP', 'XP', 'YP'):
        if a[k] != b[k]:
            out.append('%s %d/%d' % (k, a[k], b[k]))
    # objeto 18 (arma de portal) nao existe no jogo, e o original grava nele por engano: a linha
    # 2190 testa OM<>1 em vez de OM<>-1, e OY(-1) cai em OX(18)
    for i, (p, q) in enumerate(zip(a['obj'], b['obj'])):
        out += ['obj%d.%s %d/%d' % (i, f, p[f], q[f]) for f in p if p[f] != q[f] and i != 18]
    # ao carregar a fase o porte so liga a tela no fim do primeiro passo, ja com os sprites
    p, q = (visible(a['sat']), visible(b['sat'])) if b['on'] else ({}, {})
    out += ['spr%d %s/%s' % (i, p.get(i), q.get(i)) for i in range(32) if p.get(i) != q.get(i)
            and not (i == 0 and a['sat'].startswith(SPILL))]
    w = [i for i in range(768) if a['nt'][i] != b['nt'][i] and not smeared]
    # O original redesenha o labirinto antes de apagar o ultimo pontinho, que fica na tela
    if len(w) == 1 and 9 <= a['RP'] <= 13 and (a['nt'][w[0]], b['nt'][w[0]]) == (46, 32):
        w = []
    if w:
        out.append('tela: %d tiles, ex. %s' % (len(w), [(i % 32, i // 32, a['nt'][i], b['nt'][i]) for i in w[:4]]))
    out += ['cor%d %02x/%02x' % (i, a['ct'][i], b['ct'][i]) for i in range(32) if a['ct'][i] != b['ct'][i]]
    return out


DIRS = (UP, DOWN, LEFT, RIGHT, UP, DOWN, LEFT, RIGHT, UP | LEFT, UP | RIGHT, DOWN | LEFT, DOWN | RIGHT, 0)
KINDS = ('passeio', 'salas', 'porta', 'pontinhos', 'vitoria', 'passeio', 'salas', 'inicio')


def walk(r, keys, t, end, steps=(2, 5, 10, 20, 40)):
    while t < end:
        k = r.choice(DIRS)
        if r.random() < .06:
            k |= SPACE
        keys[t] = k
        t += r.choice(steps)


def scenario(seed, ticks):
    """Cenario sorteado pela semente; o tipo segue KINDS."""
    r = random.Random(seed)
    kind = KINDS[seed % len(KINDS)]
    game = (1, 2, 4)[seed // len(KINDS) % 3]
    keys, pokes = {}, {}
    walk(r, keys, 1, ticks)

    def bring(first, step):     # poe um objeto na sala do jogador
        for t in range(first, ticks, step):
            pokes.setdefault(t, []).extend(near(r.randrange(0, 11), 8 * r.randrange(3, 16), 8 * r.randrange(4, 18)))

    def near(o, x, y):
        return [(o, 'room', 'RP'), (o, 'x', x), (o, 'y', y)]

    if kind == 'inicio':
        game = 0
    elif kind == 'passeio':
        bring(60, 150)
    elif kind == 'salas':       # muda de sala e sai por uma borda, o que mostra a sala vizinha
        # (os labirintos invisiveis so a pe, a partir da vizinha)
        start = sorted(set(range({1: 13, 2: 31, 4: 32}[game])) - dark_rooms(game))
        for t in range(20, ticks, 45):
            key, x, y = r.choice(((UP, 76, 0), (DOWN, 76, 180), (LEFT, 0, 88), (RIGHT, 160, 88)))
            pokes[t] = [('RP', r.choice(start)), ('XP', x), ('YP', y)]
            keys[t] = keys[t + 1] = key
        bring(50, 130)
    elif kind == 'porta':       # abre o castelo, entra e sai carregando a chave
        game = 1 + seed // len(KINDS) % 2
        pokes[5] = near(0, 76, 136)
        keys.update({t: UP for t in range(1, 60)})
        keys.update({t: DOWN for t in range(60, 130)})
        bring(200, 150)
    elif kind == 'pontinhos':   # portal escondido do jogo 2, labirinto e dragao gigante
        game = 2
        pokes[2] = near(14, 76, 160)
        walk(r, keys, 4, 300, (10, 20, 40))
        pokes[300] = [('DOTS', 5)]
        for t in range(420, ticks, 90):
            pokes[t] = [('RP', 13), ('XP', 76), ('YP', 0)]
            keys.update({k: UP for k in range(t, t + 30)})
    elif kind == 'vitoria':
        bring(30, 60)
        pokes[150] = [(5, 'room', 0)]
    return dict(game=game, ticks=ticks, keys=keys, pokes=pokes, seed=seed, kind=kind)


def compare(sc, args):
    ref = Side(False).run(sc, args)
    port = Side(True, args.com).run(sc, args, bat_choices(ref))
    rooms = sorted({s['RP'] for s in ref})
    period = lambda s: 1000 * (s[-1]['t'] - s[0]['t']) / (len(s) - 1)
    print('%s, jogo %d, semente %s: %d passos, salas %s; ms/passo: original %.1f, porte %.1f'
          % (sc['kind'], sc['game'], sc['seed'], len(ref) - 1, rooms, period(ref), period(port)))
    dark = dark_rooms(sc['game'])
    # Nos labirintos invisiveis o original so redesenha a borda da area visivel: quando um dragao
    # engole o jogador (ou o morcego o carrega) ele salta mais de um tile, e a tela fica com
    # sobras ate a proxima troca de sala. O porte redesenha tudo.
    smeared = False
    for n, (a, b) in enumerate(zip(ref, port)):
        if n and a['RP'] != ref[n - 1]['RP']:
            smeared = False
        elif n and a['RP'] in dark and swallowed(a):
            smeared = True
        d = diff(a, b, smeared)
        if d and n and ref[n - 1]['YP'] > 192:
            # O dragao que o morcego carrega leva o jogador para baixo da tela, e la o TILE() do
            # original le a tabela de sprites como se fosse o mapa. O porte considera vazio.
            print('  igual ate o passo %d (depois, o original le fora da tela)' % (n - 1))
            return True
        if d:
            print('  DIFERENTE no passo %d (original/porte): %s' % (n, '; '.join(d[:12])))
            if args.show:
                for k in range(max(0, n - 3), n + 2):
                    print('   ', k, [(s[k]['RP'], s[k]['XP'], s[k]['YP']) for s in (ref, port)],
                          'tecla', sc['keys'].get(k), 'poke', sc['pokes'].get(k))
                    for s in (ref, port):
                        print('        ', {i: tuple(o.values())[:4] for i, o in enumerate(s[k]['obj']) if i in (3, 4, 7, 8, 9, 10)})
            return False
    print('  igual')
    return True


def captured(job):
    text = io.StringIO()
    with contextlib.redirect_stdout(text):
        same = compare(*job)
    return same, text.getvalue()


def main():
    p = argparse.ArgumentParser()
    p.add_argument('--machine', default='Gradiente_Expert_GPC-1')
    p.add_argument('--port-machine', help='maquina do porte, se for outra')
    p.add_argument('--com', action='store_true', help='testa dist/ADVENT.COM')
    p.add_argument('--ext', action='append', default=[], help='extensao do openMSX para o .COM')
    p.add_argument('--openmsx', default='openmsx')
    p.add_argument('--ticks', type=int, default=700)
    p.add_argument('--seeds', default='0-47')
    p.add_argument('--jobs', type=int, default=max(1, (os.cpu_count() or 2) // 2))
    p.add_argument('--show', action='store_true')
    args = p.parse_args()
    a, _, b = args.seeds.partition('-')
    jobs = [(scenario(s, args.ticks), args) for s in range(int(a), int(b or a) + 1)]
    ok = []
    with multiprocessing.Pool(args.jobs) as pool:
        for same, text in pool.imap(captured, jobs):
            print(text, end='', flush=True)
            ok.append(same)
    print('%d de %d cenarios iguais' % (sum(ok), len(ok)))
    raise SystemExit(0 if all(ok) else 1)


if __name__ == '__main__':
    main()
