#!/usr/bin/env python3
"""O .COM liga os 8,06 MHz do SM-X, e na saida deixa a velocidade de antes?

O openMSX nao tem o SM-X: aqui as portas 40h-47h sao imitadas, como no sm_swioports.vhd do OCM-PLD.
"""
import os, shutil, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
COM = os.path.join(HERE, '..', 'dist', 'ADVENT.COM')
DOS = os.path.join(os.environ.get('MSXGL_ROOT', os.path.expanduser('~/Documentos/MSXgl-rede')), 'tools', 'build', 'DOS')
TCL = r'''
set renderer none
set throttle off
set id 0; set pana %(pana)d; set custom %(custom)d; set level %(level)d; set ocm %(ocm)d; set redir 0
proc state {} { return "$::pana$::custom$::level" }
proc in40 {} { expr {$::id in {8 212} ? 255 - $::id : 255} }
proc in41 {} { expr {$::id == 8 ? 0xFA | !$::pana : 255} }
proc in42 {} { expr {$::id == 212 ? $::custom : 255} }
proc in47 {} { expr {$::id == 212 ? 8 | $::level : 255} }
proc out40 {v} { set ::id [expr {$v == 8 || ($v == 212 && $::ocm) ? $v : 0}] }
proc out41 {v} {
  if {$::id == 8} { set ::pana [expr {!($v & 1)}]; set ::custom 0 }
  if {$::id == 212 && $v == 3} { set ::pana 0; set ::custom 0 }
  if {$::id == 212 && $v >= 4 && $v <= 10} { set ::pana 0; set ::custom 1; set ::level [expr {$v - 3}] }
}
debug set_watchpoint write_io 0x40 {} {out40 $::wp_last_value}
debug set_watchpoint write_io 0x41 {} {out41 $::wp_last_value}
%(points)s
set f [open "%(out)s" w]
after time 32 { puts $f [state]; keymatrixdown 7 4; after time .5 {keymatrixup 7 4} }
after time 38 { puts $f "[state] [debug read memory 0xFCAF]"; close $f; exit }
'''


def run(case):
    name, start, playing = case
    code = open(COM, 'rb').read()
    points = ''
    for port in (0x40, 0x41, 0x42, 0x47):
        for i in range(0xAA70 - 0x100):
            if code[i:i + 2] == bytes((0xDB, port)):
                a = i + 0x100
                points += 'debug set_bp %d {[debug read memory %d] == 0xDB && [debug read memory %d] == %d} {reg A [in%02x]}\n' % (a + 2, a, a + 1, port, port)
    assert points.count('in40') >= 3
    with tempfile.TemporaryDirectory() as d:
        disk = os.path.join(d, 'disk'); os.mkdir(disk)
        for f in ('MSXDOS2.SYS', 'COMMAND2.COM', 'MSXDOS.SYS', 'COMMAND.COM'):
            shutil.copy(os.path.join(DOS, f), disk)
        shutil.copy(COM, disk)
        open(disk + '/AUTOEXEC.BAT', 'w').write('ADVENT\r\n')
        out = d + '/out'
        open(d + '/t.tcl', 'w').write(TCL % dict(start, points=points, out=out))
        open(d + '/s.xml', 'w').write("<!DOCTYPE settings SYSTEM 'settings.dtd'>\n<settings><settings/></settings>\n")
        r = subprocess.run(['openmsx', '-setting', d + '/s.xml', '-machine', 'Philips_NMS_8250', '-ext', 'msxdos2', '-diska', disk,
                            '-script', d + '/t.tcl'], capture_output=True, text=True, timeout=60)
        got = open(out).read().split('\n') if os.path.exists(out) else [r.stderr[-300:]]
    before = '%(pana)d%(custom)d%(level)d' % start
    ok = len(got) > 1 and got[0] == playing and got[1] == before + ' 0'
    print('  %-46s %s' % (name, 'ok' if ok else 'FALHOU: antes %s, jogando e depois %s' % (before, got)))
    return ok


# estado: Panasonic, velocidade propria ligada, qual
CASES = [('3,58 MHz: joga a 8,06 e volta', dict(pana=0, custom=0, level=7, ocm=1), '017'),
         ('3,58 MHz, com a velocidade 3 guardada', dict(pana=0, custom=0, level=3, ocm=1), '017'),
         ('5,37 MHz: joga a 8,06 e volta a 5,37', dict(pana=1, custom=0, level=7, ocm=1), '017'),
         ('velocidade ja escolhida: nao mexe', dict(pana=0, custom=1, level=5, ocm=1), '015'),
         ('so a porta do Panasonic: 5,37', dict(pana=0, custom=0, level=7, ocm=0), '107')]
with ThreadPoolExecutor(5) as ex:
    ok = list(ex.map(run, CASES))
print('tudo certo' if all(ok) else 'FALHAS')
sys.exit(not all(ok))
