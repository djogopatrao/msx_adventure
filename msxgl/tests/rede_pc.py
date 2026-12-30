#!/usr/bin/env python3
"""Os robos do PC (dist/advbots) com um MSX emulado que roda o dist/ADVENT.COM, por sockets de verdade.

uso: rede_pc.py [--test robos|dono|versao] [--machine msx1|msx2|msx2p|tr] [--as-msx] [--photos PASTA]
--as-msx: o MSX tem endereco proprio e nao se ouvem os broadcasts, como atras do firewall (--msx)."""
import argparse, subprocess, sys, tempfile, time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / 'pc'))
import openmsx_lan as lan
from rede_unapi import base, check, bad, Party, SYM, screen

BOTS = HERE.parent / 'dist/advbots'
OTHER = HERE.parent / 'out/pc/advbots_other'      # ADV_PC_FLAGS=-DPARTY_VERSION=99 ADV_PC_OUT=out/pc/advbots_other pc/build.sh


class One(Party):
    """As leituras do rede_unapi, para um so MSX."""
    def __init__(self, args):
        self.args = args
        self.w = lan.Lan(1, alone='127.0.0.2' if args.as_msx else None)
        self.m = list(self.w.m)
        folder = Path(tempfile.mkdtemp(dir=base._dir))
        m = self.m[0]
        lan.start(self.w, m, args.machine, args.bios, folder / '0')
        m.screen = lambda: screen(m)
        time.sleep(1.5)
        m.tcl('keymatrixdown 8 1; after time .2 {keymatrixup 8 1}')
        self.until('menu principal', lambda: 'NETWORK GAME' in m.screen(), 8)
        m.type('\\x1f'); m.type('\\r')
        self.until('rede', lambda: 'YOUR NAME' in m.screen(), 15)
        m.type('HUMAN\\r', .3)
        self.until('menu', lambda: 'JOIN ROOM' in m.screen())

    def bots(self, *options):
        self.log = open(tempfile.mktemp(dir=base._dir), 'w+')
        direct = ['--msx', '127.0.0.2'] if self.args.as_msx else []
        self.p = subprocess.Popen([BOTS, *options, *direct, '--once'], stdout=self.log, stderr=subprocess.STDOUT)

    def said_by_bots(self):
        self.log.flush(); self.log.seek(0)
        return self.log.read()

    def play(self, s):
        m = self.m[0]
        rooms = [set(), set(), set()]
        end = time.time() + s
        while time.time() < end:
            for i in range(3):
                q = self.player(m, i)
                if q['flags'] & 1:
                    rooms[i].add(q['room'])
            time.sleep(.2)
        return rooms


def finish(s, slot):
    """O MSX sai; os robos ficam sabendo, e terminam bem com Ctrl+C."""
    m = s.m[0]
    s.photo('partida')
    m.type('\\x1b', .4); m.type('y', .5)
    s.until('MSX saiu', lambda: 'YOUR NAME' in m.screen())
    print('    --- robos\n' + s.said_by_bots()[-1100:])


def t_robos(s):
    m = s.m[0]
    m.type('\\r', .5); m.type('SALA 1\\r', .4); m.type('\\r', .3)
    s.until('sala criada', lambda: 'YELLOW CASTLE' in m.screen())
    s.bots('--room', 'SALA 1', '--level', str(s.args.level))
    if not s.soon(lambda: 'ROBBY' in m.screen() and 'MARVIN' in m.screen(), 12):
        raise SystemExit('FALHOU: robos na sala\n' + m.screen() + s.said_by_bots())
    check('os dois robos entram na sala do MSX', True)
    s.photo('sala')
    m.type('\\r')
    s.until('partida', lambda: 'TIME' in s.panel(m)[0])
    me = next(i for i in range(3) if 'HUMAN' in s.panel(m)[3 + i])
    rooms = s.play(18)
    check('os robos andam pelo mapa', all(len(r) > 2 for i, r in enumerate(rooms) if i != me), rooms)
    check('os robos conversam', 'ROBBY:' in ' '.join(s.panel(m)) or 'ROBBY:' in s.said_by_bots(), s.panel(m))
    finish(s, 0)
    check('os robos veem o dono sair', s.soon(lambda: 'INTERRUPTED' in s.said_by_bots(), 12), s.said_by_bots()[-300:])
    check('e terminam', s.soon(lambda: s.p.poll() == 0, 6), s.p.poll())


def t_dono(s):
    m = s.m[0]
    s.bots('--host', '--bots', '2', '--minutes', '3', '--room', 'PC', '--level', str(s.args.level))
    m.type('\\x1f', .2); m.type('\\r', .3)
    s.until('sala do PC na lista', lambda: 'PC  ' in m.screen() and 'ROBBY' in m.screen(), 12)
    m.type('\\r', .3)
    s.until('partida', lambda: 'TIME' in s.panel(m)[0], 15)
    me = next(i for i in range(3) if 'HUMAN' in s.panel(m)[3 + i])
    x = s.player(m, me)['x']
    s.key(m, 0x10, .5)
    check('o MSX anda na partida do PC', s.soon(lambda: s.player(m, me)['x'] < x), s.player(m, me))
    m.type('\\x09', .3); m.type('oi robo\\r', .5)
    check('a conversa do MSX chega ao PC', s.soon(lambda: 'HUMAN:oi robo' in s.said_by_bots()), s.said_by_bots()[-300:])
    rooms = s.play(15)
    check('os robos andam pelo mapa', all(len(r) > 2 for i, r in enumerate(rooms) if i != me), rooms)
    finish(s, me)
    check('o PC ve o MSX sair', s.soon(lambda: 'HUMAN LEFT' in s.said_by_bots(), 8))
    s.p.terminate()
    check('Ctrl+C termina', s.soon(lambda: s.p.poll() is not None, 5))


def t_versao(s):
    """Robos de outra versao: o dono da sala recusa, seja ele o PC ou o MSX."""
    global BOTS
    m = s.m[0]
    good, BOTS = BOTS, OTHER
    s.bots('--host', '--players', '2', '--room', 'VELHA')
    m.type('\\x1f', .2); m.type('\\r', .3)
    s.until('sala do PC na lista', lambda: 'VELHA' in m.screen(), 12)
    m.type('\\r', .3)
    check('o PC recusa o MSX, que diz por que', s.soon(lambda: 'OTHER GAME VERSION' in m.screen(), 8), m.screen())
    s.photo('versao')
    check('e ele nao entrou', 'HUMAN' not in s.said_by_bots(), s.said_by_bots())
    s.p.terminate(); s.p.wait()
    m.type('\\r', .5)
    if 'YOUR NAME' in m.screen():
        m.type('\\r', .5)
    m.type('\\r', .5); m.type('NOVA\\r', .4); m.type('\\r', .3)
    s.until('sala criada', lambda: 'YELLOW CASTLE' in m.screen())
    s.bots('--room', 'NOVA')
    check('o MSX recusa os robos, que dizem por que', s.soon(lambda: 'another version' in s.said_by_bots(), 12), s.said_by_bots())
    time.sleep(2)
    check('e eles nao entraram', 'ROBBY' not in m.screen() and 'MARVIN' not in m.screen(), m.screen())
    s.p.terminate(); s.p.wait()
    BOTS = good
    s.bots('--room', 'NOVA')
    check('os da mesma versao entram', s.soon(lambda: 'ROBBY' in m.screen() and 'MARVIN' in m.screen(), 12), m.screen())


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--test', default='robos', choices=('robos', 'dono', 'versao'))
    p.add_argument('--machine', default='msx2p')
    p.add_argument('--level', type=int, default=2)
    p.add_argument('--as-msx', action='store_true')
    p.add_argument('--bios', type=Path, default=HERE.parent / 'pc/ESP8266.rom')
    p.add_argument('--photos', type=Path)
    args = p.parse_args()
    s = One.__new__(One)
    try:
        base.build()
        s.__init__(args)
        globals()['t_' + args.test](s)
    finally:
        if 'p' in s.__dict__ and s.p.poll() is None:
            s.p.terminate()
        s.close() if 'm' in s.__dict__ else None
        base.clean()
    print('FALHAS: ' + ', '.join(bad) if bad else 'tudo certo')
    sys.exit(bool(bad))


if __name__ == '__main__':
    main()
