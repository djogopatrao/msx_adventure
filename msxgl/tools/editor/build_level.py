#!/usr/bin/env python3
"""Compila uma fase do editor numa copia do jogo: nada do jogo original muda.

uso: build_level.py FASE.json

A fase toma o lugar do jogo 1, para um jogador. Sai out/levels/NOME/adventure.rom.
So o cartucho: o .COM ja esta no tamanho maximo, e nele nao cabem telas novas.
Nao rode junto com outro build de MSX.
"""
import argparse
import json
import os
import re
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..'))
import gen_data as g  # noqa: E402
from make_data import frame  # noqa: E402

PORT = os.path.normpath(os.path.join(HERE, '..', '..'))
SLOT = 1                                        # ROOM1.CSV e OBJECTS1.txt
NUM_OBJECTS = 21                                # os do jogo, a chave e a porta verdes
FIRST_SPRITE, SPRITES = 56, 64                  # os do jogo e os que cabem na VRAM
FIELDS = 'ol ox oy oc os oh ow oa vx vy'


def problems(level):
    """O que impede a fase de funcionar. As conferencias completas sao as do editor."""
    rooms = {r['id']: r for r in level['rooms']}
    out = ['falta a sala %d' % i for i in (0, 1) if i not in rooms]
    if len(rooms) != len(level['rooms']) or not all(0 <= i < 32 for i in rooms):
        out.append('salas repetidas ou fora de 0 a 31')
    for r in level['rooms']:
        if len(r['tiles']) != 480 or not all(0 <= t < 256 for t in r['tiles']):
            out.append('sala %d: mapa invalido' % r['id'])
        for t in list(r['exits'].values()) + ([r['castle']['inside']] if r['castle'] else []):
            if t is not None and t not in rooms:
                out.append('sala %d: leva a sala %s, que nao existe' % (r['id'], t))
    if len(level['objects']) != NUM_OBJECTS:
        out.append('sao precisos %d objetos; abra e salve a fase de novo no editor' % NUM_OBJECTS)
    elif level['objects'][5]['room'] in (None, 0):
        out.append('a taca nao esta numa sala')
    return out


def convert(level):
    """Linhas dos dois CSV, telas novas e sprites novos."""
    layouts, extra, sprites = [list(g.layout(n)) for n in g.LAYOUTS], [], bytearray()
    ids = {r['id'] for r in level['rooms']}
    spare = next((i for i in range(31, 1, -1) if i not in ids), -1)     # para o que nao aparece na fase
    rows = [[0] * 7 for _ in range(g.NUM_ROOMS)]
    if spare >= 0:
        rows[spare] = [0, 15] + [spare] * 4 + [0]
    objects = level['objects']
    doors = {}
    for r in level['rooms']:
        # Lado sem saida: leva a propria sala, como no original
        to = [r['id'] if r['exits'][s] is None else r['exits'][s] for s in 'snew']
        flags = 2 if r['dark'] else 0
        if r['castle']:
            key, layout = r['castle']['key'], 128
            assert key not in doors, 'dois castelos com a mesma chave'
            doors[key] = (r['id'], r['castle']['inside'])
            flags |= 1 | (20 if key == 3 else 11 + key) << 8
        else:
            simple = [e for e in range(32) if frame(e) == r['tiles']]
            same = [i for i in range(1, len(layouts)) if layouts[i] == r['tiles'] and i not in (18, 19)]
            if simple:
                layout = simple[0]
            elif same:
                layout = 128 | same[0]
            else:
                layouts.append(r['tiles'])
                extra.append(bytes(r['tiles']))
                layout = 128 | len(layouts) - 1
        rows[r['id']] = [layout, r['color'], *to, flags]
    out = []
    for i, o in enumerate(objects):
        room, x, y, sprite, attr = o['room'], o['x'], o['y'], o['sprite'], o['attr']
        if 11 <= i <= 13 or i == 20:
            room, attr = doors.get(3 if i == 20 else i - 11, (None, 0))
            x, y = 76, 111
        if o.get('custom'):
            sprite = FIRST_SPRITE + len(sprites) // 32
            assert sprite < SPRITES, 'desenhos demais'
            for half in (0, 8):
                sprites += bytes(sum(0x80 >> b for b in range(8) if line[half + b] == '#') for line in o['custom']['rows'])
        out.append([(spare if i < 16 else -1) if room is None else room, x, y, o['color'], sprite, o['h'], o['w'], attr, o['vx'], o['vy']])
    return rows, out, extra, bytes(sprites)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('level')
    args = p.parse_args()
    with open(args.level, encoding='utf-8') as f:
        level = json.load(f)
    if level.get('format') != 'msx-adventure-level' or level.get('version') != 1:
        sys.exit('Este arquivo nao e uma fase do editor.')
    bad = problems(level)
    if bad:
        sys.exit('A fase nao pode ser compilada:\n  ' + '\n  '.join(bad))
    rows, objects, extra, sprites = convert(level)

    name = re.sub(r'[^a-z0-9]+', '-', level['name'].lower()).strip('-') or 'level'
    out = os.path.join(PORT, 'out', 'levels', name)
    copy = os.path.join(out, 'build', 'msx_adventure')
    shutil.rmtree(os.path.join(out, 'build'), ignore_errors=True)
    top = os.path.dirname(PORT)
    def skip(folder, names):
        return [n for n in names if n in ('.git', '__pycache__') or (folder == PORT and n in ('out', 'dist', 'emul', 'gen', 'docs', 'tests'))]
    shutil.copytree(top, copy, ignore=skip)
    for file, head, table in ((g.ROOMS[SLOT], 'rl rc rs rn re ro rf', rows), (g.OBJECTS[SLOT], FIELDS, objects)):
        with open(os.path.join(copy, file), 'w') as f:
            f.write('\n'.join([','.join(head.split())] + [','.join(map(str, r)) for r in table]) + '\n')
    os.makedirs(os.path.join(copy, 'level'))
    for i, tiles in enumerate(extra):
        screen = bytearray(b' ' * 768)
        for y in range(24):
            screen[y * 32:y * 32 + 20] = tiles[y * 20:y * 20 + 20]
        with open(os.path.join(copy, 'level', 'room%02d.sc1' % i), 'wb') as f:
            f.write(b'\xfe' + bytes(6) + screen)
    if sprites:
        with open(os.path.join(copy, 'level', 'sprites.bin'), 'wb') as f:
            f.write(sprites)
    log = os.path.join(out, 'build.log')
    with open(log, 'w') as f:
        done = subprocess.run(['bash', os.path.join(copy, 'msxgl', 'build.sh'), 'rom'], stdout=f, stderr=subprocess.STDOUT,
                              env=dict(os.environ, ADV_LEVEL='1'))
    if done.returncode:
        sys.exit('O build falhou: veja ' + log)
    shutil.copy(os.path.join(copy, 'msxgl', 'dist', 'adventure.rom'), out)
    print('%d salas (%d telas novas), %d desenhos novos. No menu, entre no jogo 1.' % (len(level['rooms']), len(extra), len(sprites) // 32))
    print(os.path.join(out, 'adventure.rom'))


if __name__ == '__main__':
    main()
