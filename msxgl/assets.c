// MSX Adventure (.COM) - dados compactados no segmento da memoria mapeada
//
// tools/attach_assets.py poe os dados no fim do .COM, com um programa que os copia para o segmento
// antes de o jogo comecar e preenche as variaveis abaixo. Este arquivo fica acima de 8000h: enquanto
// o segmento esta na pagina 1, nada do que esta nela pode ser usado. A interrupcao nao usa.
#pragma codeseg HIMEM
#pragma constseg HIMEM
#include "compress/pletter.c"
#include "data.h"

// Fora do _DATA, que o crt0 zera
void Assets_Variables() __naked
{
__asm
_g_AssetSegment::	.db	0		; segmento com os dados
_g_ProgramSegment::	.db	0		; o que estava na pagina 1
_Assets_PutP1::		jp	0		; PUT_P1 do MSX-DOS 2: segmento em A
__endasm;
}

static void MapData() __naked
{
__asm
	ld		a, (_g_AssetSegment)
	jp		_Assets_PutP1
__endasm;
}

static void MapProgram() __naked
{
__asm
	ld		a, (_g_ProgramSegment)
	jp		_Assets_PutP1
__endasm;
}

void Data_UnpackToRAM(const u8* src, void* dst)
{
	MapData();
	Pletter_UnpackToRAM(src, dst);
	MapProgram();
}

void Data_UnpackToVRAM(const u8* src, u16 dst)
{
	MapData();
	Pletter_UnpackToVRAM(src, dst);
	MapProgram();
}
