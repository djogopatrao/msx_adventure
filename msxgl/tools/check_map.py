#!/usr/bin/env python3
"""Confere no mapa do linker se a ROM e o .COM cabem na memoria.

No .COM, tudo o que a interrupcao usa tem de estar acima de 8000h: durante o H.TIMI a pagina 0
e o BIOS, e a pagina 1 pode ser a ROM da rede.
"""
import re
import sys

AKM_BUFFER, AKM_SIZE = 0xB700, 0x100
DATA, TPA_MIN, STACK = 0xB800, 0xD400, 0x300      # iguais ao project_config.js e game.h
RESIDENT = ('_Sound_Hook', '_Sound_OnVBlank', '_AKM_Update', '_AKM_Play', '_AKM_PlaySFX', '_g_Music',
            '_Data_UnpackToRAM', '_Data_UnpackToVRAM', '_Pletter_UnpackToVRAM', '_g_Rooms', '_g_Objects',
            '_g_Effects', '_g_NextHook', '_g_VBlank', '_g_AKM_Playing')
errors = []


def symbols(path):
    return {n: int(v, 16) for v, n in re.findall(r'\s([0-9A-F]{8})\s+(\w+)', open(path).read())}


def check(ok, text):
    if not ok:
        errors.append(text)


rom = symbols('out/adventure.map')
check(rom['_g_LastAddr'] <= 0xC000, 'a ROM passou de 32 KB')
print('ROM: %d bytes livres; RAM: ate 0x%04X' % (0xC000 - rom['_g_LastAddr'], rom['s__HEAP']))

if sys.argv[1:] != ['rom']:              # rom: so o cartucho
    com = symbols('out/%s/adventure.map' % (sys.argv[1] if len(sys.argv) > 1 else 'dos'))
    high = com['s__HIMEM'] + com['l__HIMEM']
    check(com['_g_LastAddr'] <= com['s__HIMEM'], 'o codigo do .COM chegou a area da interrupcao')
    check(com['s__HIMEM'] >= 0x8000 and high <= AKM_BUFFER, 'a area da interrupcao passou do buffer do player')
    check(com['s__DATA'] == DATA >= AKM_BUFFER + AKM_SIZE, 'as variaveis nao comecam onde deviam')
    check(com['s__HEAP'] + STACK <= TPA_MIN, 'as variaveis e a pilha passaram do limite')
    for name in RESIDENT:
        check(com[name] >= 0x8000, '%s ficou em %04Xh, abaixo de 8000h' % (name, com[name]))
    print('COM: codigo ate 0x%04X (%d livres); interrupcao ate 0x%04X; RAM ate 0x%04X'
          % (com['_g_LastAddr'], com['s__HIMEM'] - com['_g_LastAddr'], high, com['s__HEAP']))

for e in errors:
    print('ERRO: ' + e, file=sys.stderr)
sys.exit(1 if errors else 0)
