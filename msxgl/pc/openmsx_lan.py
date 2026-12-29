#!/usr/bin/env python3
"""The openMSX as one more MSX of the real local network, playing dist/ADVENT.COM.

openMSX has no network adapter. The tests of MSXgl (tools/nettest) give it the UNAPI BIOS of the SM-X
with a simulated WiFi module; here the datagrams of that module go to real sockets of this PC.

  pc/openmsx_lan.py                     one MSX, in a window: play with the keyboard
  pc/openmsx_lan.py --machines tr,msx2  two of them
  pc/openmsx_lan.py --msx 192.168.0.10  talk straight to a real MSX, if the firewall blocks the discovery

Needs openMSX with the system ROMs, PICOVERSE (clone of the yamanooto-rede firmware) and ESP8266.rom."""
import argparse
import os
import signal
import socket
import subprocess
import sys
import tempfile
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
os.environ.setdefault('PICOVERSE', str(Path.home() / 'Documentos/picoverse_2350_yamanooto_wifi/fork_yamanooto_rede'))
sys.dont_write_bytecode = True
sys.path.insert(0, str(HERE.parent / 'tests'))
import rede_unapi as game
from rede_unapi import base, emu

PORTS = 16                                          # as in pc/net_pc.c


def my_ip(to='192.0.2.1'):
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
        try:
            s.connect((to, 9))                      # sends nothing
            return s.getsockname()[0]
        except OSError:
            return '127.0.0.1'


def udp(address, port, shared=False):
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
    if shared:
        s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    try:
        s.bind((address, port))
    except OSError:
        s.close()
        return None
    s.setblocking(False)
    return s


class Lan(emu.World):
    """Each emulated MSX has a port of this PC, like the bots. alone: an address of its own, like a real MSX (tests)."""
    def __init__(self, n, direct=(), alone=None):
        self.direct, self.alone = list(direct), alone
        self.port, self.mine, self.all, self.ip = 0, {}, None, my_ip(*direct[:1])
        super().__init__([True] * n)

    def step(self, ms=10):
        self.t += ms
        for m in self.m:
            self.move(m)

    def move(self, m):
        port = m.l.fw_porta()
        if not port:
            if m in self.mine:
                self.mine.pop(m).close()
        elif m not in self.mine:
            self.port = port
            if self.alone:
                self.mine[m] = udp(self.alone, port, True)
            else:
                self.mine[m] = next(s for i in range(1, PORTS) if (s := udp('', port + i)))
                self.all = self.all or udp('', port, True)
        s = self.mine.get(m)
        to, source, d = base.C.create_string_buffer(6), base.C.c_uint16(), base.C.create_string_buffer(256)
        while n := m.l.fw_saiu(to, base.C.byref(source), d):
            if s:
                self.send(s, socket.inet_ntoa(to.raw[:4]), int.from_bytes(to.raw[4:], 'little'), d.raw[:n])
        if not s:
            return
        self.receive(s, lambda a, d: self.arrive(m, a, d))
        if self.all and m is self.m[0]:
            self.receive(self.all, lambda a, d: a[0] != self.ip and [self.arrive(o, a, d) for o in self.mine])

    def send(self, s, ip, port, data):
        to = [(ip, port)]
        if ip == '255.255.255.255':
            local = [('127.0.0.1', port + i) for i in range(1, PORTS) if port + i != s.getsockname()[1]]
            to = [] if self.alone else to + [(d, port) for d in self.direct] + local
        for a in to:
            try:
                s.sendto(data, a)
            except OSError:
                pass

    def receive(self, s, f):
        for _ in range(64):
            try:
                d, a = s.recvfrom(2048)
            except ConnectionRefusedError:
                continue
            except OSError:
                return
            if d and len(d) <= 255:
                f(a, d)

    @staticmethod
    def arrive(m, a, d):
        m.l.fw_chegar(socket.inet_aton(a[0]) + a[1].to_bytes(2, 'little'), d, len(d))


class Visible:
    """The subprocess module for the harness, which hides the window and the sound of openMSX."""
    def __getattr__(self, name):
        return getattr(subprocess, name)

    @staticmethod
    def Popen(*a, env, **k):
        for v in 'SDL_VIDEODRIVER', 'SDL_AUDIODRIVER':
            env.pop(v, None)
            if v in os.environ:
                env[v] = os.environ[v]
        return subprocess.Popen(*a, env=env, **k)





def start(lan, m, name, bios, folder):
    """Boots, fast, until the title of the game."""
    folder.mkdir()
    m.name = name
    a = argparse.Namespace(bios=bios, dos=game.MSXGL / 'tools/build/DOS', delay=1, program=game.COM, extra=None, redirect='', rom='ROM_32K')
    m.boot(lan, *game.MACHINES[name].split(':'), folder, a)
    m.tcl('set throttle off')
    end = time.time() + 60
    at = game.SYM['_World_Step']                    # the game is in memory, and shows a picture: no text to read
    code = ' '.join(map(str, game.COM.read_bytes()[at - 256:at - 248]))
    loaded = 'set r {}; for {set i 0} {$i < 8} {incr i} {lappend r [debug read memory [expr {%d + $i}]]}; set r' % at
    while m.tcl(loaded) != code or 'mode 2' not in m.text():
        if time.time() > end:
            raise SystemExit('%s did not reach the title:\n%s' % (name, m.text()))
        m.no_date()
        time.sleep(.2)
    m.tcl('set throttle on')


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--machines', default='tr', help='tr (turbo R), msx2p, msx2, msx1; more than one with commas')
    p.add_argument('--msx', action='append', default=[], help='address of a real MSX')
    p.add_argument('--bios', type=Path, default=HERE / 'ESP8266.rom')
    a = p.parse_args()
    names = a.machines.split(',')
    if not set(names) <= set(game.MACHINES):
        p.error('machines: ' + ', '.join(game.MACHINES))
    if not a.bios.exists():
        p.error('%s not found. It is MSX-SM/WiFi/ESP8266.rom of github.com/ducasp/MSX-Development' % a.bios)
    emu.subprocess = Visible()
    lan = None
    try:
        base.build()
        lan = Lan(len(names), a.msx)
        folder = Path(tempfile.mkdtemp(dir=base._dir))
        for i, (m, n) in enumerate(zip(lan.m, names)):
            start(lan, m, n, a.bios, folder / str(i))
        print('Ready: SPACE, then NETWORK GAME. Close the window or press Ctrl+C to end.', flush=True)
        while any(m.p.poll() is None for m in lan.m):
            time.sleep(.5)
    except KeyboardInterrupt:
        pass
    finally:
        signal.signal(signal.SIGINT, signal.SIG_IGN)     # a second Ctrl+C would leave openMSX running
        for m in lan.m if lan else []:
            if 'p' in m.__dict__ and m.p.poll() is None:
                m.p.terminate()
        base.clean()


if __name__ == '__main__':
    main()
