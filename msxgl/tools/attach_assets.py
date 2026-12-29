#!/usr/bin/env python3
"""Junta ao .COM os dados que ficam num segmento da memoria mapeada (ver assets.c).

uso: attach_assets.py adventure.com adventure.map assets.bin SAIDA PASTA_DO_SDCC

O arquivo fica: programa, carregador, dados. O comeco do programa passa a saltar para o carregador,
que copia os dados, desfaz o salto e volta. Depois disso, as variaveis ocupam o lugar dele.
"""
import os
import re
import subprocess
import sys
import tempfile

FILE_END = 0xD580           # o MSX-DOS 2 costuma ter memoria livre ate DA06h ou mais
LOADER = r'''
	.module loader
	.area _LOADER (ABS)
	.org	0x{org:04X}
	ld		hl, #first
	ld		de, #0x0100
	ld		bc, #3
	ldir
	ld		a, (0xFB20)			; ha BIOS estendido?
	rrca
	jr		nc, fail
	xor		a
	ld		de, #0x0402			; rotinas de memoria mapeada: HL = tabela
	call	0xFFCA
	ei
	or		a
	jr		z, fail
	push	hl
	xor		a					; segmento do programa: o DOS o libera no fim
	ld		b, a				; da mesma memoria que esta em uso
	call	jump
	pop		hl
	jr		c, fail
	ld		(0x{segment:04X}), a
	ld		de, #0x1E			; PUT_P1
	add		hl, de
	ld		(0x{put:04X} + 1), hl
	inc		hl					; GET_P1
	inc		hl
	inc		hl
	call	jump
	ld		(0x{program:04X}), a
	ld		a, (0x{segment:04X})
	call	0x{put:04X}
	ld		hl, #data
	ld		de, #0x4000
	ld		bc, #{size}
	ldir
	ld		a, (0x{program:04X})
	call	0x{put:04X}
	jp		0x0100
jump:
	jp		(hl)
fail:
	ld		de, #text
	ld		c, #9
	call	5
	ld		c, #0
	jp		5
first:
	.db		{first}
text:
	.ascii	"MSX-DOS 2 and 16 KB of free mapped memory are needed."
	.db		13, 10, 0x24
data:
'''


def main():
    com, mapa, assets, out, sdcc = sys.argv[1:]
    com, assets = open(com, 'rb').read(), open(assets, 'rb').read()
    s = {n: int(v, 16) for v, n in re.findall(r'\s([0-9A-F]{8})\s+(\w+)', open(mapa).read())}
    org = 0x100 + len(com)
    assert org == s['s__HIMEM'] + s['l__HIMEM'], 'o .COM devia terminar com a area HIMEM'
    text = LOADER.format(org=org, segment=s['_g_AssetSegment'], program=s['_g_ProgramSegment'], put=s['_Assets_PutP1'],
                         size=len(assets), first=', '.join(map(str, com[:3])))
    with tempfile.TemporaryDirectory() as tmp:
        open(tmp + '/loader.asm', 'w').write(text)
        subprocess.run([os.path.join(sdcc, 'sdasz80'), '-o', 'loader.rel', 'loader.asm'], cwd=tmp, check=True)
        subprocess.run([os.path.join(sdcc, 'sdldz80'), '-i', 'loader.ihx', 'loader.rel'], cwd=tmp, check=True, stdout=subprocess.DEVNULL)
        code = {}
        for line in open(tmp + '/loader.ihx'):
            n, a, kind = int(line[1:3], 16), int(line[3:7], 16), line[7:9]
            if kind == '00':
                code.update(enumerate(bytes.fromhex(line[9:9 + 2 * n]), a))
    loader = bytes(code[a] for a in range(org, org + len(code)))
    full = b'\xC3' + org.to_bytes(2, 'little') + com[3:] + loader + assets
    end = 0x100 + len(full)
    if end > FILE_END:
        sys.exit('ERRO: o arquivo passa do limite por %d bytes' % (end - FILE_END))
    open(out, 'wb').write(full)
    print('COM: arquivo ate 0x%04X, com %d bytes de dados para a memoria mapeada' % (end, len(assets)))


if __name__ == '__main__':
    main()
