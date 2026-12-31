#!/usr/bin/env python3
"""dist/ADVENT.COM em tres MSX emulados, com o BIOS UNAPI do SM-X e um modulo WiFi simulado.

Usa os testes de rede do MSXgl (tools/nettest), sem escrever neles. Roda em tempo real.
Precisa de PICOVERSE (clone do firmware yamanooto-rede) e do ESP8266.rom.

uso: PICOVERSE=PASTA rede_unapi.py --bios ESP8266.rom [--test partida|queda|sozinho] [--machines A,B,C]
                                   [--net good|lan|mixed|bad] [--photos PASTA]
"""
import argparse, os, re, struct, sys, tempfile, time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
MSXGL = Path(os.environ.get('MSXGL_ROOT', Path.home() / 'Documentos/MSXgl-rede'))
sys.dont_write_bytecode = True
sys.path.insert(0, str(MSXGL / 'tools/nettest'))
import base
import test_openmsx as emu
import test_party as party

COM = HERE.parent / 'dist/ADVENT.COM'
SYM = {n: int(v, 16) for v, n in re.findall(r'\s([0-9A-F]{8})\s+(_\w+)', (HERE.parent / 'out/dos/adventure.map').read_text())}
MACHINES = {'msx1': 'Gradiente_Expert_GPC-1:dos2:nextor_ram', 'msx2': 'Philips_NMS_8245:dos2:msxdos2_ram',
            'msx2p': 'Panasonic_FS-A1WX:dos2:msxdos2_ram', 'tr': 'Panasonic_FS-A1ST:dos2'}
PLAYER, OBJ, CUP = 24, 13, 5
HOOK = 'list [w 0xFD9F] [w 0xFDA1] [w 0xFC4A] [debug read memory 0xF3DB]'
bad = []


sys.path.insert(0, str(Path(__file__).resolve().parent))
import painel


def check(name, ok, detail=''):
    print('  %-56s %s %s' % (name, 'ok' if ok else 'FALHOU', '' if ok else detail), flush=True)
    if not ok:
        bad.append(name)


def screen(m):
    """O texto dos menus, de letras de 4x7."""
    def vram(a, n):
        return bytes.fromhex(m.tcl('binary scan [debug read_block VRAM %d %d] H* h; set h' % (a, n)))
    return painel.Text('\n'.join(painel.menu(vram(0x1800, 768), vram(0, 2048))))


class Party:
    def __init__(self, args):
        self.args, names = args, args.machines.split(',')
        self.w = emu.World([True] * len(names))
        self.w.loss, self.w.repeat, self.w.delay = party.NETWORKS[args.net]
        self.apart, out = set(), self.w.udp_out

        def udp_out(m):
            out(m)
            cut = {o.ip for o in self.apart}
            self.w.air = [p for p in self.w.air if p[1] not in self.apart and p[2][:4] not in cut]
        self.w.udp_out = udp_out
        self.m = list(self.w.m)
        self.folder = Path(tempfile.mkdtemp(dir=base._dir))
        a = argparse.Namespace(bios=args.bios, dos=MSXGL / 'tools/build/DOS', delay=1, program=COM, extra=None, redirect='', rom='ROM_32K')
        with ThreadPoolExecutor(3) as ex:
            list(ex.map(lambda i: self.boot(i, names[i], a), range(len(names))))
        self.turbo = [m.turbo for m in self.m]

    def boot(self, i, name, a):
        m, d = self.m[i], self.folder / str(i)
        d.mkdir()
        m.boot(self.w, *MACHINES[name].split(':'), d, a)
        m.name = name
        m.screen = lambda: screen(m)
        m.turbo = turbo(m)
        m.tcl('set throttle off')
        t = time.time()
        while 'NETWORK GAME' not in m.screen():
            if time.time() - t > 40:
                raise SystemExit('%s nao chegou ao menu:\n%s\n%s' % (name, m.screen(), m.text()))
            m.no_date()
            m.tcl('keymatrixdown 8 1; after time .2 {keymatrixup 8 1}')
            time.sleep(.3)
        m.tcl('set throttle on')
        if self.args.clock:
            m.tcl('set z80_freq_locked false; set z80_freq %d' % (self.args.clock * 1e6))
        m.hook = m.tcl(HOOK)
        m.type('\\x1f'); m.type('\\r')
        self.until('rede em ' + name, lambda: 'YOUR NAME' in m.screen(), 15)

    def until(self, what, cond, s=10):
        end = time.time() + s
        while not cond():
            if time.time() > end:
                self.photo('falha')
                raise SystemExit('FALHOU: %s\n' % what + '\n'.join('--- %s\n%s' % (m.name, '\n'.join(l for l in m.screen().split('\n') if l.strip())) for m in self.m if hasattr(m, 'name')))
            time.sleep(.1)

    def soon(self, cond, s=4):
        end = time.time() + s
        while time.time() < end:
            if cond():
                return True
            time.sleep(.1)
        return cond()

    def photo(self, name):
        if self.args.photos:
            self.args.photos.mkdir(parents=True, exist_ok=True)
            for i, m in enumerate(self.m):
                m.tcl('screenshot -raw "%s/%s%d.png"' % (self.args.photos.resolve(), name, i))

    def read(self, m, a, n):
        for _ in range(20):         # as vezes o BIOS esta com outro slot na pagina 3
            r = m.tcl('binary scan [debug read_block memory %d %d] H* h; set h' % (a, n))
            if r != 'ff' * n:
                break
        return bytes.fromhex(r)

    def write(self, m, a, b):
        m.tcl('; '.join('debug write memory %d %d' % (a + i, v) for i, v in enumerate(b)))

    def player(self, m, s):
        b = self.read(m, SYM['_g_Players'] + PLAYER * s, 13)
        return dict(zip(('flags', 'room', 'x', 'y', 'held', 'epoch', 'cup', 'medals', 'kills', 'dragons', 'wait'), struct.unpack('<BBhhbBBBBBB', b)))

    def put(self, slot, room, x, y):
        """O dono muda o jogador de lugar. Tudo numa ordem so: o jogo nao anda no meio."""
        h = self.m[0]
        self.write(h, SYM['_g_Players'] + PLAYER * slot + 1, struct.pack('<BhhbB', room, x, y, -1, (self.player(h, slot)['epoch'] + 1) & 255))

    def panel(self, m):
        def vram(a, n):
            return bytes.fromhex(m.tcl('binary scan [debug read_block VRAM %d %d] H* h; set h' % (a, n)))
        return painel.read(vram(0x1800, 768), vram(0, 2048))

    def said(self, words, ms=None):
        return self.soon(lambda: all(words in painel.log(self.panel(m)) for m in ms or self.m), 8)

    def key(self, m, mask, s):
        m.tcl('keymatrixdown 8 %d; after time %g {keymatrixup 8 %d}' % (mask, s, mask))
        time.sleep(s + .4)

    def create(self):
        for m, n in zip(self.m, ('ANA', 'BIA', 'CAIO')):
            m.type(n + '\\r', .3)
        h = self.m[0]
        self.until('menu da rede', lambda: all('JOIN ROOM' in m.screen() for m in self.m))
        h.type('\\r', .5); h.type('SALA 1\\r', .4); h.type('\\r', .3)
        self.until('sala criada', lambda: 'ENTER: START' in h.screen())
        for m, n in zip(self.m[1:], ('BIA', 'CAIO')):
            self.join(m, n)

    def join(self, m, name, there='WAITING FOR THE HOST'):
        m.type('\\x1f', .2); m.type('\\r', .3)
        self.until('sala na lista', lambda: 'SALA 1' in m.screen(), 15)
        if name == 'BIA':
            self.photo('lista')
        m.type('\\r', .3)
        self.until(name + ' entrou', lambda: there in m.screen(), 10)

    def start(self):
        self.until('os tres na sala', lambda: all(n in m.screen() for m in self.m for n in ('ANA', 'BIA', 'CAIO')[:len(self.m)]))
        self.photo('sala')
        check('na sala, a ordem de chegada, ainda sem castelos', all(max(m.screen().find(n) for n in ('YELLOW', 'WHITE', 'BLACK')) < 0
              and [m.screen().index(n) for n in ('ANA', 'BIA', 'CAIO')[:len(self.m)]] == sorted(m.screen().index(n) for n in ('ANA', 'BIA', 'CAIO')[:len(self.m)]) for m in self.m), [m.screen() for m in self.m])
        self.m[0].type('\\r')
        self.until('partida', lambda: all('TIME' in self.panel(m)[0] for m in self.m))
        code = COM.read_bytes()
        for m, f in zip(self.m, ('_World_Step', '_Panel_Update', '_Panel_Update')):
            a = SYM[f]
            m.tcl('proc rd4 {a} {binary scan [debug read_block memory $a 4] H* h; return $h}; set ::C 0; debug set_bp %d {[rd4 %d] eq "%s"} {incr ::C}' % (a, a, code[a - 256:a - 252].hex()))
            a = SYM['_Video_Flush']
            m.tcl('set ::V 0; debug set_bp %d {[rd4 %d] eq "%s"} {incr ::V}' % (a, a, code[a - 256:a - 252].hex()))
        time.sleep(1)
        self.find()

    def find(self):
        """A cor de cada maquina, sorteada: a linha do painel em que esta o nome"""
        rows = self.panel(self.m[0])[3:6]
        self.at = [next(i for i, r in enumerate(rows) if n in r) for n in ('ANA', 'BIA', 'CAIO')[:len(self.m)]]
        print('    castelos: ' + ', '.join('%s %s' % (n, ('amarelo', 'branco', 'preto')[i]) for n, i in zip(('ANA', 'BIA', 'CAIO'), self.at)))

    def rate(self, s=4):
        now = lambda: [(int(m.tcl('set ::C')), float(m.tcl('machine_info time')), int(m.tcl('set ::V'))) for m in self.m]
        a = now(); time.sleep(s); b = now()
        return ['%s %.1f (%.0f imagens)' % (m.name, (y[0] - x[0]) / (y[1] - x[1]), (y[2] - x[2]) / (y[1] - x[1])) for m, x, y in zip(self.m, a, b)]

    def close(self):
        for m in self.m:
            if 'p' in m.__dict__:
                m.p.terminate()


def turbo(m):
    """None = a maquina nao tem"""
    if m.name == 'tr':
        return m.tcl('get_active_cpu') == 'r800'
    if m.name == 'msx2p':
        return int(m.tcl('debug write ioports 0x40 8; set t [debug read ioports 0x41]; debug write ioports 0x40 0; set t')) & 1 == 0


def t_partida(s):
    h, b, c = s.m
    s.create(); s.start()
    ana, bia, _ = s.at
    check('cada um no seu castelo, visto pelos tres', s.soon(lambda: all([s.player(m, i)['room'] for i in range(3)] == [1, 22, 6] for m in s.m)))
    mine = lambda m: struct.unpack('b', s.read(m, SYM['_g_PlayerRoom'], 1))[0]
    check('e cada MSX esta no da sua cor', all(mine(m) == [1, 22, 6][i] for m, i in zip(s.m, s.at)), ([mine(m) for m in s.m], s.at))
    print('    passos/s:', ', '.join(s.rate()))
    check('turbo ligado onde existe', all(turbo(m) in (None, True) for m in s.m), [(m.name, turbo(m)) for m in s.m])
    print('    turbo:', ', '.join('%s %s' % (m.name, turbo(m)) for m in s.m))
    s.key(b, 0x10, .5)
    x = s.player(h, bia)['x']
    check('convidado anda, visto pelos outros', x < 76 and s.soon(lambda: s.player(c, bia)['x'] == x == s.player(b, bia)['x']), x)
    b.type('\\x09', .3); b.type('oi gente\\r', .5)
    check('conversa', s.said('BIA:OI GENTE'), s.panel(c))
    # a taca na mao da BIA, dentro do castelo dela
    s.write(h, SYM['_g_Objects'] + OBJ * CUP + 6, [(0, 27, 7)[bia]])
    check('ponto da taca nos tres placares', s.soon(lambda: all(s.player(m, bia)['cup'] == 1 for m in s.m)))
    check('mensagem da taca', s.said('BIA SCORES!'), s.panel(c))
    # dragoes na sala da BIA e do dono: a cena mais pesada
    s.put(ana, 4, 20, 150); s.put(bia, 4, 76, 90)
    time.sleep(.5)
    s.write(h, SYM['_g_DragonTimer'], bytes(6))
    for i, (x, y) in enumerate(((10, 20), (140, 20), (76, 150))):
        s.write(h, SYM['_g_Objects'] + OBJ * (7 + i), struct.pack('<hhhb', x, y, 0, 4))
    time.sleep(.5); s.photo('dragoes')
    print('    passos/s com 3 dragoes:', ', '.join(s.rate(3)))
    check('mensagem dos dragoes', s.said('DRAGONS HUNT TOGETHER'), s.panel(c))
    s.write(h, SYM['_g_TimeLeft'], [9, 0])
    def counting(m):
        sat = 0x1E00 if s.read(m, SYM['_g_IsMSX2'], 1)[0] else 0x1B00
        r = m.tcl('binary scan [debug read_block VRAM %d 4] H* h; set h' % (sat + 13 * 4))
        y, x, digit = bytes.fromhex(r)[:3]
        return (y, x) == (24, 74) and 44 <= digit >> 2 < 54
    check('contagem do fim sobre o jogo', s.soon(lambda: all(counting(m) for m in s.m)))
    s.photo('contagem')
    s.write(h, SYM['_g_TimeLeft'], [2, 0])
    s.until('fim nos tres', lambda: all('TIME IS UP' in m.screen() for m in s.m), 12)
    time.sleep(1); s.photo('fim')
    lines = [[l for l in m.screen().split('\n')[5:16]] for m in s.m]
    check('mesmo resultado', lines[0] == lines[1] == lines[2], lines)
    # de volta ate o DOS
    for m in s.m:
        m.type('\\r', .3)
    s.until('menu da rede', lambda: all('YOUR NAME' in m.screen() for m in s.m))
    leave(s)


def leave(s):
    for m in s.m:
        m.type('\\x1b', .5)
    s.until('titulo', lambda: all('YOUR NAME' not in m.screen() for m in s.m))
    time.sleep(1.5)
    for m in s.m:
        m.tcl('keymatrixdown 7 4; after time .3 {keymatrixup 7 4}')
    s.until('MSX-DOS', lambda: all(m.tcl('debug read memory 0xFCAF') in '01' for m in s.m), 12)
    time.sleep(1.5)
    for m in s.m:
        m.tcl('type_via_keybuf "dir /w\\r"')
    check('volta ao MSX-DOS, que responde', s.soon(lambda: all('free' in m.text().lower() for m in s.m), 12), [m.text()[-200:] for m in s.m])
    check('o turbo volta ao que era', [turbo(m) for m in s.m] == s.turbo, ([turbo(m) for m in s.m], s.turbo))
    after = [m.tcl(HOOK).split()[:2] for m in s.m]
    game = SYM['_Sound_Hook']
    check('a interrupcao nao aponta mais para o jogo', all(int(a[0]) >> 8 != game & 255 or int(a[1]) & 255 != game >> 8 for a in after), after)


def t_queda(s):
    h, b, c = s.m
    s.create(); s.start()
    caio = s.at[2]
    s.write(h, SYM['_g_Players'] + PLAYER * caio + 8, [3])
    s.apart.add(c)
    check('sem rede por 3 s: os outros sabem', s.said('CAIO LEFT', [h, b]), s.panel(h))
    s.apart.clear()
    check('a rede volta, e o jogador tambem', s.said('CAIO IS BACK', [h, b]), s.panel(h))
    check('com o placar que tinha', s.soon(lambda: s.player(c, caio)['cup'] == 3 and s.player(c, caio)['flags'] & 3 == 3), s.player(c, caio))
    c.type('\\x1b', .4); c.type('y', .5)
    s.until('CAIO saiu', lambda: 'YOUR NAME' in c.screen())
    c.type('\\r', .3); c.type('\\x1f', .2); c.type('\\r', .3)
    s.until('a sala continua na lista', lambda: 'SALA 1' in c.screen(), 15)
    c.type('\\r')
    check('quem sai de proposito nao volta', s.soon(lambda: 'COULD NOT JOIN' in c.screen(), 10), c.screen())
    s.apart.add(h)
    s.until('dono perdido', lambda: 'THE HOST LEFT' in b.screen(), 14)
    check('dono sem rede: a partida acaba para o convidado', True)


def t_sozinho(s):
    """Uma maquina: cria a sala, joga so, sai pelo ESC."""
    s.create(); s.start()
    print('    passos/s:', ', '.join(s.rate()))
    h = s.m[0]
    check('sem robos', [s.player(h, i)['flags'] & 1 for i in range(3)] == [int(i == s.at[0]) for i in range(3)])
    h.type('\\x1b', .4); h.type('y', .5)
    s.until('menu da rede', lambda: 'YOUR NAME' in h.screen())
    leave(s)


def t_perfil(s):
    """Onde o dono da sala gasta o passo: amostras do PC."""
    import bisect, collections
    s.create(); s.start()
    h = s.m[0]
    # funcoes estaticas: so no .sym de cada modulo, relativas a uma funcao global dele
    names = []
    for f in (HERE.parent / 'out/dos').glob('*.sym'):
        rel = re.findall(r'^\s*(\d+) (_\w+)\s+([0-9A-F]{8}) (G?)R', f.read_text(errors='replace'), re.M)
        for area in {r[0] for r in rel}:
            here = [(n, int(a, 16)) for k, n, a, _ in rel if k == area]
            base_ = [SYM[n] - a for n, a in here if n in SYM and 0x100 <= SYM[n] < 0xB6D6]
            if base_:
                names += [(base_[0] + a, f.stem + ':' + n) for n, a in here if not n.startswith('___')]
    names.sort()
    keys = [a for a, _ in names]
    code = COM.read_bytes()
    print('    passos/s:', ', '.join(s.rate()))
    h.tcl('set ::P {}; proc samp {} { append ::P [format %04X [reg PC]][expr {[pc_in_slot 0 X] ? 0 : [pc_in_slot 1 X] ? 1 : 2}]; after time 0.000311 samp }; samp')
    time.sleep(6)
    p = h.tcl('set ::P'); c = collections.Counter()
    for i in range(0, len(p) - 4, 5):
        a, slot = int(p[i:i + 4], 16), p[i + 4]
        if slot == '1' and 0x4000 <= a < 0x8000:
            c['ROM da rede'] += 1
        elif slot == '0':
            c['BIOS'] += 1
        else:
            c[names[bisect.bisect(keys, a) - 1][1] if 0x100 <= a < 0xB6D6 else 'DOS e pagina 3'] += 1
    t = sum(c.values())
    print('    ' + ' '.join('%s=%.1f%%' % (n, 100 * v / t) for n, v in c.most_common(45)))


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--bios', type=Path, required=True)
    p.add_argument('--test', default='partida', choices=[n[2:] for n in globals() if n.startswith('t_')])
    p.add_argument('--machines', default='msx2,msx2p,msx1')
    p.add_argument('--net', default='good')
    p.add_argument('--photos', type=Path)
    p.add_argument('--clock', type=float, help='MHz do Z80, a partir do menu (SM-X: 8.055)')
    args = p.parse_args()
    base.build()
    s = None
    try:
        s = Party(args)
        print('todos na rede', flush=True)
        globals()['t_' + args.test](s)
    finally:
        if s:
            s.close()
        base.clean()
    print('FALHAS: ' + ', '.join(bad) if bad else 'tudo certo')
    sys.exit(bool(bad))


if __name__ == '__main__':
    main()
