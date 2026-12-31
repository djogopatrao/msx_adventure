// MSX Adventure - estado e rotinas compartilhadas
// Based on code by Diogo Patrao - Rutabagagames
// https://github.com/djogopatrao/msx_adventure (GPL 3.0)
//
// Os comentarios "BASIC nnnn" apontam para as linhas do adventur.asc.
#pragma once

#include "data.h"

#ifndef ADV_DOS
	#define ADV_DOS		0		// 1 = .COM para o MSX-DOS (ver project_config.js)
#endif
#define ADV_TPA_MIN		0xD400	// no DOS: memoria livre ate aqui, com folga para a pilha

//-----------------------------------------------------------------------------
// Salas

#define LAYOUT_FIXED	0x80	// tela pronta; bits 0-6 = indice em g_Layouts
#define LAYOUT_CASTLE	0x80
#define LAYOUT_BITE		0x92	// (146) dragao gigante de boca fechada
#define LAYOUT_DRAGON	0x93	// (147) dragao gigante de boca aberta
#define EXIT_EAST		0x01
#define EXIT_WEST		0x02
#define EXIT_NORTH		0x04
#define EXIT_SOUTH		0x08
#define THIN_WALLS		0x10	// paredes laterais com linha preta

#define ROOM_CLOSED		0x0001	// castelo com a porta fechada
#define ROOM_DARK		0x0002	// labirinto invisivel
#define ROOM_NO_RANDOM	0x0080
#define ROOM_DOOR(r)	((r)->flags >> 8)

#define TILE_EMPTY		32
#define TILE_TELEPORT	42
#define TILE_DOT		46
#define TILE_WALL		128
#define TILE_THIN		136
#define TILE_LOGO		192		// daqui em diante e o logotipo
#define IS_WALL(t)		((t) > 127)

#define COLOR_TILES(t)	((t) >> 3)	// entrada da tabela de cores
#define COLOR_BG		14
#define COLORS(c)		((u8)(((c) << 4) | COLOR_BG))	// cor c sobre o fundo cinza

//-----------------------------------------------------------------------------
// Objetos

#define NONE			(-1)

enum OBJECTS
{
	OBJ_KEY_YELLOW = 0,
	OBJ_KEY_WHITE,
	OBJ_KEY_BLACK,
	OBJ_SWORD,
	OBJ_MAGNET,
	OBJ_CUP,
	OBJ_BRIDGE,
	OBJ_DRAGON,			// 7-9: amarelo, verde, vermelho
	OBJ_DRAGON_RED = 9,
	OBJ_BAT,
	OBJ_DOOR,			// 11-13, na ordem das chaves
	OBJ_DOOR_LAST = 13,
	OBJ_PORTAL,
	OBJ_DOT,
	OBJ_PORTAL2,
	OBJ_PORTAL3,
	OBJ_KEY_GREEN = 19,	// so nas fases do editor (ADV_LEVEL)
	OBJ_DOOR_GREEN,
};
#define IS_DRAGON(o)	((o) >= OBJ_DRAGON && (o) <= OBJ_DRAGON_RED)
#if (ADV_LEVEL)
	#define LAST_KEY		OBJ_KEY_GREEN
	#define LAST_DOOR		OBJ_DOOR_GREEN
	#define KEY_OF(d)		((d) == OBJ_DOOR_GREEN ? OBJ_KEY_GREEN : (d) - OBJ_DOOR)
	#define IS_DOOR(o)		(((o) >= OBJ_DOOR && (o) <= OBJ_DOOR_LAST) || (o) == OBJ_DOOR_GREEN)
#else
	#define LAST_KEY		OBJ_DOT
	#define LAST_DOOR		OBJ_DOOR_LAST
	#define KEY_OF(d)		((d) - OBJ_DOOR)
	#define IS_DOOR(o)		((o) >= OBJ_DOOR && (o) <= OBJ_DOOR_LAST)
#endif

// Object.attr dos dragoes (> 0: mordendo, contador)
#define DRAGON_CHASE	0
#define DRAGON_DEAD		(-1)
#define DRAGON_FULL		(-2)	// engoliu o jogador
// Object.attr do morcego (>= 0: objeto perseguido; < -1: voando, contador)
#define BAT_SEARCH		(-1)
#define BAT_FLY_TIME	(-300)
// Object.attr das portas (bits 0-7: sala de destino)
#define DOOR_OPEN		0x0100

#define SPR_DRAGON		9
#define SPR_DRAGON_BITE	12
#define SPR_DRAGON_DEAD	15
#define SPR_BAT_UP		24
#define SPR_BAT_DOWN	26
#define SPR_PORTAL		27
#define SPR_DIGIT		44		// 0 a 9, feitos pelo gen_data.py com a letra do painel
#define SPR_RESPAWN		54		// RESPAWN IN..., dois

#define SPRITE_HIDE_Y	207
#define TICK_VBLANKS	3		// o jogo anda uma vez a cada 3 interrupcoes

#define CURSOR_SPEED	4
#define BAT_SPEED		4
#define DRAGON_SPEED	2
#define MAGNET_SPEED	2

//-----------------------------------------------------------------------------
// Fim da fase (EG)

enum END_GAME
{
	END_NONE = 0,
	END_PORTAL,			// entrou num portal
	END_CUP,			// taca no castelo amarelo
	END_SELECT,			// F6
	END_QUIT,			// ESC, so no DOS
};

// Conquistas
enum AWARDS
{
	AWARD_PACIFIST = 0,	// terminou sem matar nenhum dragao
	AWARD_SLAYER,		// matou os tres dragoes
	AWARD_EASTER_EGG,
	AWARD_ATTRACTED,	// a taca foi atraida pelo ima
	AWARD_HOARDER,		// todos os objetos no castelo
	AWARD_OUTSOURCED,	// o morcego levou a taca
	AWARD_RIDE,			// passeou na barriga do dragao levado pelo morcego
	AWARD_GAME4,
	AWARD_MAX,
};

enum SONGS { SONG_TITLE = 0, SONG_PORTAL, SONG_VICTORY, SONG_SILENCE, SONG_PACMAN };
enum EFFECTS { SFX_DROP = 1, SFX_SWALLOW, SFX_GRAB, SFX_BITE, SFX_KILL, SFX_DOT };

//-----------------------------------------------------------------------------
// Estado

extern u8		g_Level;			// LV
extern Room		g_Rooms[NUM_ROOMS];
extern Object	g_Objects[NUM_OBJECTS];
extern u8		g_Frame;			// FR (0-59)
extern u8		g_EndGame;			// EG

extern u8		g_PlayerRoom;		// RP
extern i16		g_PlayerX;			// XP
extern i16		g_PlayerY;			// YP
extern i16		g_CursorX;			// UX: posicao antes da colisao
extern i16		g_CursorY;			// UY
extern i8		g_DirX;				// XD
extern i8		g_DirY;				// YD
extern i8		g_Held;				// OP: objeto carregado pelo jogador
extern i8		g_BatHeld;			// OM: objeto carregado pelo morcego
extern i8		g_Attracted;		// OO: objeto atraido pelo ima
extern bool		g_UpdatePriority;	// CALCULAPRIORIDADES
extern u8		g_DragonsKilled;	// DragoesMortos
extern i16		g_PacDots;			// PacDots

extern bool		g_NetGame;			// partida em rede: a sala nao desenha o painel
extern bool		g_BridgeSolid;		// a ponte esta na mao de outro jogador: barra em vez de dar passagem

extern volatile u8 g_VBlank;		// interrupcoes desde a ultima vez que foi zerado
extern bool		g_IsMSX2;			// SCREEN 4 e 8 sprites por linha; senao SCREEN 1 e 4
extern bool		g_Is50Hz;

//-----------------------------------------------------------------------------
// adventure.c

void WaitVBlank();
void ShowStep();					// mostra o passo e espera a hora do proximo
void DrawCursor();

// system_msx.c
bool System_Init();
void System_InstallHook();
void System_Exit();

// video.c
void Video_SetMode(bool title);		// apaga a tela; titulo na tela 2, jogo na 1
void Video_InitGame();
void Video_Flush(u8 part);			// terco do passo: 1 e 2 a caminho, 3 na posicao final
void Sprite_Set(u8 layer, i16 x, i16 y, u8 pattern, u8 color);
void Sprite_Hide(u8 layer);
void Video_SetColor(u8 tile, u8 color);
void Video_SetTileColor(u8 tile, u8 color);	// um so tile; no MSX1, nada
void Video_FlashColor(u8 color);	// todos os tiles de uma cor, ate o proximo Video_SetColor

// room.c
void Room_Init();
u8   Room_GetTile(i16 x, i16 y);	// em pixels
void Room_Show();
u8   Room_Next(u8 to, u8 from, u8 y);
void Room_OpenDoor();
void Room_UpdateDark();
void Room_SetThinWallColor();
void Pac_Prepare();
void Pac_Update(bool moved);
void Award_Give(u8 award);
void Award_CheckCup();

// object.c
bool Object_Collide(i8 a, u8 b);
void Object_Show(u8 id, i16 x, i16 y);
void Object_ShowInRoom(u8 id);
void Object_ShowAll();
void Object_ChangeRoom(u8 id);
void Object_UpdateDragonPriority();
void Object_UpdateMagnetPriority();
void Object_TouchDragon(u8 id);
void Object_MoveDragons();
void Object_MoveBat();
u8   Object_SteerBat();
void Object_MoveMagnet();

// sound.c
void Sound_Init();
void Sound_Hook();					// H.TIMI
void Sound_SetNextHook(const u8* hook);
void Sound_Silence();
void Sound_SetLoop(bool loop);
void Sound_PlaySong(u8 song);
void Sound_PlayEffect(u8 sfx, u8 channel);
