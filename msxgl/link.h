// MSX Adventure - o que o jogo em rede precisa de uma "sala": e a unica porta para a rede
//
// link_party.c usa o network/net_party do MSXgl. link_stub.c e para os testes das regras.
//
// O dono da sala roda o jogo. O numero de cada jogador e a sua cor e o seu castelo, sorteados pelo dono ao comecar a
// partida; antes, e so a ordem de chegada. Estados podem se perder (um novo substitui o
// anterior); mensagens chegam a todos, inclusive a quem mandou, uma vez e em ordem.
// Quem sai nao volta a mesma partida; quem perde a rede, ou reinicia o MSX, volta.
#pragma once

#include "msxgl.h"

#define MAX_PLAYERS		3
#define NAME_SIZE		10		// 8 letras, um numero se o nome se repetir, e o zero
#define ROOM_NAME_SIZE	11
#define LINK_MAX_ROOMS	6
#define LINK_STATE_MAX	96		// bytes de um estado
#define LINK_INPUT_MAX	16		// bytes do que manda um convidado
#define LINK_MSG_MAX	44		// bytes de uma mensagem

enum LINK_STATUS
{
	LINK_OFF = 0,		// sem sala
	LINK_JOINING,
	LINK_LOBBY,			// na sala, esperando comecar
	LINK_PLAYING,
	LINK_REFUSED,		// sala cheia, ja comecou ou sumiu
	LINK_VERSION,		// o dono recusou: outra versao do jogo
	LINK_CLOSED,		// o dono saiu
};

typedef struct
{
	u8 id;
	u8 players;
	u8 minutes;			// opcao do jogo: duracao da partida
	c8 name[ROOM_NAME_SIZE];
	c8 host[NAME_SIZE];
} LinkRoom;

// Mensagem recebida de um jogador; data so vale durante a chamada
typedef void (*LinkMessageCB)(u8 from, const u8* data, u8 size);

void Link_Init(LinkMessageCB cb);		// pode demorar 10 s; sem rede, fica o treino
void Link_Close();
void Link_Update();						// a cada quadro, tambem nos menus
bool Link_IsPractice();					// sem rede: os outros jogadores sao robos
u8   Link_GetStatus();

void Link_ListRooms();					// comeca a procurar
u8   Link_GetRoomCount();
const LinkRoom* Link_GetRoom(u8 index);

void Link_Create(const c8* player, const c8* room, u8 minutes);
void Link_Join(const c8* player, u8 id);
void Link_Start();						// so o dono
void Link_Leave();

u8   Link_GetSlot();
bool Link_IsHost();
bool Link_IsPresent(u8 slot);
const c8* Link_GetName(u8 slot);
u8   Link_GetMinutes();

// Dono: para todos. Convidado: para o dono.
void Link_SendState(const u8* data, u8 size);
// Proximo estado recebido (NULL se nao ha); vale ate a proxima chamada
const u8* Link_ReceiveState(u8* from, u8* size);
bool Link_SendMessage(const u8* data, u8 size);	// FALSE = fila cheia, tente depois
