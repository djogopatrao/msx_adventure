#!/usr/bin/env python3
"""Converte os dados do jogo (os mesmos arquivos da versao msxbas2rom) para o MSXgl.

Gera em gen/:
  data.c, data.h  tabelas de salas/objetos/prioridades (dos CSV) e telas, tiles e
                  sprites compactados com o Pletter
  music.asm       intro.akm e effects.akx com os ponteiros refeitos como simbolos
  music_dos.asm   o mesmo, na area que o .COM poe acima de 8000h

O Arkos Tracker exportou os dois arquivos de musica para o endereco 0x0100, e o formato
AKM usa ponteiros absolutos. Aqui o formato e percorrido para achar todos os ponteiros, e
cada um vira ".dw simbolo + deslocamento": o linker resolve.

Com a pasta do MSXgl, gera tambem a fonte da partida em rede e dos menus:
  smallfont.h     de 4x7, feita da Mini1 (4x6)

uso: gen_data.py <pletter> <pasta de saida> [pasta do MSXgl]
"""
import csv
import os
import re
import struct
import subprocess
import sys
import tempfile

GAME = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
AKM_BASE = 0x100
NUM_ROOMS = 32
NUM_OBJECTS = 19
MAP_W, MAP_H = 20, 24       # area de jogo; as colunas 20-31 sao o painel (title.csv)

# Mesma ordem dos FILE 1-26 do adventur.asc: o indice e (RL and 127)
LAYOUTS = (['adv.sc1'] + ['maze%xa.sc1' % i for i in range(16)] + ['rooms/easter.sc1',
           'temple/room_13.sc1', 'temple/room_11.sc1'] + ['rooms/maze4_%d.sc1' % i for i in range(6)])
# Telas e sprites de uma fase do editor (tools/editor/build_level.py, numa copia do jogo)
EXTRA = os.path.join(GAME, 'level')
LEVEL = os.path.isdir(EXTRA)
if LEVEL:
    NUM_OBJECTS += 2                                   # a chave e a fechadura verdes
    LAYOUTS += ['level/' + n for n in sorted(os.listdir(EXTRA)) if n.endswith('.sc1')]
ROOMS = ['ROOM0.CSV', 'ROOM1.CSV', 'ROOM2.CSV', 'ROOM3.csv']
OBJECTS = ['OBJECTS0.CSV', 'OBJECTS1.txt', 'OBJECTS2.CSV', 'objects3.CSV']


def read(name):
    with open(os.path.join(GAME, name), 'rb') as f:
        return f.read()


def read_csv(name, header=True):
    """Linhas de inteiros; a coluna 'texto' e as que passam do cabecalho sao comentario."""
    with open(os.path.join(GAME, name), encoding='utf-8', errors='replace', newline='') as f:
        rows = [r for r in csv.reader(f) if r and r[0].strip()]
    if not header:
        return [[int(c) for c in r] for r in rows]
    names = [c.strip().lower().lstrip("'") for c in rows[0]]
    used = [i for i, n in enumerate(names) if n != 'texto']
    return [[int(r[i]) for i in used] for r in rows[1:]]


def bload(name):
    """Conteudo de um arquivo BSAVE, sem o cabecalho de 7 bytes."""
    data = read(name)
    assert data[0] == 0xFE, name
    return data[7:]


# ---------------------------------------------------------------------------- graficos

def tiny_sprites(name):
    """Sprites do TinySprite (texto) -> padroes 16x16 do VDP, 32 bytes cada."""
    slots, cur = {}, None
    for line in read(name).decode('latin1').splitlines():
        line = line.strip()
        if line.startswith('#Slot'):
            cur = slots.setdefault(int(line.split()[1]), [])
        elif line and not line.startswith('!') and cur is not None:
            cur.append(line)
    out = bytearray()
    for i in range(max(slots) + 1):
        rows = slots.get(i, ['.' * 16] * 16)
        assert len(rows) == 16 and all(len(r) == 16 for r in rows), 'slot %d' % i
        for half in (0, 8):
            for r in rows:
                out.append(sum(0x80 >> b for b in range(8) if r[half + b] != '.'))
    return bytes(out)


def layout(name):
    scr = bload(name)
    return b''.join(scr[y * 32:y * 32 + MAP_W] for y in range(MAP_H))


CREDIT = ('#...#..####.#...#......##.',
          '##.##.#......#.#........#.',
          '#.#.#..###....#....####.#.',
          '#...#.....#..#.#..#...#.#.',
          '#...#.####..#...#..####.##',
          '......................#...',
          '...................###....')


def title_screen():
    """Tela de titulo com o credito do MSXgl no lugar do MSXBASTOROM (a arte original nao muda)."""
    vram = bytearray(bload('title/title.sc2')[:0x4000])
    left, top, right = 128, 184, 192
    for y in range(top, 192):
        for x in range(left, right):
            tile = vram[0x1800 + (y // 8) * 32 + x // 8]
            a = (y // 64) * 0x800 + tile * 8 + y % 8
            assert vram[0x2000 + a] == 0x1F        # fundo = 1 (preto), letras = 0 (branco)
            row, col = y - top - 1, x - left
            ink = 0 <= row < len(CREDIT) and 0 <= col < len(CREDIT[0]) and CREDIT[row][col] == '#'
            bit = 0x80 >> (x % 8)
            vram[a] = vram[a] & ~bit if ink else vram[a] | bit
    return bytes(vram)


def msxgl_font(root, name):
    """{caractere: linhas de 8 pontos} de uma fonte do MSXgl."""
    text = open(os.path.join(root, 'engine/content/font', name), encoding='latin1').read()
    text = re.sub(r'//[^\n]*|/\*.*?\*/', '', text[text.index('{'):text.index('};')])
    data = bytes(int(v, 16) for v in re.findall(r'0x([0-9A-Fa-f]{2})', text))
    height, first = data[0] & 15, data[2]
    return {first + i: data[4 + i * height:4 + (i + 1) * height] for i in range((len(data) - 4) // height)}


def small_font(root):
    """32 a 95, 3x5 pontos em 15 bits: 3 por linha, a de cima nos bits baixos. panel.c repete a 2a e a 4a linha."""
    font = msxgl_font(root, 'font_mgl_mini1.h')
    out = []
    for c in range(32, 96):
        rows = font.get(c, bytes(5)) if c > 32 else bytes(5)
        assert all(r & 0x1F == 0 for r in rows), chr(c)
        out.append(sum((r >> 5) << 3 * i for i, r in enumerate(rows)))
    return out


def count_sprites(font):
    """Das contagens da rede: 0 a 9 com a letra 4 vezes mais larga e 3 mais alta, e RESPAWN / IN... em dois."""
    def rows(c):
        return [font[ord(c) - 32] >> 3 * i & 7 for i in range(5)]
    out = bytearray()
    for c in '0123456789':
        lines = [sum(0xF000 >> 4 * b for b in range(3) if v & 4 >> b) for v in rows(c) for _ in range(3)] + [0]
        out += bytes(v >> 8 for v in lines) + bytes(v & 255 for v in lines)
    for half in (0, 4):
        lines = []
        for text in ('RESPAWN ', ' IN...  '):
            letters = [rows(c) for c in text[half:half + 4]]
            for i in (0, 1, 1, 2, 3, 3, 4):
                lines.append(sum(l[i] << 13 - 4 * k for k, l in enumerate(letters)))
            lines.append(0)
        out += bytes(v >> 8 for v in lines) + bytes(v & 255 for v in lines)
    return bytes(out)


def pack(pletter, data):
    with tempfile.TemporaryDirectory() as tmp:
        src, dst = os.path.join(tmp, 'a.bin'), os.path.join(tmp, 'a.plt')
        with open(src, 'wb') as f:
            f.write(data)
        subprocess.run([pletter, src, dst], check=True, stdout=subprocess.DEVNULL)
        with open(dst, 'rb') as f:
            return f.read()


# ------------------------------------------------------------------------------ musica

class Akm:
    def __init__(self, data):
        self.data, self.pointers, self.lengths = data, set(), []
        songs_end = self.word(0) - AKM_BASE        # a tabela de instrumentos vem logo depois
        self.pointer(0)
        for o in (2, 4):                           # arpejos e pitches: nao usados nesta musica
            assert self.word(o) == 0, 'tabelas de arpejo/pitch nao suportadas'
        table = songs_end
        first = self.word(table) - AKM_BASE        # e os instrumentos, depois da tabela
        for o in range(table, first, 2):
            self.instrument(self.pointer(o))
        for o in range(6, songs_end, 2):
            self.lengths.append(self.song(self.pointer(o)))

    def word(self, o):
        return struct.unpack_from('<H', self.data, o)[0]

    def pointer(self, o):
        target = self.word(o) - AKM_BASE
        assert 0 <= target < len(self.data), 'ponteiro invalido em %#x' % o
        self.pointers.add(o)
        return target

    def instrument(self, o):
        o += 1                                     # velocidade
        while True:
            b = self.data[o]
            o += 1
            kind = b & 3
            if kind == 0:                          # sem software nem hardware
                if b & 4:                          # fim: ponteiro do loop
                    self.pointer(o)
                    return
                o += b >> 7                        # ruido
            elif kind == 1:                        # software
                if b & 0x80:
                    o += 1 + (self.data[o] & 1)    # arpejo e ruido
                o += 2 * (b >> 6 & 1)              # pitch
            else:                                  # com envelope de hardware
                o += (b >> 7) + 2 * (b >> 2 & 1) + (2 if kind == 3 else 0)

    def song(self, o):
        """Marca os ponteiros da musica e devolve a duracao em ticks (ate o fim do linker)."""
        self.pointer(o)                            # indice de notas
        tracks = self.pointer(o + 2)
        speed, height, ticks, last = self.data[o + 4], 0, 0, -1
        o += 13
        while True:
            b = self.data[o]
            o += 1
            if b & 1:
                speed_or_end = self.data[o]
                o += 1
                if speed_or_end == 0:
                    self.pointer(o)
                    break
                speed = speed_or_end
            if b & 2:
                height = self.data[o]
                o += 1
            for ch in range(3):
                o += b >> (2 + 2 * ch) & 1         # transposicao
                if b >> (3 + 2 * ch) & 1:          # track: indice (1 byte) ou offset relativo (2)
                    if self.data[o] & 0x80:
                        last = max(last, self.data[o] & 0x7F)
                        o += 1
                    else:
                        o += 2
            ticks += speed * (height + 1)
        for i in range(last + 1):
            self.pointer(tracks + 2 * i)
        return ticks


def asm(label, data, pointers):
    out = ['_%s::' % label]
    o = 0
    while o < len(data):
        if o in pointers:
            out.append('\t.dw\t_%s + 0x%04X' % (label, struct.unpack_from('<H', data, o)[0] - AKM_BASE))
            o += 2
            continue
        run = []
        while o < len(data) and o not in pointers and len(run) < 16:
            run.append('0x%02X' % data[o])
            o += 1
        out.append('\t.db\t' + ', '.join(run))
    return '\n'.join(out)


# ------------------------------------------------------------------------------- saida

def c_bytes(name, data):
    lines = [', '.join('0x%02X' % b for b in data[i:i + 16]) for i in range(0, len(data), 16)]
    return 'const u8 %s[%d] =\n{\n\t%s\n};\n' % (name, len(data), ',\n\t'.join(lines))


def main():
    pletter, out = sys.argv[1:3]
    msxgl = sys.argv[3] if len(sys.argv) > 3 else None
    os.makedirs(out, exist_ok=True)
    c = ['// Gerado por tools/gen_data.py - nao editar\n#include "data.h"\n']
    # No .COM, o que so se usa ao montar uma tela ou uma fase vai compactado para um segmento da
    # memoria mapeada (assets.c), que aparece na pagina 1
    assets, places = bytearray(), []
    def asset(name, packed):
        places.append((name, 0x4000 + len(assets)))
        assets.extend(packed)
    levels = [bytearray() for _ in range(2 * len(ROOMS))]

    # Salas: rl,rc,rs,rn,re,ro,rf. As fases 0-2 tem 31 linhas; a sala 31 nao existe nelas.
    c.append('#if !(ADV_DOS)\n\nconst Room g_RoomData[NUM_LEVELS][NUM_ROOMS] =\n{')
    for name in ROOMS:
        rows = read_csv(name)
        assert len(rows) <= NUM_ROOMS and all(len(r) == 7 for r in rows), name
        rows += [[0] * 7] * (NUM_ROOMS - len(rows))
        levels[ROOMS.index(name)] += b''.join(struct.pack('<6BH', *r) for r in rows)
        c.append('\t{ // %s' % name)
        c += ['\t\t{ %3d, %2d, %2d, %2d, %2d, %2d, 0x%04X }, // %d' % (*r, i) for i, r in enumerate(rows)]
        c.append('\t},')
    c.append('};\n')

    # Objetos: ol,ox,oy,oc,os,oh,ow,oa,vx,vy
    c.append('const Object g_ObjectData[NUM_LEVELS][NUM_OBJECTS] =\n{')
    for name in OBJECTS:
        rows = read_csv(name)
        if LEVEL:                                          # as outras fases nao as tem
            rows += [[-1, 0, 0, 0, 0, 8, 8, 0, 0, 0]] * (NUM_OBJECTS - len(rows))
        assert len(rows) == NUM_OBJECTS and all(len(r) == 10 for r in rows), name
        c.append('\t{ // %s' % name)
        for i, (ol, ox, oy, oc, sp, oh, ow, oa, vx, vy) in enumerate(rows):
            c.append('\t\t{ %d, %d, %d, %d, %d, %d, %d, %d, %d, %d }, // %d'
                     % (ox, oy, oa, ol, vx, vy, oc, sp, oh, ow, i))
            levels[len(ROOMS) + OBJECTS.index(name)] += struct.pack('<hhh3b4B', ox, oy, oa, ol, vx, vy, oc, sp, oh, ow)
        c.append('\t},')
    c.append('};\n\n#endif\n')
    for i, data in enumerate(levels):
        asset('g_%sLevel%d' % (('Room', 'Object')[i // len(ROOMS)], i % len(ROOMS)), pack(pletter, bytes(data)))

    # Preferencias do ima (linha 4) e dos dragoes (7-9)
    pref = read_csv('obj_pref.csv')
    assert [r[0] for r in pref] == list(range(10))
    c.append('const u8 g_MagnetPref[NUM_MAGNET] = { %s };\n' % ', '.join(map(str, pref[4][1:] + [19] * LEVEL)))
    c.append('const i16 g_DragonPref[3][NUM_PREFS] =\n{')
    c += ['\t{ %s },' % ', '.join(map(str, pref[i][1:])) for i in (7, 8, 9)]
    c.append('};\n')
    flags = [r[0] for r in read_csv('ObjetoSalaFlag.csv')]
    c.append('const u8 g_RandomFlag[%d] = { %s };\n' % (len(flags), ', '.join(map(str, flags))))

    panel = read_csv('title.csv', header=False)
    assert len(panel) == 24 and all(len(r) == 12 for r in panel)
    assert all(r == panel[10] for r in panel[10:22])
    c.append(c_bytes('g_Panel', bytes(v for r in panel[:11] + panel[22:] for v in r)))

    c.append('#if !(ADV_DOS)\n')
    sizes = {}
    def blob(name, data):
        packed = pack(pletter, data)
        sizes[name] = (len(data), len(packed))
        c.append(c_bytes(name, packed))
        asset(name, packed)
    blob('g_TitleScreen', title_screen())
    blob('g_Tiles', bload('chars/advchr.sc1')[:0x800])
    blob('g_Sprites', tiny_sprites('adv16tiny.spr') + (count_sprites(small_font(msxgl)) if msxgl else b'')
         + (read('level/sprites.bin') if os.path.exists(os.path.join(EXTRA, 'sprites.bin')) else b''))
    for i, name in enumerate(LAYOUTS):
        c.append('// %s' % name)
        blob('g_Layout%d' % i, layout(name))
    c.append('#endif\n')
    c.append('const u8* const g_Layouts[%d] =\n{\n\t%s\n};\n'
             % (len(LAYOUTS), ', '.join('g_Layout%d' % i for i in range(len(LAYOUTS)))))

    song = Akm(read('music/intro.akm'))
    c.append('// Duracao de cada musica, em ticks do player (50 Hz)')
    c.append('const u16 g_SongLength[%d] = { %s };\n' % (len(song.lengths), ', '.join(map(str, song.lengths))))
    # Para os robos do PC (pc/): os mapas sem compactar
    with open(os.path.join(out, 'layouts.c'), 'w') as f:
        f.write('// Gerado por tools/gen_data.py - nao editar\nconst unsigned char g_RawLayouts[%d][%d] =\n{\n%s};\n'
                % (len(LAYOUTS), MAP_W * MAP_H, ''.join('\t{ %s },\n' % ', '.join(map(str, layout(n))) for n in LAYOUTS)))
    with open(os.path.join(out, 'data.c'), 'w') as f:
        f.write('\n'.join(c))

    if msxgl:
        with open(os.path.join(out, 'smallfont.h'), 'w') as f:
            f.write('// Gerado por tools/gen_data.py - nao editar. Da fonte Mini1 do MSXgl, de Guillaume "Aoineko" Blanchard (CC BY-SA)\n')
            f.write('static const u16 g_SmallFont[64] = { %s };\n' % ', '.join('0x%04X' % v for v in small_font(msxgl)))

    assert len(assets) <= 0x4000
    with open(os.path.join(out, 'assets.bin'), 'wb') as f:
        f.write(assets)
    with open(os.path.join(out, 'assets.h'), 'w') as f:
        f.write('// Gerado por tools/gen_data.py - nao editar\n#pragma once\n\n')
        f.writelines('#define %-16s ((const u8*)0x%04X)\n' % p for p in places)
        for kind in ('Room', 'Object'):
            f.write('#define %s_LEVELS { %s }\n' % (kind.upper(), ', '.join('g_%sLevel%d' % (kind, i) for i in range(len(ROOMS)))))

    # AKX: tabela de ponteiros ate o primeiro efeito; os efeitos nao tem ponteiros
    sfx = read('music/effects.akx')
    first = struct.unpack_from('<H', sfx)[0] - AKM_BASE
    for name, area in (('music.asm', '_CODE'), ('music_dos.asm', '_HIMEM')):
        with open(os.path.join(out, name), 'w') as f:
            f.write('; Gerado por tools/gen_data.py - nao editar\n\t.module music\n\t.area %s\n\n%s\n\n%s\n'
                    % (area, asm('g_Music', song.data, song.pointers), asm('g_Effects', sfx, set(range(0, first, 2)))))

    total = sum(p for _, p in sizes.values())
    print('gen_data: %d blocos, %d -> %d bytes; ponteiros AKM: %d'
          % (len(sizes), sum(r for r, _ in sizes.values()), total, len(song.pointers)))


if __name__ == '__main__':
    main()
