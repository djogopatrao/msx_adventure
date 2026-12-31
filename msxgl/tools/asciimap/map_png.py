# Desenha docs/map.png com as paredes de verdade. Precisa do out/asciimap/tiles.bin, feito pelo build.sh desta pasta, do NumPy e do Pillow.
import os, numpy as np
from PIL import Image, ImageDraw, ImageFont
os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
W, H = 20, 24
T = np.fromfile('out/asciimap/tiles.bin', np.uint8).reshape(-1, H, W) > 127
F = lambda s, b=True: ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSans%s.ttf' % ('-Bold' if b else ''), s)
YELLOW, WHITE, BLACK, TIE, MAZE = '#e0a000', '#4a8fe0', '#3c3c3c', '#9a9a9a', '#8a6bbf'
INK, SOFT, PAPER = '#191919', '#666666', '#ffffff'
# letra: (sala, coluna, linha, cor das paredes)
R = {'b': (7, 1, 0, BLACK), 'B': (6, 1, 1, BLACK), 'R': (8, 1, 2, BLACK), 'I': (13, 1, 3, BLACK), 'H': (12, 1, 4, BLACK), 'G': (11, 1, 5, BLACK),
     'F': (10, 0, 5, YELLOW), 'E': (9, 0, 6, YELLOW), 'y': (0, 1, 6, YELLOW), 'Y': (1, 1, 7, YELLOW), 'C': (3, 0, 8, YELLOW), 'A': (2, 1, 8, YELLOW),
     'D': (4, 2, 8, YELLOW), 'J': (18, 2, 9, YELLOW), 'K': (19, 2, 10, WHITE), 'w': (27, 1, 10, WHITE), 'W': (22, 1, 11, WHITE), 'P': (25, 3, 11, TIE),
     'M': (21, 1, 12, WHITE), 'L': (20, 2, 12, WHITE), 'O': (24, 3, 12, WHITE), 'N': (23, 1, 13, WHITE), 'Q': (26, 3, 13, WHITE)}
LINKS = 'bB BR RI IH HG FG FE EC CA yY YA AD DJ JK KL wW WM ML LO PO OQ MN'.split()
CELL, GX, GY, X0, Y0 = 7, 44, 30, 190, 150
RW, RH = W * CELL, H * CELL
S = Image.new('RGB', (X0 + 4 * (RW + GX) + 240, Y0 + 14 * (RH + GY) + 30), PAPER)
d = ImageDraw.Draw(S)
at = lambda c, r: (X0 + c * (RW + GX), Y0 + r * (RH + GY))

def text(x, y, s, size, fill=INK, bold=True, anchor='mm', halo=0):
    d.text((x, y), s, font=F(size, bold), fill=fill, anchor=anchor, stroke_width=halo, stroke_fill=PAPER)

def room(n, x, y, color, letter, size=62, cell=CELL):
    d.rectangle((x, y, x + W * cell - 1, y + H * cell - 1), fill='#f4f1ea')
    for j in range(H):
        for i in range(W):
            if T[n][j, i]:
                d.rectangle((x + i * cell, y + j * cell, x + (i + 1) * cell - 1, y + (j + 1) * cell - 1), fill=color)
    text(x + W * cell / 2, y + H * cell / 2, letter, size, halo=6)

def trophy(n, x, y, cell=CELL, r=7):
    cx, cy = {8: (76, 153), 12: (76, 153), 13: (76, 153), 9: (88, 153), 10: (112, 25), 11: (16, 153), 16: (36, 153), 17: (20, 25)}.get(n, (51, 153))             # como em Scatter (world.c)
    px, py = x + (cx + 4) * cell / 8, y + (cy + 8) * cell / 8
    d.ellipse((px - r, py - r, px + r, py + r), fill='#e0218a', outline=PAPER, width=2)

for a, b in LINKS:
    (xa, ya), (xb, yb) = at(*R[a][1:3]), at(*R[b][1:3])
    d.line((xa + RW / 2, ya + RH / 2, xb + RW / 2, yb + RH / 2), fill='#b5b5b5', width=16)
# as pontas do labirinto: f a esquerda da R, d a direita da N
for l, s, go in (('R', -1, 'to f'), ('N', 1, 'to d')):
    x, y = at(*R[l][1:3]); x0 = x if s < 0 else x + RW; ym = y + RH / 2; x1 = x0 + s * 70
    d.line((x0, ym, x1, ym), fill=MAZE, width=16)
    d.rounded_rectangle((x1 - 40, ym - 22, x1 + 40, ym + 22), 10, fill=MAZE); text(x1, ym, go, 22, PAPER)
for l, (n, c, r, color) in R.items():
    x, y = at(c, r)
    room(n, x, y, color, l)
    if l not in 'bBwWyY':
        trophy(n, x, y)
for l, side, s in (('b', -1, 'black castle\n(inside)'), ('B', -1, 'black\nstarts here'), ('w', -1, 'white castle\n(inside)'), ('W', -1, 'white\nstarts here'),
                   ('y', 1, 'yellow castle\n(inside)'), ('Y', 1, 'yellow\nstarts here')):
    x, y = at(*R[l][1:3])
    d.multiline_text((x - 14 if side < 0 else x + RW + 14, y + RH / 2), s, font=F(18, False), fill=INK, anchor='rm' if side < 0 else 'lm', align='right' if side < 0 else 'left')

text(40, 50, 'MSX Adventure: map of the network game', 34, anchor='lm')
text(40, 94, 'Each block is one screen, with its real walls. North is up.', 20, SOFT, False, 'lm')
# legenda
lx, ly = at(2, 0); lx += 10
text(lx, ly + 6, 'Wall colour = nearest castle (walking time)', 18, anchor='lm')
for i, (c, s) in enumerate(((YELLOW, 'yellow castle'), (WHITE, 'white castle (drawn in blue)'), (BLACK, 'black castle'), (TIE, 'tie: yellow and white'), (MAZE, 'invisible labyrinth'))):
    d.rectangle((lx, ly + 32 + i * 30, lx + 24, ly + 52 + i * 30), fill=c); text(lx + 36, ly + 42 + i * 30, s, 18, INK, False, 'lm')
y = ly + 32 + 5 * 30 + 12
d.ellipse((lx + 5, y - 7, lx + 19, y + 7), fill='#e0218a'); text(lx + 36, y, 'where the trophy appears', 18, INK, False, 'lm')
d.line((lx, y + 32, lx + 26, y + 32), fill='#b5b5b5', width=14); text(lx + 36, y + 32, 'main way between two rooms', 18, INK, False, 'lm')
# o labirinto, os quatro lado a lado como na parte 4 do map.txt
ly = at(0, 2)[1] - 20; q = 4
text(lx, ly, 'The labyrinth between R and N', 18, anchor='lm')
for i, (l, n) in enumerate((('d', 15), ('e', 16), ('c', 14), ('f', 17))):
    room(n, lx + i * (W * q + 5), ly + 48, MAZE, l, 34, q); trophy(n, lx + i * (W * q + 5), ly + 48, q, 5)
text(lx, ly + 32, 'd: from N', 15, SOFT, False, 'lm'); text(lx + 4 * (W * q + 5) - 5, ly + 32, 'f: from R', 15, SOFT, False, 'rm')
d.multiline_text((lx, ly + 48 + H * q + 10), 'Players see only 3 blocks around them here.\nThe bottom of d leads to c, of c to e, of e to f.', font=F(15, False), fill=SOFT)
y = at(0, 3)[1] + 95
text(lx, y, 'Side passages, not drawn', 18, anchor='lm')
d.multiline_text((lx, y + 18), 'E - H   both sides\nF - I    left side of F\nG - I    right side of G\nI - F    right side of I\nI - G    left side of I\nJ - K   both sides', font=F(16, False), fill=INK, spacing=6)
S.save('docs/map.png'); print(S.size)
