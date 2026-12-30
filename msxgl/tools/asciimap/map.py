"""Escreve o docs/map.txt com o que o map.c gravou em out/asciimap. Confere o desenho com as saidas reais."""
import re
import sys
from collections import defaultdict
import numpy as np

D = 'out/asciimap/'
GW, GH, COST_PER_SECOND = 176, 208, 40		# 20 passos por segundo, 2 por passo
NAMES = {1: 'Y', 22: 'W', 6: 'B', 0: 'y', 27: 'w', 7: 'b', 2: 'A', 3: 'C', 4: 'D', 9: 'E', 10: 'F', 11: 'G', 12: 'H', 13: 'I',
         18: 'J', 19: 'K', 20: 'L', 21: 'M', 23: 'N', 24: 'O', 25: 'P', 26: 'Q', 8: 'R',
         14: 'c', 15: 'd', 16: 'e', 17: 'f'}
NO_ITEMS = 'YWB'
# O labirinto entre R e N (ficava atras do castelo preto), na ordem em que as telas se emendam para os lados
MAZE = {15: 'd', 16: 'e', 14: 'c', 17: 'f'}
CUP_ROOMS = [r for r in NAMES if r in MAZE or NAMES[r].isupper() and NAMES[r] not in NO_ITEMS]
ABOUT = {'Y': 'yellow castle', 'W': 'white castle', 'B': 'black castle', 'y': 'inside the yellow castle (trophy goes here)',
         'w': 'inside the white castle (trophy goes here)', 'b': 'inside the black castle (trophy goes here)',
         'R': 'between the black castle and I'}
# As linhas sao passagens; cada sala ocupa uma letra
WORLD = r'''
                    b
                    |
                    B
                    |
                f---R
                    |
                    I
                    |
                    H
                    |
                F---G
                |
                E   y
                |   |
                |   Y
                |   |
                C---A---D
                        |
                        J
                        |
                    w   K
                    |   |
                    W   |   P
                    |   |   |
                    M---L---O
                    |       |
                    N---d   Q
'''.strip('\n')
OPPOSITE = {'N': 'S', 'S': 'N', 'W': 'E', 'E': 'W'}

regions = np.fromfile(D + 'regions.bin', '<i4').reshape(32, GH, GW)
tiles = np.fromfile(D + 'tiles.bin', 'u1').reshape(32, 24, 20)
time, exits, cup, spots = {}, defaultdict(set), None, {}
for line in open(D + 'map.txt'):
    k, *a = line.split()
    if k == 'time':
        time[int(a[0]), int(a[1])] = int(a[2]) / COST_PER_SECOND
    elif k == 'spot':
        spots[int(a[0])] = int(a[1]), int(a[2])
    elif k == 'cup':
        cup = [int(v) for v in a]
    elif k == 'exit':
        frm, to = int(a[0]), int(a[2])
        at = lambda n: (n // (GW * GH), n // GW % GH - 8, n % GW - 8)
        exits[at(frm)[0]].add((int(regions[at(frm)[0]].flat[frm % (GW * GH)]), a[1], at(to)[0], int(regions[at(to)[0]].flat[to % (GW * GH)])))
rooms = {v: k for k, v in NAMES.items()}
assert set(exits) <= set(NAMES), 'sala sem letra: %s' % (set(exits) - set(NAMES))


def blocks(r):
    """Cada bloco de 8x8: parede, ou a letra da passagem. Quem anda em colunas pares ou impares usa a mesma."""
    grid = [[' '] * 20 for _ in range(24)]
    parent = {}
    def find(v):
        while parent.setdefault(v, v) != v:
            v = parent[v]
        return v
    cell = defaultdict(set)
    for y in range(184):
        for x in range(160):
            v = int(regions[r, y + 8, x + 8])
            if v:
                for by in {y // 8, (y + 7) // 8}:
                    for bx in {x // 8, min(19, (x + 2) // 8)}:
                        cell[by, bx].add(v)
    for s in cell.values():
        s = list(s)
        for v in s[1:]:
            parent[find(v)] = find(s[0])
    letters = {}
    for by in range(24):
        for bx in range(20):
            if tiles[r, by, bx] > 127:
                grid[by][bx] = '#'
            elif cell[by, bx]:
                grid[by][bx] = letters.setdefault(find(min(cell[by, bx])), chr(97 + len(letters)))
    spot = None
    if r in CUP_ROOMS:
        x, y = spots.get(r, cup[:2])
        bx, by = (x + cup[2] // 2) // 8, (y + cup[3] // 2) // 8
        spot, grid[by][bx] = grid[by][bx], '*'
        assert spot.isalpha(), 'a taca nasce numa parede da sala ' + NAMES[r]
    return grid, {v: letters.get(find(v), '?') for v in list(parent) + [e[0] for e in exits[r]]}, spot


drawn = {r: blocks(r) for r in NAMES}

# O desenho do mundo tem de concordar com o jogo
lines = [l.ljust(40) for l in WORLD.split('\n')]
links = set()
for y, l in enumerate(lines):
    for x, c in enumerate(l):
        for dx, dy, bar, way in ((4, 0, '-', 'E'), (0, 1, '|', 'S')):
            if not c.isalpha():
                continue
            k = 1
            if way == 'E':
                if l[x + 1:x + 4] == '---':
                    links.add((c, 'E', l[x + 4]))
            else:
                while y + k < len(lines) and lines[y + k][x] == '|':
                    k += 1
                if k > 1:
                    links.add((c, 'S', lines[y + k][x]))
real = {(NAMES[r], way, NAMES[to]) for r in exits for _, way, to, _ in exits[r]}
for a, way, b in links:
    ok = (a, way, b) in real and ((b, OPPOSITE[way], a) in real)
    if not ok:
        sys.exit('ERRO: o desenho liga %s a %s por %s, mas o jogo nao: %s' % (a, b, way, sorted(x for x in real if x[0] in (a, b))))
both = links | {(b, OPPOSITE[w], a) for a, w, b in links}
extra = sorted(real - both)

out = ['MSX ADVENTURE - MAP OF THE NETWORK GAME', '',
       'Made by tools/asciimap/build.sh from the data of the game. Do not edit by hand.', '',
       '1. THE WORLD: one letter = one room', '', WORLD, '',
       'Y W B = in front of the yellow, white and black castles (players start here)',
       'y w b = inside those castles (the trophy scores here)',
       'R = between the black castle and I. The trophy can appear here, but no other item.',
       'f d = the two ends of the labyrinth between R and N, which also has screens c and e. See part 4.',
       '    The trophy can appear in the four of them, but no other item.',
       'All the others can receive the trophy and the other items. Lines are the main ways between rooms.', '',
       'Other exits, not drawn: side passages of the mazes. See in part 3 which passage of the room',
       'each one leads to.', '']
names = {'N': 'up', 'S': 'down', 'W': 'left', 'E': 'right'}
by = defaultdict(list)
for a, w, b in extra:
    by[a].append('%s to %s' % (names[w], b))
order = sorted(by, key=lambda c: (c.islower(), c))
out += ['  %s: %s' % (c, ', '.join(by[c])) for c in order]
out += ['', '2. HOW FAR IS EACH ROOM', '', 'Seconds of walking from the front of each castle to where the trophy appears, with no dragons and nothing carried.', '',
        '  Room  Yellow  White  Black  Closest', '  ----  ------  -----  -----  -------']
neutral = CUP_ROOMS
for r in sorted(neutral, key=NAMES.get):
    t = [time[s, r] for s in range(3)]
    out.append('  %s     %6.0f %6.0f %6.0f  %s' % (NAMES[r], *t, ('yellow', 'white', 'black')[t.index(min(t))]))
out.append('  %s %6.0f %6.0f %6.0f' % ('mean ', *[sum(time[s, r] for r in neutral) / len(neutral) for s in range(3)]))
out += ['', '3. THE ROOMS: one character = one block of 8x8 pixels', '',
        '# = wall. A letter = floor. In one room, blocks with the same letter are connected without leaving the room;',
        'different letters are separate passages. A blank is floor that nobody reaches on foot.',
        'Openings at the edges are the exits. The number of the room in the code is in brackets.', '']
for r in sorted(set(NAMES) - set(MAZE), key=lambda r: (NAMES[r].islower(), NAMES[r] not in 'YWB', NAMES[r])):
    grid, letter, spot = drawn[r]
    c = NAMES[r]
    out.append('ROOM %s [%d]%s' % (c, r, ' - ' + ABOUT[c] if c in ABOUT else ''))
    ways = defaultdict(set)
    for v, way, to, there in exits[r]:
        ways[letter[v]].add((way, NAMES[to], drawn[to][1].get(there, '?')))
    side = ['passage %s: %s' % (p, ', '.join('%s to %s(%s)' % (names[w], b, q) for w, b, q in sorted(ways[p], key=lambda e: ('NSWE'.index(e[0]), e)))) for p in sorted(ways)]
    if spot:
        side += ['', '* = the trophy, in passage ' + spot]
    text = [''.join(row) for row in grid]
    out += [('  %s   %s' % (text[i], side[i - 1] if 0 < i <= len(side) else '')).rstrip() for i in range(24)] + ['']


def maze():
    """As quatro telas lado a lado: # = parede, espaco = chao, : = chao onde nao se chega."""
    ids = list(MAZE)
    want = {('f', 'E', 'R'), ('f', 'E', 'd'), ('d', 'W', 'N'), ('d', 'W', 'f'), ('c', 'S', 'R'), ('d', 'E', 'e'), ('e', 'E', 'c'),
            ('c', 'E', 'f'), ('e', 'N', 'f'), ('c', 'N', 'd'), ('f', 'N', 'e'), ('d', 'S', 'c'), ('e', 'S', 'f'), ('f', 'S', 'e')}
    have = {(a, w, b) for a, w, b in real if a in MAZE.values()}
    have -= {(b, OPPOSITE[w], a) for a, w, b in want if a in MAZE.values() and b in MAZE.values()} - want
    assert have == want, 'o labirinto mudou: %s' % sorted(have ^ want)
    draw = lambda r, y: ''.join({'#': '#', '*': '*', ' ': ':'}.get(c, ' ') for c in drawn[r][0][y])
    left = lambda y: 'h ' if 2 <= y < 6 else '< ' if 10 <= y < 14 else '  '
    head = lambda f: ('       ' + '   '.join(f(r).center(20) for r in ids)).rstrip()
    out = ['4. THE LABYRINTH BETWEEN R AND N', '',
           '# = wall, blank = where players can walk, : = floor that nobody reaches, * = the trophy.',
           'The four screens join side by side as drawn. The marks at the two ends:', '',
           '  >  f joins the left side of R',
           '  <  d joins the right side of N',
           '  h  these two openings join each other, f to d', '',
           'Leaving by the top or by the bottom leads to the screen written there, in the same column.',
           'The bottom of c drops the player at the top of R, and there is no way back up.',
           'It is an invisible maze: the player sees only 3 blocks around.', '',
           head(lambda r: 'SCREEN %s [%d]' % (MAZE[r], r)), head(lambda r: dict(c='top: to d', d='top: wall', e='top: to f', f='top: to e')[MAZE[r]]), '']
    out += [('  %2d %s' % (y, left(y)) + '   '.join(draw(r, y) for r in ids) + ' ' + left(y).replace('<', '>')).rstrip() for y in range(24)]
    return out + ['', head(lambda r: 'bottom: to ' + dict(c='R', d='c', e='f', f='e')[MAZE[r]]), '']


out += maze()
open('docs/map.txt', 'w').write('\n'.join(out).rstrip() + '\n')
print('docs/map.txt pronto')
