// MSX Adventure - jogadores que andam sozinhos, para treinar sem rede
//
// Um robo vai ao centro da sala, escolhe uma saida e segue por ela. Ignora paredes.
#include "netgame.h"
#include "math.h"

typedef struct { u8 dir, epoch, drops, wait; } Bot;

static Bot g_Bots[MAX_PLAYERS];

// As contas sao nas posicoes dos pacotes, de um byte
u8 Bot_Think(u8 slot, u8* data)
{
	Bot* bot = &g_Bots[slot];
	const Player* p = &g_Players[slot];
	u8 x = PACK_X(p->x), y = PACK_Y(p->y), room = p->room, move = 5;	// 5 = parado
	u8 random = Math_GetRandom8();

	if (bot->epoch != p->epoch)
	{
		bot->epoch = p->epoch;
		bot->dir = 1;				// nasce no castelo: sai pelo sul
	}
	if (p->flags & PF_ALIVE)
	{
		if (bot->wait)
			--bot->wait;
		else if ((move = bot->dir) == 4)		// indo ao centro
		{
			if (x > PACK_X(80))
				move = 2;
			else if (x < PACK_X(76))
				move = 3;
			else if (y > PACK_Y(92))
				move = 0;
			else if (y < PACK_Y(88))
				move = 1;
			else
			{
				bot->dir = random & 3;
				bot->wait = random >> 4;
			}
		}
		// Contas e comparacoes separadas: juntas, o SDCC as faz com sinal
		if (move == 0)
			y -= CURSOR_SPEED;
		else if (move == 1)
			y += CURSOR_SPEED;
		else if (move == 2)
			x -= CURSOR_SPEED;
		else if (move == 3)
			x += CURSOR_SPEED;
		u8 dir = 4;
		if (y < PACK_Y(0))
		{
			dir = 0;
			y += 184;
		}
		else if (y >= PACK_Y(184))
		{
			dir = 1;
			y -= 184;
		}
		else if (x < PACK_X(0))
		{
			dir = 2;
			x = PACK_X(156);
		}
		else if (x >= PACK_X(160))
		{
			dir = 3;
			x = PACK_X(0);
		}
		if (dir != 4)
		{
			room = World_OtherExit(room, dir);
			bot->dir = 4;
		}
		if (p->held != NONE && random == 0)
			++bot->drops;
	}
	static const u8 dirs[] = { PACK_DIR(0, -1), PACK_DIR(0, 1), PACK_DIR(-1, 0), PACK_DIR(1, 0), PACK_DIR(0, 0), PACK_DIR(0, 0) };
	*data++ = p->epoch;				// na ordem de IN_*
	*data++ = room;
	*data++ = x;
	*data++ = y;
	*data++ = dirs[move];
	*data = bot->drops;
	return IN_SIZE;
}
