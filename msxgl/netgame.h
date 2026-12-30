// MSX Adventure - partida em rede: 3 jogadores, um por castelo
//
// Cada MSX anda com o proprio jogador (teclas, paredes, troca de sala) e manda a posicao. O dono
// da sala decide todo o resto (world.c) e manda o estado do mundo a cada passo.
#pragma once

#include "game.h"
#include "link.h"

#define NET_LEVEL		2			// mapa com os tres castelos
#define NUM_DRAGONS		3
#define NUM_MOVING		11			// objetos 0-10 vao no estado

// Regras, em segundos
#define COUNTDOWN		10			// ultimos segundos, em numeros grandes sobre o jogo; ate 10
#define RESPAWN_TIME	5
#define PROTECT_TIME	2			// depois de renascer
#define DRAGON_TIME		40			// de morto a vivo
#define DRAGON_BLINK	10			// pisca no fim desse tempo
#define DRAGON_IMMUNE	2
#define GUARD_RANGE		56			// pixels: o dragao avanca em quem chega a isto do que ele guarda
#define GUARD_SPEED		3
#define GUARD_TIME		60			// em volta da chave, ate se cansar
#define BORED_TIME		15			// e sem ligar para ela
#define IDLE_TIME		60			// taca ou ima sem ninguem tocar: o morcego vai buscar
#define DRAGON_CALL		5			// lutando ha este tempo, chama os outros
#define BODY_W			8			// distancia em que dois jogadores se barram
#define BODY_H			12
#define DRAGON_W		6			// o mesmo, com um dragao: metade dele mais metade do jogador
#define MOUTH_H			10			// boca aberta: as linhas 0 a 11
#define BITE_TIME		10			// passos da boca aberta ate fechar
#define BITE_TIME_RED	6
#define DEAD_Y			13			// morto: o corpo todo, linhas 0 a 33
#define DEAD_H			21
#define MAGNET_TIME		1			// perto do ima, ate soltar o objeto
#define MAGNET_RANGE	32			// pixels
#define MAGNET_STEP		4			// por passo; multiplo do passo do jogador, que assim nao sai da grade
#define MAGNET_FOLLOW	20			// distancia em que os objetos acompanham quem leva o ima

enum PLAYER_FLAGS
{
	PF_PRESENT	= 0x01,
	PF_ALIVE	= 0x02,
	PF_PULLED	= 0x04,				// atraido pelo ima de outro jogador
	PF_PROTECT	= 0x08,				// acabou de renascer
	PF_EATEN	= 0x10,				// na barriga de um dragao, ate renascer
};

enum SCORES { SCORE_TROPHY = 0, SCORE_MEDAL, SCORE_KILL, SCORE_DRAGON, SCORE_MAX };	// na ordem em que desempatam

// Medalhas de estilo: uma de cada por partida, para o primeiro que conseguir
enum MEDALS
{
	MEDAL_RIDE = 0,		// voou com o morcego, na barriga de um dragao
	MEDAL_OUTSOURCED,	// o morcego levou a taca ao castelo dele
	MEDAL_MAGNET,		// levou para casa a taca que puxou com o ima
	MEDAL_SLAYER,		// matou os tres dragoes
	MEDAL_COUNT,
};

typedef struct
{
	// Vai no estado
	u8  flags;
	u8  room;
	i16 x, y;
	i8  held;
	u8  epoch;						// muda quando o dono poe o jogador em outro lugar
	u8  score[SCORE_MAX];
	u8  wait;						// segundos ate renascer; logo depois do placar
	// So no dono
	i8  dirX, dirY;
	u8  dropCount;					// vezes que o jogador apertou o botao
	bool drop;
	i16 dx, dy;						// objeto carregado em relacao ao jogador
	i8  dropped;					// largou este e ainda nao se afastou
	u8  timer;						// passos para renascer, ou de protecao
	u8  pull;						// passos perto do ima
} Player;

enum DRAGON_VIEW { DV_CHASE = 0, DV_BITE, DV_FULL, DV_DEAD, DV_BLINK, DV_BLINK_FAST };

// Mensagens
enum { MSG_CHAT = 1, MSG_EVENT };
enum EVENTS
{
	EV_KILLED = 0,		// a morto por b
	EV_EATEN,			// a comido pelo dragao b
	EV_GOT_CUP,			// a pegou a taca
	EV_SCORED,			// a levou a taca para casa
	EV_SLAIN,			// a matou o dragao b
	EV_LOST,			// a perdeu um objeto para o ima de b
	EV_GATE,			// a abriu o castelo de b
	EV_REVIVED,			// o dragao b voltou
	EV_LEFT,			// a saiu
	EV_BACK,			// a voltou
	EV_PACK,			// dragoes cacando juntos
	EV_RIDE,			// a, na barriga de um dragao, voa com o morcego
	EV_MEDAL,			// a ganhou a medalha b
	EV_COUNT,
};

extern Player	g_Players[MAX_PLAYERS];
extern const u8	g_PlayerColor[MAX_PLAYERS];
extern u8		g_DragonView[NUM_DRAGONS];
extern u16		g_TimeLeft;			// segundos
extern bool		g_MatchOver;
extern u8		g_StepsPerSecond;

// netgame.c
void Net_Main();
void Net_Poll();
void Net_SendEvent(u8 event, u8 a, u8 b);
const c8* Net_GetName(u8 slot);		// vale tambem depois que o jogador sai

// world.c: so no dono
u8   World_Distance(i16 a, i16 b);	// ate 255; vale para todos
u8   World_HolderOf(u8 id);			// MAX_PLAYERS = ninguem; vale para todos
void World_Start(u8 minutes);
void World_Input(u8 slot, const u8* data, u8 size);
void World_Step(u8 vblanks);
u8   World_OtherExit(u8 room, u8 dir);

// Pacote do convidado para o dono
enum { IN_EPOCH = 0, IN_ROOM, IN_X, IN_Y, IN_DIR, IN_DROP, IN_SIZE };
#define PACK_X(x)		((u8)((x) + 64))
#define PACK_Y(y)		((u8)((y) + 40))
#define UNPACK_X(b)		((i16)(b) - 64)
#define UNPACK_Y(b)		((i16)(b) - 40)
#define PACK_DIR(x, y)	((u8)(((x) + 1) | (((y) + 1) << 2)))

// Peso do que se carrega: descansa um passo em cada tantos (0 = nenhum). Quanto menor, mais pesado.
#define WEIGHTS			{ 0, 0, 0, 12, 12, 5, 8, 0, 0, 0, 0 }	// chaves, espada, ima, taca, ponte, dragoes, morcego
extern bool g_Resting;				// neste passo o jogador deste MSX nao anda

// bots.c
u8   Bot_Think(u8 slot, u8* data);

// panel.c
void Panel_Init();
void Panel_Update();				// tempo e placar, so o que mudou
void Panel_AddText(const c8* text);	// um caractere de 1 a 15 muda a cor do que vem depois
void Panel_AddEvent(u8 event, u8 a, u8 b);
void Panel_ShowInput(const c8* text);	// NULL apaga
void Text_Print(u8 x, u8 y, const c8* text);		// nos menus; x em tiles, de duas letras cada
void Text_Fill(u8 x, u8 y, const c8* text, u8 width);	// e apaga ate completar width tiles
void Text_Start();					// tela nova: todos os tiles das letras livres
void Text_PrintNumber(u8 x, u8 y, u8 value);	// dois algarismos
void Text_SetColors();				// letras pretas, e as cores das marcas
void Text_SetLogoColors();
void Text_LoadMarks();				// quadradinhos com a cor de cada jogador, no lugar do logotipo
#define TILE_MARK(s)	((u8)(TILE_LOGO + (s) * 8))

// menu.c
u8   Key_Get();						// 0 = nenhuma
void Key_Clear();
enum KEYS { KEYB_BS = 8, KEYB_TAB = 9, KEYB_ENTER = 13, KEYB_ESC = 27, KEYB_RIGHT = 28, KEYB_LEFT, KEYB_UP, KEYB_DOWN, KEYB_DEL = 127 };
enum MENU_RESULT { MENU_QUIT = 0, MENU_REGULAR, MENU_NETWORK };
u8   Menu_Main();
bool Menu_Network();				// TRUE = a partida comecou
void Menu_ShowConnecting();
void Menu_Results();
extern c8 g_MyName[NAME_SIZE];

// adventure.c: partes do jogador usadas tambem aqui
void Game_LoadNetLevel();
void Player_ReadInput();
bool Player_IsTrigger();
u8   Player_ReadMenuJoystick();		// como tecla
void Player_ResetWalk();
void Player_CheckWalls(bool moving);
void Player_ChangeRoom();
