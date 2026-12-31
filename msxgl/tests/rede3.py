#!/usr/bin/env python3
"""Partida em rede com tres MSX emulados, passando os pacotes do link_stub.c.

Os tres openMSX andam juntos, quadro a quadro, ligados a este programa, que faz o papel da rede:
salas, estados (que podem atrasar e se perder) e mensagens (em ordem). Depois monta situacoes na
memoria e confere as regras.

uso: rede3.py [--machines M,M,M] [--ext E] [--delay Q] [--loss P] [--only nome]  (sozinhos: dono, treino) [--shots DIR]
"""
import argparse, os, random, re, shutil, socket, struct, subprocess, sys, tempfile, collections

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import painel
COM = os.path.join(HERE, '..', 'out', 'stub', 'ADVENT.COM')      # build.sh stub
MAP = os.path.join(HERE, '..', 'out', 'stub', 'adventure.map')
DOS_FILES = os.path.join(os.environ.get('MSXGL_ROOT', os.path.expanduser('~/Documentos/MSXgl-djogopatrao')),
                         'tools', 'build', 'DOS')
SYM = {n: int(v, 16) for v, n in re.findall(r'\s([0-9A-F]{8})\s+(_\w+)', open(MAP).read())}
TX_LIST, TX_CREATE, TX_JOIN, TX_START, TX_LEAVE, TX_STATE, TX_MSG = range(1, 8)
RX_ROOMS, RX_JOINED, RX_REFUSED, RX_PLAYERS, RX_STARTED, RX_CLOSED, RX_STATE, RX_MSG = range(1, 9)
OBJ, PLAYER, NAME = 13, 24, 10
ALIVE, PULLED, PROTECT = 2, 4, 8
KEY, SWORD, MAGNET, BRIDGE, CUP, DRAGON, BAT, DOOR = 0, 3, 4, 6, 5, 7, 10, 11

TCL = r'''
set mute on
set throttle off
set sock [socket 127.0.0.1 $::env(PORT)]
fconfigure $sock -buffering line -translation lf
puts $sock "HELLO $::env(WHO)"
proc rd {a k} { binary scan [debug read_block memory $a $k] H* h; return $h }
proc vr {a k} { binary scan [debug read_block VRAM $a $k] H* h; return $h }
proc wr {a h} { foreach b [regexp -all -inline .. $h] { debug write memory $a 0x$b; incr a } }
proc frame {} {
  global sock
  puts $sock F
  while {1} {
    if {[gets $sock l] < 0} { exit }
    if {$l eq "go"} break
    if {[catch {eval $l} r]} { set r "ERR $r" }
    puts $sock $r
  }
  after time 0.0166667 frame
}
after time 0.0166667 frame
'''


def text(s, n):
    return s.encode()[:n - 1].ljust(n, b'\0')


COM_BYTES = open(COM, 'rb').read()


class Machine:
    def __init__(self, i, name, tmp, port, args):
        self.i, d = i, os.path.join(tmp, str(i))
        os.makedirs(os.path.join(d, 'disk'))
        for f in ('MSXDOS.SYS', 'COMMAND.COM', 'MSXDOS2.SYS', 'COMMAND2.COM'):
            shutil.copy(os.path.join(DOS_FILES, f), os.path.join(d, 'disk'))
        shutil.copy(COM, os.path.join(d, 'disk'))
        open(os.path.join(d, 'disk', 'AUTOEXEC.BAT'), 'w').write('ADVENT\r\n')
        open(os.path.join(d, 't.tcl'), 'w').write(('' if args.shots else 'set renderer none\n') + TCL)
        open(os.path.join(d, 's.xml'), 'w').write("<!DOCTYPE settings SYSTEM 'settings.dtd'>\n<settings><settings/></settings>\n")
        env = dict(os.environ, PORT=str(port), WHO=str(i), SDL_VIDEODRIVER='offscreen')
        ext = [a for e in args.ext for a in ('-ext', e)]
        self.proc = subprocess.Popen(['openmsx', '-setting', d + '/s.xml', '-machine', name, *ext, '-diska', d + '/disk',
                                      '-script', d + '/t.tcl'], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        self.up = self.marked = self.open = False
        self.loaded = 0
        self.pending = collections.deque()      # (quadro, pacote)
        self.lost = 0

    def attach(self, f):
        self.f = f

    def tcl(self, cmd):
        self.f.write(cmd + '\n'); self.f.flush()
        r = self.f.readline().rstrip('\n')
        if r.startswith('ERR'):
            raise SystemExit('tcl: %s: %s' % (cmd[:80], r))
        return r

    def read(self, a, n):
        return bytes.fromhex(self.tcl('rd %d %d' % (a, n)))

    def write(self, a, b):
        self.tcl('wr %d %s' % (a, bytes(b).hex()))

    def visible(self):
        """FALSE se neste instante o BIOS esta com outro slot na pagina 3."""
        return self.read(SYM['_g_BoxPresent'], 1) == b'\x5A'

    def screen(self):
        return painel.menu(bytes.fromhex(self.tcl('vr 0x1800 768')), bytes.fromhex(self.tcl('vr 0 2048')))

    def panel(self):
        return painel.read(bytes.fromhex(self.tcl('vr 0x1800 768')), bytes.fromhex(self.tcl('vr 0 2048')))

    # o jogador deste MSX
    def me(self):
        return struct.unpack('<Bhh', self.read(SYM['_g_PlayerRoom'], 5))

    def put(self, room, x, y):
        """O dono da sala muda o jogador de lugar, como ao renascer."""
        h, a = self.net.m[0], SYM['_g_Players'] + PLAYER * self.i
        for _ in range(5):          # a escrita pode cair no meio de um passo do dono
            epoch = h.read(a + 7, 1)[0]
            h.write(a + 7, [(epoch + 1) & 255])
            h.write(a + 1, struct.pack('<Bhh', room, x, y))
            if soon(self.net, lambda: self.me() == (room, x, y)):
                break
        else:
            raise SystemExit('FALHOU: mudar de lugar')
        self.net.run(6)

    # copia do mundo neste MSX
    def player(self, s):
        b = self.read(SYM['_g_Players'] + PLAYER * s, PLAYER)
        d = dict(zip(('flags', 'room', 'x', 'y', 'held', 'epoch', 'cup', 'medals', 'kills', 'dragons', 'wait'),
                     struct.unpack_from('<BBhhbBBBBBB', b)))
        d['alive'] = bool(d['flags'] & ALIVE)
        return d

    def obj(self, o):
        b = self.read(SYM['_g_Objects'] + OBJ * o, OBJ)
        return dict(zip(('x', 'y', 'attr', 'room', 'vx', 'vy', 'color', 'sprite', 'h', 'w'), struct.unpack('<hhhbbbBBBB', b)))

    def setobj(self, o, room, x, y, attr=None):
        a = SYM['_g_Objects'] + OBJ * o
        self.write(a, struct.pack('<hh', x, y) + (b'' if attr is None else struct.pack('<h', attr)))
        self.write(a + 6, struct.pack('b', room))

    def key(self, row, mask, down):
        self.tcl('keymatrix%s %d %d' % ('down' if down else 'up', row, mask))


class Net:
    """As salas e os tres MSX"""
    def __init__(self, args, tmp):
        srv = socket.socket(); srv.bind(('127.0.0.1', 0)); srv.listen(3)
        srv.settimeout(15)
        self.args, self.now, self.rnd = args, 0, random.Random(1)
        self.rooms, self.where = {}, {}
        names = args.machines.split(',')
        self.m = [Machine(i, names[i % len(names)], tmp, srv.getsockname()[1], args) for i in range(3)]
        for _ in range(3):
            c, _a = srv.accept()
            c.settimeout(15)
            f = c.makefile('rw')
            self.m[int(f.readline().split()[1])].attach(f)
        for m in self.m:
            m.net = self
            assert m.f.readline() == 'F\n'
        self.code = open(COM, 'rb').read()[SYM['_Sound_Hook'] - 0x100:][:8]

    def post(self, m, kind, data, delay=None):
        m.pending.append((self.now + (1 if delay is None else delay), bytes([len(data), kind]) + bytes(data)))

    def members(self, room):
        for p in room['p']:
            if p is not None:
                yield p

    def players(self, room):
        data = bytes([sum(1 << i for i, p in enumerate(room['p']) if p is not None)])
        for i in range(3):
            data += room['names'][i] if room['p'][i] is not None else bytes(NAME)
        for p in self.members(room):
            self.post(self.m[p], RX_PLAYERS, data)

    def leave(self, m):
        room = self.where.pop(m.i, None)
        if not room:
            return
        slot = room['p'].index(m.i)
        room['p'][slot] = None
        if slot == room['host']:
            for p in list(self.members(room)):
                self.post(self.m[p], RX_CLOSED, b'')
                self.where.pop(p)
            self.rooms.pop(room['id'])
        else:
            self.players(room)

    def join(self, m, room, name):
        slot = room['host'] if room['p'] == [None] * 3 else room['p'].index(None)
        room['p'][slot], room['names'][slot] = m.i, name
        self.where[m.i] = room
        self.post(m, RX_JOINED, [slot, room['minutes'], slot == room['host']])
        self.players(room)
        if room['on']:
            self.post(m, RX_STARTED, b'')

    def packet(self, m, kind, d):
        room = self.where.get(m.i)
        if kind == TX_LIST:
            self.post(m, RX_ROOMS, [0])
            for i, r in enumerate(self.rooms.values()):
                n = 3 - r['p'].count(None)
                self.post(m, RX_ROOMS, bytes([i + 1, r['id'], n, r['minutes']]) + r['name'] + r['names'][r['host']])
        elif kind == TX_CREATE:
            r = dict(id=m.i + 1, minutes=d[0], name=d[1 + NAME:12 + NAME], p=[None] * 3, names=[bytes(NAME)] * 3, on=False, host=self.args.host)
            self.rooms[r['id']] = r
            self.join(m, r, d[1:1 + NAME])
        elif kind == TX_JOIN:
            r = self.rooms.get(d[0])
            if not r or None not in r['p']:
                self.post(m, RX_REFUSED, [0])
            else:
                self.join(m, r, d[1:1 + NAME])
        elif kind == TX_START and room:
            room['on'] = True
            for p in self.members(room):
                self.post(self.m[p], RX_STARTED, b'')
        elif kind == TX_LEAVE:
            self.leave(m)
        elif kind == TX_STATE and room:
            slot = room['p'].index(m.i)
            for p in self.members(room):
                if (p != m.i) and (slot == room['host'] or p == room['p'][room['host']]):
                    if self.rnd.random() * 100 < self.args.loss:
                        self.m[p].lost += 1
                    else:
                        self.post(self.m[p], RX_STATE, bytes([slot]) + d, self.args.delay)
        elif kind == TX_MSG and room:
            slot = room['p'].index(m.i)
            for p in self.members(room):
                self.post(self.m[p], RX_MSG, bytes([slot]) + d, self.args.delay)

    def mailbox(self, m):
        if not m.up:
            # Antes de os dados irem para o segmento, escrever nas variaveis os estragaria
            # (o carregador troca o endereco deste salto logo antes de copiar)
            jump, old = m.read(SYM['_Assets_PutP1'], 3), COM_BYTES[SYM['_Assets_PutP1'] - 0x100:][:3]
            if m.read(SYM['_Sound_Hook'], 8) != self.code or jump[0] != old[0] or jump == old:
                m.loaded = 0
                return
            m.loaded = m.loaded or self.now     # o segmento e escolhido antes da copia, que leva uns 3 quadros
            if self.now < m.loaded + 20:
                return
            m.up = True
        if self.args.practice:
            return
        if m.marked and m.read(SYM['_g_BoxPresent'], 1) == b'\0':
            m.open = True           # passou pelo Link_Init
        m.write(SYM['_g_BoxPresent'], [0x5A])
        m.marked = m.marked or m.visible()
        if not m.open or not m.visible():
            return
        txh, txt, rxh, rxt = m.read(SYM['_g_BoxTxHead'], 4)
        if txh != txt:
            box = m.read(SYM['_g_BoxTx'], 256)
            while txt != txh:
                size, kind = box[txt], box[(txt + 1) & 255]
                if not 1 <= kind <= 7:
                    raise SystemExit('pacote invalido: %d' % kind)
                self.packet(m, kind, bytes(box[(txt + 2 + i) & 255] for i in range(size)))
                txt = (txt + 2 + size) & 255
            m.write(SYM['_g_BoxTxTail'], [txt])
        while m.pending and m.pending[0][0] <= self.now:
            p = m.pending[0][1]
            if 255 - ((rxh - rxt) & 255) < len(p):
                break
            m.pending.popleft()
            k = min(len(p), 256 - rxh)
            m.write(SYM['_g_BoxRx'] + rxh, p[:k])
            if k < len(p):
                m.write(SYM['_g_BoxRx'], p[k:])
            rxh = (rxh + len(p)) & 255
        m.write(SYM['_g_BoxRxHead'], [rxh])

    def run(self, frames):
        self.steps(frames)
        for _ in range(10):         # quem chama vai ler a memoria
            if all(m.visible() for m in self.m if m.open):
                break
            self.steps(1)

    def steps(self, frames):
        for _ in range(frames):
            self.now += 1
            for m in self.m:
                self.mailbox(m)
            for m in self.m:
                m.f.write('go\n'); m.f.flush()
            for m in self.m:
                if m.f.readline() != 'F\n':
                    raise SystemExit('o MSX %d parou' % m.i)

    def until(self, what, cond, limit=600, step=3):
        for _ in range(0, limit, step):
            if cond():
                return
            self.run(step)
        for m in self.m:
            print('--- MSX', m.i, m.me(), 'caixa', list(m.read(SYM['_g_BoxPresent'], 5)), 'espera', len(m.pending), m.pending and m.pending[0][1][:2].hex(),
                  'PC %04X' % int(m.tcl('reg PC')), *m.screen(), sep='\n')
        raise SystemExit('FALHOU: ' + what)

    # Teclas pela matriz: linha, bit
    KEYS = {'\r': (7, 0x80), '\x1b': (7, 0x04), '\t': (7, 0x08), '\b': (7, 0x20), ' ': (8, 0x01),
            'left': (8, 0x10), 'up': (8, 0x20), 'down': (8, 0x40), 'right': (8, 0x80)}

    def press(self, m, k, frames=4):
        if k in self.KEYS:
            r, b = self.KEYS[k]
        elif k.isdigit():
            r, b = int(k) // 8, 1 << (int(k) % 8)
        else:
            n = ord(k.lower()) - 97 + 22
            r, b = n // 8, 1 << (n % 8)
        m.key(r, b, True); self.run(frames); m.key(r, b, False); self.run(frames)

    def type(self, m, s):
        for c in s:
            self.press(m, c)


def check(name, ok, detail=''):
    print('  %-58s %s %s' % (name, 'ok' if ok else 'FALHOU', '' if ok else detail))
    if not ok:
        check.bad.append(name)
check.bad = []


def shot(net, name):
    if net.args.shots:
        for m in net.m:
            m.tcl('screenshot -raw %s/%s%d.png' % (net.args.shots, name, m.i))


def enter(net):
    """Do boot a partida: um cria a sala, dois entram."""
    m = net.m
    ana, bia, caio = (6, 8, 10) if net.args.host == 0 else (10, 6, 8)        # as linhas da sala
    net.until('titulo', lambda: all(x.up for x in m), 4000, 10)
    for x in m:
        for _ in range(20):
            net.press(x, ' ', 6)
            net.run(40)
            if 'NETWORK GAME' in x.screen()[16]:
                break
    net.until('menu', lambda: all('NETWORK GAME' in x.screen()[16] for x in m))
    version = open(os.path.join(os.path.dirname(COM), '../../VERSION')).read().strip()
    check('versao no menu', all('VERSION ' + version in x.screen()[20] for x in m), m[0].screen()[20])
    shot(net, 'menu')
    for x, name in zip(m, ('ANA', 'BIA', 'CAIO')):
        net.run(10)
        net.press(x, 'down'); net.press(x, '\r')
        net.until('nome', lambda: 'YOUR NAME' in x.screen()[6])
        net.run(10)
        net.type(x, name); net.press(x, '\r')
        net.until('criar ou entrar', lambda: 'JOIN ROOM' in x.screen()[12])
        if x is m[0]:
            net.press(x, '\r')
            net.until('nome da sala', lambda: 'ROOM NAME' in x.screen()[6])
            net.run(10)
            net.type(x, 'SALA 1'); net.press(x, '\r')
            net.press(x, 'down'); net.press(x, '\r')
            net.until('sala criada', lambda: 'ANA' in x.screen()[ana])
        else:
            net.press(x, 'down'); net.press(x, '\r')
            net.until('sala na lista', lambda: 'SALA 1' in x.screen()[6])
            net.run(20)
            if x is m[1]:
                shot(net, 'lista')
            net.press(x, '\r')
            net.until('entrou', lambda: name in x.screen()[bia if x is m[1] else caio])
    check('nomes e minutos na sala dos tres', soon(net, lambda: all('ANA' in x.screen()[ana] and 'BIA' in x.screen()[bia] and 'CAIO' in x.screen()[caio]
          and 'MINUTES:  09' in x.screen()[16] for x in m)), m[2].screen())
    shot(net, 'sala')
    net.press(m[0], '\r')
    net.until('partida', lambda: all('TIME' in x.panel()[0] for x in m))
    net.run(30)


def quiet(net):
    """Objetos, dragoes e jogadores em lugares que nao se encontram; a taca longe, porque atrai os dragoes."""
    h = net.m[0]
    for o in range(11):
        h.setobj(o, 17 if o == CUP else 26 if o < 7 else 25, 20 + 12 * o, 20, -1 if 7 <= o < 10 else -30000 if o == BAT else None)
    h.write(SYM['_g_BatHeld'], [255])            # ele pode ja ter pego algo
    h.write(SYM['_g_Idle'], [0, 0])              # senao ele vem buscar a taca ou o ima no meio de um teste
    h.write(SYM['_g_DragonTimer'], struct.pack('<3H', 60000, 60000, 60000))
    if h.i != net.args.host:        # sorteio: a maquina i nao e o jogador i
        return net.run(12)
    for i, (r, x, y) in enumerate(((24, 76, 90), (4, 76, 90), (2, 76, 90))):
        net.m[i].put(r, x, y)
        h.write(SYM['_g_Players'] + PLAYER * i + 6, [255])      # nada nas maos
    net.run(12)


def give(net, s, o, dx=8, dy=0):
    """Poe o objeto nas maos do jogador (-1 = tira)."""
    h, a = net.m[0], SYM['_g_Players'] + PLAYER * s
    h.write(a + 17, struct.pack('<hhb', dx, dy, -1))
    h.write(a + 6, struct.pack('b', o))


def said(net, words):
    """O texto esta no painel dos tres? As linhas quebram entre palavras."""
    here = [m for m in net.m if m.i in (0, 1) or 'TIME' in m.panel()[0]]
    return soon(net, lambda: all(words in painel.log(m.panel()) for m in here))


def soon(net, cond, limit=60):
    """Espera a rede entregar."""
    for _ in range(0, limit, 3):
        if cond():
            return True
        net.run(3)
    return cond()


def same(net, get, msxs=(0, 1, 2)):
    v = [get(net.m[i]) for i in msxs]
    return all(x == v[0] for x in v)


def t_posicoes(net):
    m = net.m
    net.run(10)
    check('os tres veem as mesmas posicoes', soon(net, lambda: same(net, lambda x: [(p['room'], p['x'], p['y']) for p in map(x.player, range(3))])))
    def close():        # o que esta em movimento (na garra do morcego) chega um passo depois
        v = [[x.obj(k) for k in range(1, 10)] for x in m]
        return all(p['room'] == q['room'] and abs(p['x'] - q['x']) <= 8 and abs(p['y'] - q['y']) <= 8 for w in v[1:] for p, q in zip(v[0], w))
    check('e os mesmos objetos', soon(net, close))
    m[1].key(8, 0x80, True); net.run(30); m[1].key(8, 0x80, False); net.run(12)
    x = m[1].me()[1]
    check('convidado anda e os outros veem', x > 90 and soon(net, lambda: all(k.player(1)['x'] == x for k in m)), (x, [k.player(1)['x'] for k in m]))
    m[0].put(4, 100, 90); net.run(15)
    shot(net, 'juntos')


def t_portao(net):
    a, b = net.m[0], net.m[1]
    for x, other in ((a, b), (b, a)):       # um de cada vez: juntos, um barraria o outro
        other.put(4, 40, 90) if other is b else None
        x.put(1, 76, 156); net.run(6)
        x.key(8, 0x20, True); net.run(60); x.key(8, 0x20, False)
    check('dono entra no proprio castelo fechado', a.me()[0] == 0, a.me())
    check('rival nao entra', b.me()[0] == 1, b.me())
    a.key(8, 0x40, True); net.run(60); a.key(8, 0x40, False)
    check('dono sai do proprio castelo fechado', a.me()[0] == 2 or a.me()[0] == 1 and a.me()[2] >= 144, a.me())
    d = a.obj(DOOR)
    net.m[0].setobj(KEY, 1, d['x'], d['y'])
    net.run(20)
    a.put(2, 76, 90)            # senao barra a entrada
    b.put(1, 76, 156); net.run(6)
    b.key(8, 0x20, True); net.run(60); b.key(8, 0x20, False)
    check('com a chave o portao abre para todos', b.me()[0] == 0 and all(x.obj(DOOR)['attr'] & 0x100 for x in net.m), b.me())
    quiet(net)


def t_mapa(net):
    """As camaras dos castelos branco e preto nao tem outra saida, e a sala 8 fica entre a 6 e a 13."""
    a, b = net.m[0], net.m[1]
    def walk(m, row, start, steps=40):
        m.put(*start); net.run(6)
        m.key(8, row, True); net.run(steps); m.key(8, row, False); net.run(6)
        return m.me()
    UP, DOWN, LEFT, RIGHT = 0x20, 0x40, 0x10, 0x80
    for m in (a, b):
        got = walk(m, DOWN, (6, 76, 170))
        check('do castelo preto desce para a sala nova', got[0] == 8, got)
        shot(net, 'sala_nova')
        got = walk(m, DOWN, (8, 76, 170))
        check('e dela para a 13', got[0] == 13, got)
        got = walk(m, UP, (13, 76, 12))
        check('que sobe para ela', got[0] == 8, got)
        got = walk(m, UP, (8, 76, 12))
        check('e dela para o castelo preto', got[0] == 6, got)
        # O labirinto entre a 8 e a 23
        for what, row, start, to in (
                ('direita da 8 fechada', RIGHT, (8, 144, 90), 8), ('esquerda da 8 fechada no alto', LEFT, (8, 12, 40), 8),
                ('esquerda da 8 leva a 17', LEFT, (8, 12, 90), 17), ('e a 17, a 8', RIGHT, (17, 148, 90), 8),
                ('direita da 23 leva a 15', RIGHT, (23, 144, 90), 15), ('e a 15, a 23', LEFT, (15, 8, 90), 23),
                ('direita da 23 fechada no alto', RIGHT, (23, 144, 40), 23),
                ('pelo alto, a 17 leva a 15', RIGHT, (17, 148, 30), 15), ('e a 15, a 17', LEFT, (15, 8, 30), 17),
                ('por baixo, a 17 nao leva a 15', RIGHT, (17, 140, 156), 17), ('nem a 15 a 17', LEFT, (15, 12, 156), 15),
                ('embaixo da 14, a esquerda, desce para a 16', DOWN, (14, 36, 168), 16), ('e a direita tambem', DOWN, (14, 116, 168), 16),
                ('no meio, a 14 e fechada embaixo', DOWN, (14, 76, 166), 14),
                ('a 16 sobe para a 14', UP, (16, 36, 12), 14), ('e pela direita', UP, (16, 116, 12), 14),
                ('a 16 desce para a 17', DOWN, (16, 36, 168), 17), ('que sobe para ela', UP, (17, 36, 12), 16),
                ('a 17 e fechada embaixo', DOWN, (17, 76, 160), 17)):
            got = walk(m, row, start, 20)
            check(what, got[0] == to, got)
        for room, front in ((27, 22), (7, 6)):
            for row, at in ((UP, (76, 24)), (LEFT, (20, 90)), (RIGHT, (136, 90))):
                got = walk(m, row, (room, *at))
                check('camara %d fechada (%d)' % (room, row), got[0] == room, got)
            shot(net, 'camara_%d' % room)
            got = walk(m, DOWN, (room, 76, 170))
            check('camara %d sai para a frente do castelo' % room, got[0] == front, got)
        m.put(4, 40 + 60 * (m is b), 90)
    # O que se carrega segue as mesmas ligacoes
    for room, y, to in ((17, 90, 8), (17, 30, 15)):
        a.setobj(SWORD, 25, 20, 20)
        b.put(room, 140, y)
        a.setobj(KEY, room, 146, y); net.run(6)
        b.key(8, RIGHT, True); net.run(24); b.key(8, RIGHT, False); net.run(12)
        got = b.me(), [x.obj(KEY)['room'] for x in net.m], b.player(1)['held']
        check('a carga passa junto para a %d' % to, got == (b.me(), [to] * 3, KEY) and b.me()[0] == to, got)
        quiet(net)


def t_taca(net):
    h, b = net.m[0], net.m[1]
    old = h.player(1)['cup']
    h.setobj(CUP, 4, 90, 90)
    b.key(8, 0x80, True); net.run(20); b.key(8, 0x80, False); net.run(10)
    check('convidado pega a taca, visto pelos tres', soon(net, lambda: all(x.player(1)['held'] == CUP for x in net.m)), h.player(1))
    check('mensagem da taca', said(net, 'BIA GOT THE TROPHY'), b.panel())
    b.put(27, 76, 150); net.run(15)
    check('ponto por levar ao castelo', soon(net, lambda: all(x.player(1)['cup'] == old + 1 for x in net.m)), h.player(1))
    check('a taca volta para uma sala neutra', h.obj(CUP)['room'] in (2, 3, 4, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 23, 24, 25, 26), h.obj(CUP))
    check('e sai das maos', h.player(1)['held'] == -1)
    quiet(net)


def t_espada(net):
    h, c = net.m[0], net.m[2]
    h.setobj(SWORD, 24, 86, 90); give(net, 0, SWORD)
    c.put(24, 88, 92)
    net.until('morte pela espada', lambda: not c.player(2)['alive'], 60)
    net.run(10)
    check('placar e mensagem da morte', all(x.player(0)['kills'] == 1 for x in net.m) and said(net, 'CAIO KILLED BY ANA'), c.panel())
    t0 = net.now
    shot(net, 'morte')
    check('o painel conta o tempo para renascer', soon(net, lambda: 'CAIO      BACK IN' in c.panel()[5]), c.panel()[:6])
    net.until('renascer', lambda: c.player(2)['alive'], 600)
    s = (net.now - t0) / 60
    net.run(8)
    check('renasce no castelo preto, perto de 5 s (%.1f)' % s, c.me()[0] == 7 and 4 < s < 6, c.me())
    check('protegido ao renascer', bool(c.player(2)['flags'] & PROTECT))
    net.run(150)
    quiet(net)
    h.setobj(SWORD, 24, 88, 90); give(net, 0, SWORD, 12)
    b = net.m[1]
    b.put(24, 58, 90); net.run(12)
    b.key(8, 0x80, True); net.run(60); b.key(8, 0x80, False); net.run(9)
    check('encostar em quem leva a espada, do lado sem ela, nao mata', b.player(1)['alive'] and h.player(0)['held'] == SWORD, b.player(1))
    check('e ele barra a passagem', 60 <= b.me()[1] <= 68, b.me())
    quiet(net)


def t_barra(net):
    """Dois jogadores andando um contra o outro nao trocam de lado; quem esta junto pode sair."""
    h, b = net.m[0], net.m[1]
    seen = []
    for mask, back, x0, y0, x1, y1 in ((0x80, 0x10, 40, 90, 110, 90), (0x40, 0x20, 76, 50, 76, 130)):
        h.put(4, x0, y0); b.put(4, x1, y1); net.run(9)
        h.key(8, mask, True); b.key(8, back, True); net.run(90)
        h.key(8, mask, False); b.key(8, back, False); net.run(60)       # com atraso, o dono ainda corrige
        p, q = h.me(), b.me()
        seen.append((q[1] - p[1], q[2] - p[2]))
    check('andando um contra o outro, param: %s' % seen, 0 < seen[0][0] <= 20 and 0 < seen[1][1] <= 24, seen)
    h.put(4, 76, 90); b.put(4, 76, 90); net.run(9)
    b.key(8, 0x80, True); net.run(30); b.key(8, 0x80, False)
    check('juntos, conseguem se separar', b.me()[1] >= 96, b.me())
    quiet(net)


def t_chave(net):
    """Cada dragao vai atras da sua chave."""
    h, b = net.m[0], net.m[1]
    g = SYM['_g_DragonTimer']
    def dragon(d, room, x, y):
        h.write(g + 2 * d, [0, 0]); h.setobj(DRAGON + d, room, x, y, 0)
    # quem esta longe na mesma sala fica em paz; quem chega perto, nao
    h.put(2, 76, 90); b.put(24, 20, 150)
    h.setobj(KEY, 24, 130, 60); dragon(0, 24, 80, 60)
    net.run(120)
    net.run(60)
    seen = []
    for _ in range(40):
        net.run(8); o = h.obj(DRAGON); seen.append((o['x'] - 118, o['y'] - 48))      # a volta cabe na sala: centro em x 118
    xs, ys = zip(*seen)
    check('o dragao amarelo da voltas em torno da chave amarela: x %d a %d, y %d a %d' % (min(xs), max(xs), min(ys), max(ys)),
          min(xs) < -24 and max(xs) > 24 and min(ys) < -24 and max(ys) > 24 and max(map(abs, xs + ys)) <= 34, seen)
    check('e deixa em paz quem esta longe', o['room'] == 24 and b.player(1)['alive'], (o, b.player(1)))
    b.put(24, 80, 60)
    check('mas come quem chega a 50 pontos da chave', soon(net, lambda: not b.player(1)['alive'], 300), (h.obj(DRAGON), b.me()))
    net.until('renascer', lambda: b.player(1)['alive'], 600)
    net.run(150)        # a protecao
    quiet(net)
    # na mao: o verde persegue quem leva a branca, mesmo com outro mais perto
    h.put(24, 20, 90); b.put(24, 150, 90)
    h.setobj(KEY + 1, 24, 158, 90); give(net, 1, KEY + 1); dragon(1, 24, 60, 90); net.run(12)
    x0 = h.obj(DRAGON + 1)['x']; net.run(30); x1 = h.obj(DRAGON + 1)['x']
    check('quem leva a chave vira a presa', x1 > x0, (x0, x1))
    quiet(net)
    # a sala 25 e vizinha da 24
    h.put(2, 76, 90); b.put(4, 76, 90)
    h.setobj(KEY + 2, 24, 80, 80); dragon(2, 25, 70, 90)
    ok = soon(net, lambda: h.obj(DRAGON + 2)['room'] == 24, 900)
    check('o vermelho vem da sala ao lado pela chave preta', ok, h.obj(DRAGON + 2))
    quiet(net)
    # armadilha: castelo branco aberto, com a chave dentro
    h.put(2, 76, 90); b.put(4, 76, 90)
    attr = h.obj(DOOR + 1)['attr']
    h.setobj(KEY, 27, 60, 100); dragon(0, 22, 70, 90); net.run(60)
    check('nao entra em castelo fechado', attr & 0x100 or h.obj(DRAGON)['room'] != 27, h.obj(DRAGON))
    h.setobj(DOOR + 1, 22, h.obj(DOOR + 1)['x'], h.obj(DOOR + 1)['y'], 27 | 0x100)
    dragon(0, 22, 70, 90); net.run(90)
    check('entra no castelo aberto atras da chave', h.obj(DRAGON)['room'] == 27, h.obj(DRAGON))
    h.setobj(DOOR + 1, 22, h.obj(DOOR + 1)['x'], h.obj(DOOR + 1)['y'], attr)
    quiet(net)


def t_roda(net):
    """Os dragoes guardam a taca, a distancias iguais; da chave, se cansam."""
    import math
    h, b = net.m[0], net.m[1]
    rate = h.read(SYM['_g_StepsPerSecond'], 1)[0]
    b.put(24, 12, 170); h.put(2, 76, 90)
    h.setobj(CUP, 24, 80, 90)
    for k in range(3):          # as tres chaves tambem estao ali: a taca vale mais
        h.setobj(KEY + k, 24, 20 + 60 * k, 30)
    def dragon(d, room, x, y, guard=0):
        h.write(SYM['_g_DragonTimer'] + 2 * d, [0, 0]); h.setobj(DRAGON + d, room, x, y, 0)
        h.write(SYM['_g_GuardTime'] + 2 * d, struct.pack('<H', guard))
    for count in (2, 3):
        for d in range(count):
            dragon(d, 24, 20 + 50 * d, 20)
        net.run(180)
        gaps, dist = [], []
        for n in range(30):
            net.run(5)
            o = [h.obj(DRAGON + d) for d in range(count)]
            v = [(p['x'] - 80, p['y'] - 78) for p in o]
            ang = sorted(math.degrees(math.atan2(y, x)) % 360 for x, y in v)
            gaps += [abs((ang[(i + 1) % count] - ang[i]) % 360 - 360 / count) for i in range(count)]
            dist += [math.hypot(*p) for p in v]
            if n == 10 and count == 3:
                shot(net, 'roda')
        check('%d dragoes em volta da taca: angulos iguais (erro ate %.0f graus), raio %.0f a %.0f' % (count, max(gaps), min(dist), max(dist)),
              max(gaps) < 20 and 24 < min(dist) and max(dist) < 36, (gaps, dist))
    for d in range(3):          # um minuto em volta da taca nao os cansa
        h.write(SYM['_g_GuardTime'] + 2 * d, struct.pack('<H', 59 * rate))
    net.run(240)
    check('da taca nao se cansam', all(h.obj(DRAGON + d)['room'] == 24 for d in range(3)))
    quiet(net)
    b.put(4, 76, 90); h.put(2, 76, 90)
    h.setobj(KEY, 24, 80, 90); dragon(0, 24, 80, 50, 58 * rate)
    net.run(60)
    here = h.obj(DRAGON)
    t0 = net.now; far, back, busy = False, None, 0
    for _ in range(400):
        net.run(6)
        o = h.obj(DRAGON); t = (net.now - t0) / 60
        busy += .1 * (o['attr'] != 0)        # mordendo alguem no caminho, o tempo dele para
        far = far or o['room'] != 24 or abs(o['x'] - 80) > 40 or abs(o['y'] - 78) > 40
        g = struct.unpack('<H', h.read(SYM['_g_GuardTime'], 2))[0]
        if g < 58 * rate:
            back = t - busy; break
    check('depois de um minuto larga a chave (na sala %d em %.0f s, mais %.1f s mordendo)' % (o['room'], back or 0, busy), here['room'] == 24 and far and back and 14 < back < 19, (here, o, back))
    h.setobj(DRAGON, 24, 30, 30, 0); net.run(150)
    o = h.obj(DRAGON)
    check('e 15 s depois ela o atrai de novo', o['room'] == 24 and abs(o['x'] - 80) <= 34 and abs(o['y'] - 78) <= 34, o)
    quiet(net)


def t_cores(net):
    """Os nomes tem a cor do jogador ou do dragao (tela 4)."""
    m = net.m[1]
    if not m.read(SYM['_g_IsMSX2'], 1)[0]:
        return
    net.m[0].write(SYM['_g_DragonTimer'], [30, 0]); net.m[0].setobj(DRAGON, 26, 90, 90, -1)
    said(net, 'YELLOW DRAGON RESPAWNED')
    check('mensagem do dragao', said(net, 'YELLOW DRAGON RESPAWNED'), m.panel())
    net.press(m, '\t'); net.type(m, 'oi'); net.press(m, '\r')
    check('conversa', said(net, 'BIA:OI'), m.panel())
    names, tiles = bytes.fromhex(m.tcl('vr 0x1800 768')), bytes.fromhex(m.tcl('vr 0x2000 2048'))
    colors = lambda y: [tiles[names[y * 32 + x] * 8] >> 4 for x in range(21, 32)]
    p = m.panel()
    y1 = next(y for y in range(8, 21) if 'YELLOW DRAGON' in p[y]); y2 = next(y for y in range(8, 21) if 'BIA:' in p[y])
    check('YELLOW DRAGON em amarelo, o resto em preto', colors(y1)[:7] == [10] * 7 and set(colors(y1)[7:]) == {1}, colors(y1))
    check('BIA em branco, a conversa em preto', colors(y2)[:2] == [15] * 2 and set(colors(y2)[2:]) == {1}, colors(y2))
    m.put(2, 76, 90); net.run(12)
    names, tiles = bytes.fromhex(m.tcl('vr 0x1800 768')), bytes.fromhex(m.tcl('vr 0x2000 2048'))
    check('as cores ficam ao trocar de sala', colors(y1)[:7] == [10] * 7 and colors(y2)[:2] == [15] * 2, (colors(y1), colors(y2)))
    quiet(net)


def t_derruba(net):
    """Encostar na taca que outro leva a derruba."""
    h, b, c = net.m
    c.put(24, 130, 150)
    b.put(4, 60, 90); h.setobj(CUP, 4, 68, 90); give(net, 1, CUP); net.run(9)
    h.put(4, 100, 90)
    h.key(8, 0x10, True)
    ok = soon(net, lambda: h.player(1)['held'] == -1, 90)
    h.key(8, 0x10, False); net.run(12)
    check('encostar na taca do outro a derruba', ok and h.player(1)['alive'] and h.player(0)['alive'], h.player(1))
    check('mensagem', said(net, 'BIA LOST ITEM TO ANA'), h.panel())
    net.run(60)
    o = h.obj(CUP)
    check('ela fica no chao, com ninguem', h.player(0)['held'] == h.player(1)['held'] == -1 and o['room'] == 4, (o, h.player(0), h.player(1)))
    h.key(8, 0x80, True); net.run(30); h.key(8, 0x80, False); net.run(6)
    h.key(8, 0x10, True)
    ok = soon(net, lambda: h.player(0)['held'] == CUP, 90)
    h.key(8, 0x10, False)
    check('quem se afasta e volta a pega', ok, (h.me(), h.obj(CUP)))
    net.run(24)
    check('e por 1 s nao a perde para quem esta ao lado', h.player(0)['held'] == CUP, (h.me(), b.me(), h.obj(CUP)))
    quiet(net)


def t_peso(net):
    """O que se carrega atrasa: a taca mais do que o resto."""
    h, b = net.m[0], net.m[1]
    def walk(o):
        b.put(4, 12, 90)
        if o is not None:
            h.setobj(o, 4, 12, 98); give(net, 1, o, 0, 8)
        net.run(12)
        x0 = b.me()[1]
        n0 = b.read(SYM['_g_Frame'], 1)[0]
        b.key(8, 0x80, True); net.run(90); b.key(8, 0x80, False)
        n = (b.read(SYM['_g_Frame'], 1)[0] - n0) % 60
        net.run(9)
        r = (b.me()[1] - x0) / 4 / n
        assert o is None or h.player(1)['held'] == o, (o, h.player(1), h.obj(o), x0, r)
        give(net, 1, -1)            # senao o quiet o deixaria na mao
        quiet(net)
        return r
    v = {k: walk(o) for k, o in (('nada', None), ('chave', KEY), ('espada', SWORD), ('ponte', BRIDGE), ('taca', CUP))}
    print('    pontos andados por passo, de 1:', {k: round(x, 2) for k, x in v.items()})
    check('a taca pesa mais, e a chave nada', v['taca'] < v['ponte'] <= v['espada'] <= v['nada'] and v['taca'] < v['espada']
          and abs(v['chave'] - v['nada']) < 0.05 and 0.7 <= v['taca'] / v['nada'] <= 0.88, v)


def t_suave(net):
    """Os sprites andam entre um passo e outro."""
    m = net.m[1]
    sat = 0x1E00 if m.read(SYM['_g_IsMSX2'], 1)[0] else 0x1B00
    m.put(4, 40, 90)
    m.key(8, 0x80, True); net.run(12)
    xs = []
    for _ in range(36):
        net.run(1); xs.append(int(m.tcl('vr %d 2' % sat)[2:], 16))
    m.key(8, 0x80, False)
    moves = [b - a for a, b in zip(xs, xs[1:])]
    check('os sprites andam tambem entre os passos (%d de 35 quadros parados)' % moves.count(0),
          max(moves) <= 4 and min(moves) >= 0 and moves.count(0) <= 18, xs)
    quiet(net)


def t_ima(net):
    h, b = net.m[0], net.m[1]
    h.setobj(MAGNET, 24, 84, 90); give(net, 0, MAGNET)
    h.setobj(KEY, 24, 138, 120); b.put(24, 130, 120); net.run(3); give(net, 1, KEY)
    net.run(12)
    x0 = b.me()[1]
    net.run(30)
    check('o ima puxa quem carrega algo', b.me()[1] < x0, (x0, b.me()))
    t0 = net.now
    net.until('o ima solta o objeto', lambda: h.player(1)['held'] == -1, 600)
    net.run(8)
    check('solta depois de %.1f s, com mensagem' % ((net.now - t0) / 60), said(net, 'BIA LOST ITEM TO ANA'), b.panel())
    x0 = b.me()
    net.run(30)
    check('sem objeto nao e puxado', b.me() == x0, (x0, b.me()))
    quiet(net)
    # solto: a chave acompanha sem trocar com o ima, e a taca vem ate a mao
    h.setobj(MAGNET, 24, 84, 90); give(net, 0, MAGNET)
    h.setobj(KEY, 24, 140, 150); net.run(90)
    o = h.obj(KEY)
    check('a chave acompanha quem leva o ima', abs(o['x'] - 76) <= 20 and abs(o['y'] - 90) <= 20 and h.player(0)['held'] == MAGNET, (o, h.player(0)))
    h.setobj(CUP, 24, 140, 30)
    check('a taca vem ate a mao', soon(net, lambda: h.player(0)['held'] == CUP, 120), (h.obj(CUP), h.player(0)))
    quiet(net)
    # fugir do ima e possivel, mas e mais lento
    h.setobj(MAGNET, 24, 20, 90); give(net, 0, MAGNET); h.put(24, 12, 90); give(net, 0, MAGNET)
    h.setobj(KEY, 24, 98, 90); b.put(24, 90, 90); give(net, 1, KEY)
    h.setobj(CUP, 26, 80, 20); net.run(6)       # a taca viria trocar de lugar com o ima
    x0, t0 = b.me()[1], net.now
    b.key(8, 0x80, True); net.run(60); b.key(8, 0x80, False)
    check('fugindo do ima, anda devagar', 4 <= b.me()[1] - x0 <= 40, (x0, b.me()))
    quiet(net)


def t_ponte(net):
    h, b = net.m[0], net.m[1]
    def walk():
        b.put(4, 20, 90); net.run(9)
        b.key(8, 0x80, True); net.run(90); b.key(8, 0x80, False); net.run(6)
        return b.me()
    h.put(4, 60, 140)
    h.setobj(BRIDGE, 4, 60, 70); net.run(6); give(net, 0, BRIDGE, 0, -70)
    net.run(9)
    shot(net, 'ponte')
    r = walk()
    check('ponte na mao de outro barra o caminho', r[0] == 4 and r[1] < 62, r)
    give(net, 0, -1); h.put(24, 76, 90)
    h.setobj(BRIDGE, 26, 60, 70); net.run(9)
    r = walk()
    check('sem a ponte, passa', r[1] > 100 or r[0] != 4, r)
    quiet(net)


def t_dragao(net):
    h, a = net.m[0], net.m[0]
    h.setobj(SWORD, 24, 84, 90); give(net, 0, SWORD)
    h.write(SYM['_g_DragonTimer'], struct.pack('<H', 0)); h.setobj(DRAGON, 24, 84, 88, 0)
    net.until('dragao morto', lambda: h.obj(DRAGON)['attr'] == -1, 60)
    net.run(8)
    check('placar e mensagem do dragao', soon(net, lambda: all(x.player(0)['dragons'] >= 1 for x in net.m)) and said(net, 'ANA KILLED YELLOW DRAGON'), h.panel())
    left = struct.unpack('<H', h.read(SYM['_g_DragonTimer'], 2))[0]
    rate = h.read(SYM['_g_StepsPerSecond'], 1)[0]
    check('volta em 40 s', 39 * rate < left <= 40 * rate, left)
    where = h.obj(DRAGON)
    quiet_sword = lambda: (give(net, 0, -1), h.setobj(SWORD, 26, 56, 20), h.put(24, 20, 150))
    quiet_sword()
    seen = []
    h.write(SYM['_g_DragonTimer'], struct.pack('<H', 12 * h.read(SYM['_g_StepsPerSecond'], 1)[0]))
    t0 = net.now
    def back():
        v = net.m[2].read(SYM['_g_DragonView'], 1)[0]
        if not seen or seen[-1][0] != v:
            seen.append((v, round((net.now - t0) / 60, 1)))
        return v == 0
    net.until('dragao de volta', back, 900)
    check('pisca 10 s antes, e mais rapido no fim', [v for v, _ in seen] == [3, 4, 5, 0], seen)
    print('    momentos (s):', seen)
    now = h.obj(DRAGON)
    check('volta onde morreu', now['room'] == where['room'] and abs(now['x'] - where['x']) < 20 and abs(now['y'] - where['y']) < 20, (where, now))
    quiet(net)


def t_formacao(net):
    h, b = net.m[0], net.m[1]
    b.put(4, 76, 90)
    h.write(SYM['_g_DragonTimer'], bytes(6))
    for i, (x, y) in enumerate(((10, 20), (140, 20), (76, 150))):
        h.setobj(DRAGON + i, 4, x, y, 0)
    import math
    spread, near, bites = [], [], []
    for n in range(120):
        net.run(3)
        d = [h.obj(DRAGON + i) for i in range(3)]
        p = h.player(1)
        if not p['alive']:
            break
        ang = sorted(math.degrees(math.atan2(o['y'] - p['y'], o['x'] - p['x'])) % 360 for o in d)
        gaps = [ang[1] - ang[0], ang[2] - ang[1], 360 - ang[2] + ang[0]]
        dist = [math.hypot(o['y'] - p['y'], o['x'] - p['x']) for o in d]
        if 20 < n < 55:
            spread.append(max(gaps)); near.append(min(dist))
        if n == 40:
            shot(net, 'formacao')
        if any(o['attr'] > 0 for o in d):
            bites.append(sum(o['attr'] > 0 or x < 14 for o, x in zip(d, dist)))
    check('cercam o jogador (maior vao %.0f graus)' % max(spread), max(spread) < 200, spread)
    check('mantem distancia na volta (minimo %.0f)' % min(near), min(near) > 15, near)
    check('atacam juntos (%d de 3 em cima dele)' % max(bites or [0]), bites and max(bites) >= 2, bites)
    net.until('comido', lambda: not h.player(1)['alive'], 600)
    net.run(8)
    check('mensagens dos dragoes', said(net, 'DRAGONS HUNT TOGETHER') and said(net, 'BIA EATEN BY'), h.panel())
    quiet(net)
    net.until('renascer', lambda: b.player(1)['alive'], 600)
    net.run(150)
    quiet(net)


def t_corpo(net):
    """Dragao morto barra; a boca aberta tambem, o resto do corpo nao; e da para sair da boca."""
    h, b = net.m[0], net.m[1]
    def walk(x, y, row, steps=60):
        b.put(24, x, y); b.key(8, row, True); net.run(steps); b.key(8, row, False); net.run(12)
        return b.me()[1:]
    h.put(2, 40, 90); net.m[2].put(2, 120, 90)
    def dragon(attr):
        h.write(SYM['_g_DragonTimer'], [0x60, 0xEA]); h.setobj(DRAGON, 24, 80, 80, attr); net.run(9)
    dragon(-1)
    p = [walk(60, y, 0x80)[0] for y in (76, 92, 108)]
    check('dragao morto barra em toda a altura', all(68 <= x <= 76 for x in p), p)
    p = [walk(104, 92, 0x10)[0], walk(80, 40, 0x40)[1], walk(80, 140, 0x20)[1]]
    check('e dos outros lados', 86 <= p[0] <= 92 and 64 <= p[1] <= 73 and 112 <= p[2] <= 120, p)
    shot(net, 'corpo')
    b.put(24, 80, 92); p = walk(80, 92, 0x80)
    check('quem ja estava dentro do corpo consegue sair', p[0] > 100, p)
    dragon(900)
    p = [walk(60, 84, 0x80)[0], walk(60, 104, 0x80)[0]]
    check('a boca aberta barra, o resto do corpo nao', 68 <= p[0] <= 76 and p[1] > 100, p)
    p = [walk(82, 82, row) for row in (0x10, 0x20, 0x40, 0x80)]
    check('da para sair da boca para os quatro lados', p[0][0] < 60 and p[1][1] < 60 and p[2][1] > 104 and p[3][0] > 104, p)
    quiet(net)


def t_mordida(net):
    """Quem demora a reagir e comido; quem sai logo, escapa; e na boca se anda a metade da velocidade."""
    h, b = net.m[0], net.m[1]
    h.put(2, 40, 90)
    def bite(row, late):
        """Morde quem esta parado; anda late passos depois. Devolve se foi comido."""
        net.run(150); b.put(24, 80, 90)
        h.write(SYM['_g_DragonTimer'], [0, 0]); h.setobj(DRAGON, 24, 78, 88, 0)
        for _ in range(90):
            net.run(1)
            if h.obj(DRAGON)['attr'] > 0:
                break
        net.run(3 * late)
        if row:
            b.key(8, row, True)
        net.run(45 - 3 * late)
        if row:
            b.key(8, row, False)
        dead = not h.player(1)['alive']
        h.setobj(DRAGON, 25, 20, 20, 0 if dead else -1); h.write(SYM['_g_DragonTimer'], [0x60, 0xEA])
        if dead:
            net.until('renascer', lambda: h.player(1)['alive'], 500)
            h.setobj(DRAGON, 25, 20, 20, -1); h.write(SYM['_g_DragonTimer'], [0x60, 0xEA])
        return dead
    check('parado e comido', bite(0, 0))
    r = [bite(row, 0) for row in (0x10, 0x20, 0x40, 0x80)]
    check('quem anda logo escapa para os quatro lados', not any(r), r)
    r = [bite(row, 8) for row in (0x10, 0x80)]
    check('quem demora 8 passos e comido', all(r), r)
    quiet(net)


def t_barriga(net):
    """O dragao passeia com quem comeu, que ve a contagem na propria cor, ate renascer."""
    h, b = net.m[0], net.m[1]
    def layers(m):
        sat = 0x1E00 if m.read(SYM['_g_IsMSX2'], 1)[0] else 0x1B00
        return [tuple(bytes.fromhex(m.tcl('vr %d 3' % (sat + 4 * n)))) for n in (21, 22, 24)]
    h.put(2, 40, 90); b.put(24, 80, 90)
    h.write(SYM['_g_DragonTimer'], [0, 0]); h.setobj(DRAGON, 24, 78, 88, 0)
    net.until('comido', lambda: not h.player(1)['alive'], 200)
    t0 = net.now
    net.run(12)         # no passo em que a boca fecha, ele ainda esta nela
    seen, places, inside, digits = set(), set(), [], []
    while not h.player(1)['alive'] and net.now - t0 < 600:
        net.run(3)
        for m in net.m:
            for again in range(3):      # a leitura pode cair no meio de um passo
                o, p = m.obj(DRAGON), m.player(1)
                fits = (p['room'], p['x'] - o['x'], p['y'] - o['y']) == (o['room'], 2, 20)
                if fits or not p['flags'] & 16:
                    break
                net.run(1)
            if p['flags'] & 16:
                inside.append(fits)
        me, p = b.me(), b.player(1)
        if p['flags'] & 16:
            places.add(me); seen.add(me == (p['room'], p['x'], p['y']))
            v = layers(b)
            if v[0][0] == 64 and v[2][0] == 82 and (not digits or digits[-1] != (v[2][2] >> 2) - 44):
                digits.append((v[2][2] >> 2) - 44)
        if 90 < net.now - t0 < 94:
            shot(net, 'barriga')
    s = (net.now - t0) / 60
    check('o dragao anda com ele na barriga (%d lugares, salas %s)' % (len(places), sorted({p[0] for p in places})), len(places) > 30, places)
    check('os tres o veem dentro dela', all(inside) and len(inside) > 100, (sum(inside), len(inside), [i for i, v in enumerate(inside) if not v]))
    check('e a tela dele acompanha', seen == {True} or sum(seen) and len(places) > 30, seen)
    check('contagem 5 4 3 2 1', digits == [5, 4, 3, 2, 1], digits)
    net.run(12)
    check('renasce no castelo em %.1f s, sem a contagem' % s, b.me()[0] == 27 and b.player(1)['alive'] and 4 < s < 6 and all(v[0] == 207 for v in layers(b)), (b.me(), layers(b)))
    check('e o dragao volta a cacar', soon(net, lambda: h.obj(DRAGON)['attr'] >= 0), h.obj(DRAGON))
    quiet(net)


def t_carona(net):
    """O morcego leva o dragao; se ha alguem na barriga, vai junto, e todos sabem, uma vez so."""
    h, b = net.m[0], net.m[1]
    held = lambda: struct.unpack('b', h.read(SYM['_g_BatHeld'], 1))[0]
    def together():
        for _ in range(4):          # a leitura pode cair no meio de um passo
            o, bat = h.obj(DRAGON), h.obj(BAT)
            if (o['room'], o['x'], o['y']) == (bat['room'], bat['x'] + bat['w'] + 4, bat['y']):
                return True
            net.run(1)
        return False
    def grab(room):
        h.setobj(BAT, room, 40, 60, -1)
        net.until('morcego pega o dragao', lambda: held() == DRAGON, 300)
        net.run(6)
    for attr, name in ((0, 'vivo'), (-1, 'morto')):
        h.write(SYM['_g_DragonTimer'], struct.pack('<H', 0 if attr == 0 else 60000)); h.setobj(DRAGON, 18, 100, 80, attr)
        h.setobj(3, 7, 20, 20)      # a espada do chao mata o dragao, se o morcego passar com ele por ela
        grab(18)
        ok, places = [], set()
        for _ in range(40):
            net.run(6); ok.append(together()); places.add((h.obj(DRAGON)['room'], h.obj(DRAGON)['x'], h.obj(DRAGON)['y']))
        check('leva o dragao %s (%d lugares)' % (name, len(places)), all(ok) and len(places) > 20 and h.obj(DRAGON)['attr'] == attr, (ok, h.obj(DRAGON)))
        quiet(net)
    check('sem ninguem na barriga, nada se diz', 'FREE RIDE' not in painel.log(h.panel()), h.panel())
    # nas garras, morde quem encosta
    h.write(SYM['_g_DragonTimer'], [0, 0]); h.setobj(DRAGON, 18, 100, 80, 0)
    grab(18)
    o = h.obj(DRAGON)
    if not (10 < o['x'] < 140 and 30 < o['y'] < 140):
        h.setobj(BAT, 18, 60, 80); net.run(6); o = h.obj(DRAGON)
    bitten = lambda: any(m.read(SYM['_g_DragonView'], 1)[0] == 1 for m in net.m)
    h.write(SYM['_g_Objects'] + OBJ * BAT + 7, [0, 0])      # parado
    h.put(18, h.obj(DRAGON)['x'], h.obj(DRAGON)['y'] + 16)
    check('nas garras, morde quem encosta', soon(net, bitten, 30), h.obj(DRAGON))
    h.put(24, 76, 90); quiet(net)
    # com alguem na barriga
    h.put(2, 40, 90); b.put(24, 80, 90)
    h.write(SYM['_g_DragonTimer'], [0, 0]); h.setobj(DRAGON, 24, 78, 88, 0)
    net.until('comido', lambda: not h.player(1)['alive'], 200)
    h.setobj(BAT, h.obj(DRAGON)['room'], 60, 88, -1)
    net.until('morcego pega os dois', lambda: held() == DRAGON, 200)
    inside, places = [], set()
    while not h.player(1)['alive']:
        net.run(3)
        for m in net.m:
            for _ in range(3):
                o, p = m.obj(DRAGON), m.player(1)
                fits = (p['room'], p['x'] - o['x'], p['y'] - o['y']) == (o['room'], 2, 20)
                if fits or not p['flags'] & 16:
                    break
                net.run(1)
            if p['flags'] & 16:
                inside.append(fits)
        if b.player(1)['flags'] & 16:
            places.add(b.me())
        if len(places) == 12:
            shot(net, 'carona')
    check('a mensagem, nos tres', said(net, 'BIA TAKES A FREE RIDE!'), h.panel())
    check('e a medalha', said(net, 'FREE RIDE MEDAL FOR BIA!') and all(m.player(1)['medals'] == 1 for m in net.m), h.panel())
    check('uma vez so', all(painel.log(m.panel()).count('TAKES A FREE RIDE') == 1 for m in net.m), h.panel())
    check('os tres o veem na barriga, no ar (%d lugares)' % len(places), all(inside) and len(places) > 20, (inside, places))
    check('renasce no castelo', soon(net, lambda: b.me()[0] == 27), b.me())
    check('e o morcego segue com o dragao', held() == DRAGON and together(), (held(), h.obj(DRAGON), h.obj(BAT)))
    quiet(net)


def t_medalhas(net):
    """Cada medalha e so do primeiro; e so desempata as tacas."""
    h, c = net.m[0], net.m[2]
    medals = lambda: [h.player(i)['medals'] for i in range(3)]
    cups = lambda: [h.player(i)['cup'] for i in range(3)]
    before = medals()
    for s, room in ((1, 27), (0, 0)):           # o morcego leva a taca a dois castelos
        n = cups()[s]
        h.setobj(BAT, room, 60, 100, -30000); h.setobj(CUP, room, 76, 100); h.write(SYM['_g_BatHeld'], [CUP])
        net.until('ponto pelo morcego', lambda: cups()[s] > n, 60)
        net.run(6); h.write(SYM['_g_BatHeld'], [255]); quiet(net)
    check('OUTSOURCED: so o primeiro', medals() == [before[0], before[1] + 1, before[2]], (before, medals()))
    check('com a mensagem', said(net, 'OUTSOURCED MEDAL FOR BIA!'), h.panel())
    # a taca puxada pelo ima vem ate a mao, e vai para casa
    h.setobj(MAGNET, 24, 84, 90); give(net, 0, MAGNET); h.setobj(CUP, 24, 120, 90)
    net.until('taca puxada', lambda: h.player(0)['held'] == CUP, 300)
    h.put(0, 76, 150)
    check('MAGNET: a taca que o ima trouxe', said(net, 'MAGNET MEDAL FOR ANA!') and medals()[0] == before[0] + 1, (medals(), h.panel()))
    quiet(net)
    # os tres dragoes
    h.setobj(SWORD, 2, 84, 90); give(net, 2, SWORD)
    for d in range(3):
        check('SLAYER: ainda nao, com %d' % d, medals()[2] == before[2], medals())
        h.write(SYM['_g_DragonTimer'] + 2 * d, [0, 0]); h.setobj(DRAGON + d, 2, 84, 88, 0)
        net.until('dragao morto', lambda: h.obj(DRAGON + d)['attr'] == -1, 60)
        net.run(8)
    check('SLAYER: os tres dragoes', said(net, 'SLAYER MEDAL FOR CAIO!') and medals()[2] == before[2] + 1, (medals(), h.panel()))
    check('medalhas iguais nos tres', soon(net, lambda: same(net, lambda m: [m.player(i)['medals'] for i in range(3)])), medals())
    print('\n'.join('    |%s|' % l for l in c.panel()[2:6]))
    check('e no placar', soon(net, lambda: c.panel()[5][15] == '1'), c.panel()[5])
    quiet(net)


def t_resgate(net):
    """A taca que ninguem toca por um minuto: o morcego vai direto busca-la, mesmo numa parede."""
    h = net.m[0]
    held = lambda: struct.unpack('b', h.read(SYM['_g_BatHeld'], 1))[0]
    give(net, 1, MAGNET); net.run(60)           # so a taca fica esquecida
    # o ultimo quadro de cada borda, onde ele poderia passar para a sala vizinha
    for room, x, y in ((12, 1, 90), (12, 158, 100), (13, 82, 183)):
        h.write(SYM['_g_BatHeld'], [255]); h.write(SYM['_g_Idle'] + 1, [60])
        h.setobj(CUP, room, x, y); h.setobj(BAT, 10, 60, 90, -30000)
        t0 = net.now
        while held() != CUP and net.now - t0 < 20 * 60:
            net.run(6)
        check('na borda, em (%d, %d): %.1f s' % (x, y, (net.now - t0) / 60), held() == CUP, (h.obj(BAT), h.obj(CUP)))
    h.write(SYM['_g_BatHeld'], [255])
    h.setobj(CUP, 12, 94, 1); h.setobj(BAT, 23, 60, 90, -30000); h.write(SYM['_g_Idle'] + 1, [0])
    t0, seen = net.now, []
    while held() != CUP and net.now - t0 < 100 * 60:
        net.run(20)
        room = h.obj(BAT)['room']
        if net.now - t0 > 59 * 60 and (not seen or seen[-1] != room):
            seen.append(room)
    s = (net.now - t0) / 60
    check('pega a taca em %.0f s, pelas salas %s' % (s, seen), held() == CUP and 55 < s < 90, (s, h.obj(BAT), h.obj(CUP)))
    net.run(200)
    check('e a leva embora', held() == CUP and (h.obj(CUP)['room'], h.obj(CUP)['x']) != (12, 94), h.obj(CUP))
    h.write(SYM['_g_BatHeld'], [255]); quiet(net)


def t_contagem(net):
    """Os ultimos 10 segundos aparecem sobre o jogo, nos tres, tambem depois de trocar de sala."""
    h, b = net.m[0], net.m[1]
    def shown(m):
        sat = 0x1E00 if m.read(SYM['_g_IsMSX2'], 1)[0] else 0x1B00
        text = ''
        for layer in (24, 13):
            y, x, pattern = bytes.fromhex(m.tcl('vr %d 3' % (sat + layer * 4)))
            if y != 24:
                continue
            p = bytes.fromhex(m.tcl('vr %d 32' % (0x3800 + (pattern >> 2) * 32)))
            v = sum(((p[i * 3] >> 7) * 4 + (p[i * 3] & 1) * 2 + (p[16 + i * 3] >> 7)) << 3 * i for i in range(5))
            text += chr(32 + painel._font.index(v))
        return text
    h.write(SYM['_g_TimeLeft'], [12, 0]); net.run(10)
    check('antes dos 10 s, nada', all(shown(m).strip() == '' for m in net.m), [shown(m) for m in net.m])
    seen = [[], [], []]
    for n in range(240):
        net.run(3)
        for i, m in enumerate(net.m):
            t = shown(m).strip()
            if t and (not seen[i] or seen[i][-1] != t):
                net.run(1)          # a leitura pode cair entre a troca de um algarismo e a do outro
                if shown(m).strip() != t:
                    continue
                seen[i].append(t)
        if n == 80:
            b.put(2, 76, 90)
            check('continua depois de trocar de sala', shown(b).strip() in '45678' and shown(b).strip(), shown(b))
        left = struct.unpack('<H', h.read(SYM['_g_TimeLeft'], 2))[0]
        if n in (50, 100):
            net.run(20); shot(net, 'contagem%d_' % n)
        if left == 2:
            break
    h.write(SYM['_g_TimeLeft'], [200, 0]); net.run(12)
    check('10, 9, 8... nos tres', all(v == [str(k) for k in range(10, 10 - len(v), -1)] and len(v) >= 8 for v in seen), seen)
    quiet(net)


def t_conversa(net):
    b = net.m[1]
    net.press(b, '\t'); net.type(b, 'oi gente'); net.run(4)
    shown = ''.join(b.panel()[22:24]).lower()
    net.press(b, '\r'); net.run(12)
    check('TAB abre a digitacao', 'oi gente' in shown, shown)
    check('a frase chega aos tres', soon(net, lambda: all('BIA:OI GENTE' in painel.log(m.panel()) for m in net.m)), net.m[2].panel())
    x0 = b.me()
    net.press(b, '\t'); b.key(8, 0x10, True); net.run(20); b.key(8, 0x10, False); net.press(b, '\x1b')
    check('setas andam enquanto digita', b.me()[1] < x0[1], (x0, b.me()))


def t_sair(net):
    c = net.m[2]
    net.press(c, '\x1b'); net.run(6)
    check('ESC pergunta antes de sair', 'QUIT?' in c.panel()[22], c.panel()[22])
    net.press(c, 'y')
    net.until('saiu', lambda: 'YOUR NAME' in c.screen()[6])
    net.run(10)
    check('os outros sabem que saiu', said(net, 'CAIO LEFT'), net.m[0].panel())
    net.press(c, '\r'); net.press(c, 'down'); net.press(c, '\r')
    net.until('sala na lista', lambda: 'SALA 1' in c.screen()[6])
    net.run(20)
    net.press(c, '\r')
    net.until('de volta', lambda: 'TIME' in c.panel()[0] and c.player(2)['alive'])
    net.run(12)
    check('volta no meio da partida, no proprio castelo', c.me()[0] == 7 and c.player(1)['cup'] == net.m[0].player(1)['cup'], c.me())


def t_fim(net):
    h = net.m[0]
    h.write(SYM['_g_TimeLeft'], [2, 0])
    net.until('fim nos tres', lambda: all('TIME IS UP' in m.screen()[2] for m in net.m), 900)
    net.run(30)
    shot(net, 'fim')
    check('resultado igual nos tres', same(net, lambda m: m.screen()[5:16]), [m.screen()[5:16] for m in net.m])
    print('\n'.join('    |%s|' % l for l in h.screen()[2:16] if l.strip()))
    for m in net.m:
        net.press(m, '\r')
    net.until('volta aos menus', lambda: all('YOUR NAME' in m.screen()[6] for m in net.m))


def s_dono(net):
    h = net.m[0]
    net.press(h, '\x1b'); net.press(h, 'y')
    net.until('convidados avisados', lambda: all('THE HOST LEFT' in m.screen()[2] for m in net.m[1:]))
    check('o dono sai: os convidados veem o placar', soon(net, lambda: all('PRESS ENTER' in m.screen()[20] for m in net.m[1:])))
    check('e o dono volta aos menus', 'YOUR NAME' in h.screen()[6], h.screen()[:8])


def s_lugares(net):
    """Onde a taca nasce: so para ela contam a sala 8 e o labirinto (14 a 17), e algumas salas tem lugar proprio (g_CupSpots)."""
    h, spots = net.m[0], {}
    h.setobj(MAGNET, 7, 20, 20)     # numa sala onde ela nao nasce, para nao puxar a taca
    for _ in range(80):
        n = h.player(0)['cup']
        for _ in range(10):         # a escrita pode cair no meio de um passo do dono
            h.setobj(CUP, 0, 76, 100); net.run(4)
            if h.player(0)['cup'] != n:
                break
        net.run(4)                  # o ponto e contado antes de a taca mudar de lugar, no mesmo passo
        o = h.obj(CUP)
        spots.setdefault(o['room'], set()).add((o['x'], o['y']))
    neutral = {2, 3, 4, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 23, 24, 25, 26}
    check('salas da taca (%d de 21)' % len(spots), len(spots) > 15 and set(spots) <= neutral, spots)
    check('nunca na sala 5, a do easter egg', 5 not in spots, spots)
    check('e o lugar em cada uma', all(v == {{8: (76, 153), 12: (76, 153), 13: (76, 153), 9: (88, 153), 10: (112, 25), 11: (16, 153), 16: (36, 153), 17: (20, 25)}.get(k, (51, 153))} for k, v in spots.items()), spots)


def s_sorteio(net):
    """O dono da sala no castelo preto: a cor nao depende de quem criou a sala."""
    h, b, c = net.m
    check('cada um no castelo da sua cor', [m.me()[0] for m in net.m] == [6, 1, 22], [m.me() for m in net.m])
    check('e com o seu nome', all(n in h.panel()[3 + i] for i, n in enumerate(('BIA', 'CAIO', 'ANA'))), h.panel()[3:6])
    for i, m in ((2, h), (0, b), (1, c)):
        x = h.player(i)['x']
        m.key(8, 0x80, True); net.run(20); m.key(8, 0x80, False); net.run(12)
        check('o jogador %d anda, e os tres veem' % i, soon(net, lambda: h.player(i)['x'] > x and same(net, lambda q: q.player(i)['x'])), [q.player(i) for q in net.m])
    net.press(h, '\t'); net.press(h, 'a'); net.press(h, '\r')
    check('conversa com o nome certo', said(net, 'ANA:A'), h.panel())
    h.setobj(CUP, 7, 78, 172); h.write(SYM['_g_Players'] + PLAYER * 2 + 1, struct.pack('<Bhh', 7, 78, 172)); h.write(SYM['_g_Players'] + PLAYER * 2 + 7, [99])
    check('o dono pontua no castelo preto, e os tres sabem', said(net, 'ANA SCORES!'), h.panel())
    net.press(h, '\x1b'); net.press(h, 'y')
    net.until('convidados avisados', lambda: all('THE HOST LEFT' in m.screen()[2] for m in (b, c)))


def s_treino(net):
    """Sem a caixa de correio: a sala tem dois robos."""
    h = net.m[0]
    net.until('titulo', lambda: h.up, 4000, 10)
    for _ in range(20):
        net.press(h, ' ', 6); net.run(40)
        if 'NETWORK GAME' in h.screen()[16]:
            break
    net.press(h, 'down'); net.press(h, '\r'); net.run(40)
    net.type(h, 'ANA'); net.press(h, '\r'); net.press(h, '\r'); net.run(20)
    net.type(h, 'X'); net.press(h, '\r'); net.press(h, '\r'); net.run(20)
    check('avisa que ainda nao ha rede', 'NO NETWORK' in h.screen()[18], h.screen())
    net.press(h, '\r')
    net.until('partida', lambda: 'TIME' in h.panel()[0])
    seen, log = [set(), set()], set()
    for _ in range(300):
        net.run(30)
        for i in (0, 1):
            seen[i].add(h.player(i + 1)['room'])
        log.update(l.strip() for l in h.panel()[8:21] if l.strip())
    check('robos andam pelo mapa (%d e %d salas)' % tuple(map(len, seen)), min(map(len, seen)) > 5)
    left = struct.unpack('<H', h.read(SYM['_g_TimeLeft'], 2))[0]
    check('o relogio acompanha (150 s: faltam %d de 600)' % left, 445 < left < 455)
    print('    painel:', ' / '.join(sorted(log))[:300])
    h.write(SYM['_g_TimeLeft'], [1, 0])
    net.until('fim', lambda: 'PRESS ENTER' in h.screen()[20])
    net.run(10)
    net.press(h, '\r', 10)
    net.until('volta', lambda: 'YOUR NAME' in h.screen()[6])


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--machines', default='Philips_NMS_8250')
    p.add_argument('--ext', action='append', default=[])
    p.add_argument('--delay', type=int, default=1, help='atraso dos pacotes, em quadros')
    p.add_argument('--loss', type=float, default=0, help='estados perdidos, em %%')
    p.add_argument('--only', help='so estes, separados por virgula')
    p.add_argument('--shots')
    args = p.parse_args()
    if args.shots:
        args.shots = os.path.abspath(args.shots); os.makedirs(args.shots, exist_ok=True)
    tests = [(n[2:], f) for n, f in globals().items() if n.startswith('t_')]
    alone = {n[2:]: f for n, f in globals().items() if n.startswith('s_')}     # cada um numa execucao propria
    if args.only in alone:
        tests = [(args.only, alone[args.only])]
    args.practice = args.only == 'treino'
    args.host = 2 if args.only == 'sorteio' else 0
    with tempfile.TemporaryDirectory() as tmp:
        net = Net(args, tmp)
        try:
            if not args.practice:
                enter(net)
                quiet(net)
            for n, f in tests:
                if not args.only or n in args.only.split(','):
                    print(n)
                    f(net)
        finally:
            for m in net.m:
                m.proc.terminate()
    print('%.0f s de jogo; estados perdidos: %d' % (net.now / 60, sum(m.lost for m in net.m)))
    print('FALHAS: ' + ', '.join(check.bad) if check.bad else 'tudo certo')
    sys.exit(bool(check.bad))


if __name__ == '__main__':
    main()
