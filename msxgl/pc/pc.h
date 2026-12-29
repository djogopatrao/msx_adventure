// MSX Adventure - robos no PC: o que os arquivos de pc/ dividem entre si e com o jogo
#pragma once
#include "msxgl.h"

// No lugar do gen/assets.h
extern const u8 g_TitleScreen[], g_Tiles[], g_Sprites[];
extern const Room	g_RoomData[NUM_LEVELS][NUM_ROOMS];
extern const Object	g_ObjectData[NUM_LEVELS][NUM_OBJECTS];
#define ROOM_LEVELS		{ (const u8*)g_RoomData[0], (const u8*)g_RoomData[1], (const u8*)g_RoomData[2], (const u8*)g_RoomData[3] }
#define OBJECT_LEVELS	{ (const u8*)g_ObjectData[0], (const u8*)g_ObjectData[1], (const u8*)g_ObjectData[2], (const u8*)g_ObjectData[3] }
void Data_UnpackToRAM(const u8* src, void* dst);
#define Data_UnpackToVRAM(src, dst)

typedef struct
{
	int host;					// este processo cria a sala
	int players;				// dono: comeca com este numero de jogadores
	int minutes;
	int level;					// 1 a 3
	int once;					// sai depois de uma partida
	int verbose;				// mostra os acontecimentos
	int debug;
	double speed;				// so para testes: tempo mais rapido
	const char* room;			// dono: nome; convidado: so entra nesta
	const char* msx[4];			// enderecos com que falar direto, alem do broadcast
	int msxs;
} PcOptions;
extern PcOptions g_Pc;

extern bool g_PcNoWait;			// Halt() nao espera

// brain.c
void Brain_Start();
u8   Brain_Keys();				// linha 8 do teclado
void Brain_OnEvent(u8 event, u8 a, u8 b);
void Pc_Say(const char* text);

extern u16 g_PcPort;			// a porta do jogo
#define PC_PORTS		16		// as deste PC: g_PcPort + 1 ate + PC_PORTS - 1
extern u16 g_PcMyPort;
