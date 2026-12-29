"""Le o painel da partida em rede, de letras de 4x7 desenhadas nos tiles (panel.c)."""
import os, re

HERE = os.path.dirname(os.path.abspath(__file__))
_font = [int(v, 16) for v in re.findall(r'0x(\w{4})', open(os.path.join(HERE, '..', 'gen', 'smallfont.h')).read())]
_chars = {}
for i, v in enumerate(_font):
    r = [v >> 3 * k & 7 for k in range(5)]
    _chars.setdefault((r[0], r[1], r[1], r[2], r[3], r[3], r[4], 0), chr(32 + i))
_same = {chr(32 + i): c for i, v in enumerate(_font)
         for c in [_chars[tuple((v >> 3 * k & 7) for k in (0, 1, 1, 2, 3, 3, 4)) + (0,)]]}
MARKS = (192, 200, 208)


def plain(text):
    """O texto como read() o devolve: letras de desenho igual viram a mesma."""
    return ''.join(_same.get(c, c) for c in text.upper())


def read(names, tiles):
    """24 linhas de 22 letras; names = mapa de 768 bytes, tiles = os 2 KB de desenhos."""
    out = []
    for y in range(24):
        line = ''
        for t in names[y * 32 + 21:y * 32 + 32]:
            if t in MARKS:
                line += '%d>' % MARKS.index(t)
                continue
            if t == 17:
                line += '--'
                continue
            rows = tiles[t * 8:t * 8 + 8]
            line += _chars.get(tuple(v >> 5 for v in rows), '~') + _chars.get(tuple(v >> 1 & 7 for v in rows), '~')
        out.append(line)
    return out


class Text(str):
    """Texto lido da tela: procurar nele leva em conta as letras de desenho igual."""
    def __contains__(self, what):
        return str.__contains__(self, plain(what))


def menu(names, tiles):
    """24 linhas de 64 letras dos menus."""
    out = []
    for y in range(24):
        line = ''
        for t in names[y * 32:y * 32 + 32]:
            rows = tiles[t * 8:t * 8 + 8]
            line += '  ' if t == 32 else '--' if t == 17 else '%d>' % MARKS.index(t) if t in MARKS else \
                _chars.get(tuple(v >> 5 for v in rows), '~') + _chars.get(tuple(v >> 1 & 7 for v in rows), '~')
        out.append(Text(line))
    return out


def log(panel):
    return ' '.join(' '.join(panel[8:21]).split())


if __name__ == '__main__':
    print({c: d for c, d in _same.items() if c != d})
