// MSX Adventure - tabelas geradas por tools/gen_data.py (gen/data.c e gen/music.asm)
#pragma once

#include "msxgl.h"

#define NUM_LEVELS		4
#define NUM_ROOMS		32
#ifndef ADV_LEVEL
	#define ADV_LEVEL	0		// 1 = fase do editor (tools/editor): mais uma chave e uma fechadura, verdes
#endif
#define NUM_OBJECTS		(19 + 2 * ADV_LEVEL)
#define NUM_PREFS		6
#define NUM_MAGNET		(NUM_PREFS + ADV_LEVEL)
#define NUM_RANDOM		11		// objetos 0-10 mudam de sala no jogo 3
#define MAP_W			20		// area de jogo, em tiles
#define MAP_H			24
#define PANEL_W			12		// logotipo e quadro, a direita
#define PANEL_ROWS		13		// as linhas 10 a 21, do meio do quadro, sao iguais: so a 10 esta na tabela
#define PANEL_ROW(y)	(g_Panel + (((y) <= 10) ? (y) : ((y) < 22) ? 10 : (y) - 11) * PANEL_W)

// Sala (ROOMn.CSV)
typedef struct
{
	u8  layout;		// RL: LAYOUT_FIXED + tela pronta, ou bits EXIT_*
	u8  color;		// RC: cor das paredes
	u8  south;		// RS
	u8  north;		// RN
	u8  east;		// RE
	u8  west;		// RO
	u16 flags;		// RF: ROOM_*; bits 8-15 = objeto porta do castelo
} Room;

// Objeto (OBJECTSn.CSV)
typedef struct
{
	i16 x, y;		// OX, OY
	i16 attr;		// OA: depende do objeto (ver README)
	i8  room;		// OL (-1 = nenhuma)
	i8  vx, vy;		// VX, VY
	u8  color;		// OC
	u8  sprite;		// OS
	u8  h, w;		// OH, OW
} Object;

extern const u8			g_MagnetPref[NUM_MAGNET];
extern const i16		g_DragonPref[3][NUM_PREFS];
extern const u8			g_RandomFlag[NUM_RANDOM];
extern const u8			g_Panel[PANEL_ROWS * PANEL_W];
extern const u8* const	g_Layouts[];

// Dados compactados. No .COM ficam num segmento da memoria mapeada: so estas funcoes chegam a eles,
// e o destino na RAM tem de estar fora da pagina 1.
#if (ADV_PC)
#include "pc/pc.h"			// robos no PC (pc/README.md)
#elif (ADV_DOS)
#include "gen/assets.h"
void Data_UnpackToRAM(const u8* src, void* dst);
void Data_UnpackToVRAM(const u8* src, u16 dst);
#else
extern const u8			g_TitleScreen[];
extern const u8			g_Tiles[];
extern const u8			g_Sprites[];
extern const Room		g_RoomData[NUM_LEVELS][NUM_ROOMS];
extern const Object		g_ObjectData[NUM_LEVELS][NUM_OBJECTS];
#include "compress/pletter.h"
#define Data_UnpackToRAM(src, dst)	Pletter_UnpackToRAM(src, dst)
#define Data_UnpackToVRAM(src, dst)	Pletter_UnpackToVRAM(src, dst)
#endif

extern const u16		g_SongLength[];
extern const u8			g_Music[];
extern const u8			g_Effects[];
