#!/usr/bin/env python3
"""Copia para gen/ os modulos de rede, de contas e do VDP do MSXgl sem as funcoes que o jogo nao chama.

O linker inclui cada modulo inteiro, e no .COM faltam bytes. Uma funcao fica se for alcancada a partir
do jogo. Se algo que faz falta sair, o linker acusa.

Poe tambem a versao do jogo (arquivo VERSION) no lugar da versao do protocolo: assim o dono da sala recusa
quem tem outra. gen/net_party_pc.c e o modulo inteiro, para os robos.

uso: trim_net.py PASTA_DO_MSXGL PASTA_DE_SAIDA
"""
import re
import sys
from pathlib import Path

NET = Path(sys.argv[1]) / 'engine/src/network'
OUT = Path(sys.argv[2])
MODULES = {'net': NET / 'net.c', 'net_unapi': NET / 'net_unapi.c', 'net_party': NET / 'net_party.c',
           'math': NET.parent / 'math.c', 'vdp': NET.parent / 'vdp.c'}
ROOTS = [*sorted(Path('.').glob('*.c'))]
FUNCTION = re.compile(r'^[a-zA-Z][^\n;{}=#]*?\b(\w+)\([^\n;]*\)[^\n;]*\n\{\n.*?^\}\n', re.M | re.S)

words = lambda text: set(re.findall(r'\w+', re.sub(r'/\*.*?\*/|//[^\n]*', '', text, flags=re.S)))
source = {m: path.read_text() for m, path in MODULES.items()}
version = int(Path('VERSION').read_text())
assert 0 <= version <= 250
line = re.compile(r'^#define PARTY_VERSION\s+1$', re.M)
assert len(line.findall(source['net_party'])) == 1, 'o net_party do MSXgl mudou: reveja como a versao do jogo entra nele'
# 1 era de antes de haver versoes
source['net_party'] = line.sub('#ifndef PARTY_VERSION\n\t#define PARTY_VERSION\t\t\t%d\t\t// 2 + a versao do jogo\n#endif' % (2 + version), source['net_party'])
body, live = {}, set()
for path in ROOTS:
    live |= words(path.read_text())
for text in source.values():
    for f in FUNCTION.finditer(text):
        body[f.group(1)] = words(f.group(0)[f.group(0).index('\n'):])
    live |= {w for line in FUNCTION.sub('', text).splitlines()
             if not re.match(r'\s*(static |extern )?\w[\w \*]*\w+\([^;]*\)[^;]*;', line) for w in words(line)}
todo = [n for n in body if n in live]
keep = set()
while todo:
    name = todo.pop()
    if name not in keep:
        keep.add(name)
        todo += [n for n in body[name] if n in body]
def write(name, text):
    if not (OUT / name).exists() or (OUT / name).read_text() != text:
        (OUT / name).write_text(text)


write('version.h', '// Gerado por tools/trim_net.py do arquivo VERSION\n#define GAME_VERSION\t"%d"\n' % version)
write('net_party_pc.c', source['net_party'])
for m, text in source.items():
    text = FUNCTION.sub(lambda f: f.group(0) if f.group(1) in keep else '', text)
    text = '// Gerado por tools/trim_net.py a partir do MSXgl: nao edite\n' + text
    write('%s.c' % m, text)
print('MSXgl sem: ' + ', '.join(sorted(set(body) - keep)))
