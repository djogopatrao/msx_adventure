#!/usr/bin/env python3
"""Escreve o data.js do editor de fases: telas, tiles, sprites e as fases que ja existem, dos arquivos do jogo."""
import base64
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..'))
import gen_data as g  # noqa: E402

SIDES = ('s', 'n', 'e', 'w')                    # a ordem das colunas rs, rn, re, ro


def frame(exits):
    """A mesma conta do BuildRoom (room.c)."""
    m = [32] * 480
    for x in range(20):
        gap = 8 <= x <= 11
        for y, bit in ((0, 4), (1, 4), (22, 8), (23, 8)):
            m[y * 20 + x] = 32 if gap and exits & bit else 128
    for y in range(2, 22):
        for x, bit in ((0, 2), (19, 1)):
            m[y * 20 + x] = 32 if exits & bit else 136 if exits & 16 else 128
    return m


def level(name, rooms, objects, layouts, patch=None):
    objects = objects + [[-1, 28, 80, 2, 5, 8, 8, 0, 0, 0], [-1, 76, 111, 1, 4, 32, 8, 0, 0, 0]]     # chave e porta verdes
    doors = {o[7] & 255: i for i, o in enumerate(objects) if 11 <= i <= 13 and o[0] >= 0}
    # As salas do jogo sao as que se alcancam da 1 e da 0; o resto da tabela e sobra
    used, todo = set(), [1, 0]
    while todo:
        r = todo.pop()
        if r in used or r >= len(rooms):
            continue
        used.add(r)
        todo += rooms[r][2:6]
        todo += [inside for inside, i in doors.items() if objects[i][0] == r]
    out = []
    for r in sorted(used):
        rl, rc, *to, rf = rooms[r]
        tiles = [32 if t == 0 else t for t in (layouts[rl & 127] if rl & 128 else frame(rl))]
        if patch:
            tiles = patch(r, tiles)
        castle = None
        if rl == 128 and not rf >> 8:                   # sem fechadura: so o portao aberto (sala 8 do jogo 4)
            tiles = [32 if 14 <= i // 20 <= 17 and i % 20 in (9, 10) else t for i, t in enumerate(tiles)]
        elif rl == 128:
            key = (rf >> 8) - 11
            castle = {'key': key, 'inside': objects[11 + key][7] & 255}
        # Uma saida para a propria sala, ou por um lado fechado, nao leva a lugar nenhum
        edge = {'s': tiles[460:], 'n': tiles[:20], 'e': tiles[19::20], 'w': tiles[::20]}
        exits = {s: t if t in used and any(v < 128 for v in edge[s]) and not (castle and s == 'n') else None for s, t in zip(SIDES, to)}
        out.append({'id': r, 'name': '', 'color': rc, 'dark': bool(rf & 2), 'castle': castle, 'exits': exits, 'tiles': tiles})
    objs = []
    for i, (ol, ox, oy, oc, sp, oh, ow, oa, vx, vy) in enumerate(objects):
        objs.append({'room': ol if ol in used and i < 18 else None, 'x': ox, 'y': oy, 'color': oc, 'sprite': sp, 'h': oh, 'w': ow,
                     'attr': 0 if 7 <= i <= 9 else oa, 'vx': vx, 'vy': vy})
    return {'format': 'msx-adventure-level', 'version': 1, 'name': name, 'rooms': out, 'objects': objs}


def net_level(rooms, objects, layouts):
    """O mapa da rede: a fase 2 com as trocas de g_NetMap (adventure.c) e do PatchMap (room.c)."""
    src = open(os.path.join(HERE, '..', '..', 'adventure.c')).read()
    table = src[src.index('g_NetMap[]'):]
    fields = {'R_LAYOUT': 0, 'R_COLOR': 1, 'R_SOUTH': 2, 'R_NORTH': 3, 'R_EAST': 4, 'R_WEST': 5}
    values = {'EXIT_EAST': 1, 'EXIT_WEST': 2, 'EXIT_NORTH': 4, 'EXIT_SOUTH': 8, 'COLOR_WHITE': 15, 'COLOR_BLACK': 1}
    rooms = [list(r) for r in rooms] + [[0] * 7] * (32 - len(rooms))
    n = 0
    for r, f, v in re.findall(r'ROOM_BYTE\((\d+), (\w+)\),\s*([\w |]+),', table[:table.index('};')]):
        rooms[int(r)][fields[f]] = sum(values[p.strip()] if p.strip() in values else int(p) for p in v.split('|'))
        n += 1
    assert n > 20, 'g_NetMap mudou'

    def patch(r, tiles):
        for room, col, row, tile in ((23, 19, 10, 32), (15, 0, 18, 128), (17, 19, 18, 128), (8, 0, 10, 32)):
            if r == room:
                for y in range(row, row + 4):
                    tiles[y * 20 + col] = tile
        if r == 14:
            tiles[440:] = [32 if x in (4, 5, 14, 15) else 128 for x in range(20)] * 2
        if r == 17:
            tiles[460:] = [128] * 20
        return tiles
    l = level('Network map', rooms, objects, layouts, patch)
    l['objects'][8].update(x=132, y=76)                 # como em Game_LoadNetLevel
    # Na rede os objetos sao sorteados; aqui cada um precisa de um lugar
    for o in l['objects'][:11]:
        if o['room'] is None:
            o['room'] = 24
    return l


def main():
    layouts = [list(g.layout(n)) for n in g.LAYOUTS]
    rooms = [g.read_csv(n) for n in g.ROOMS]
    objects = [g.read_csv(n) for n in g.OBJECTS]
    levels = [level('Game 1', rooms[1], objects[1], layouts), level('Game 2', rooms[2], objects[2], layouts),
              level('Game 4', rooms[3], objects[3], layouts), net_level(rooms[2], objects[2], layouts)]
    b64 = lambda b: base64.b64encode(b).decode()
    data = {'castle': layouts[0], 'tiles': b64(g.bload('chars/advchr.sc1')[:0x800]), 'sprites': b64(g.tiny_sprites('adv16tiny.spr')), 'levels': levels}
    with open(os.path.join(HERE, 'data.js'), 'w') as f:
        f.write('// Gerado por make_data.py - nao editar\nwindow.GAME = %s;\n' % json.dumps(data, separators=(',', ':')))
    for l in levels:
        print(l['name'], len(l['rooms']), 'salas')


if __name__ == '__main__':
    main()
