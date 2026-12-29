// MSX Adventure - jogadores que andam sozinhos, para treinar sem rede
//
// Um robo vai ao centro da sala, escolhe uma saida e segue por ela. Ignora paredes.
#include "netgame.h"
#include "math.h"

typedef struct { u8 dir, epoch, drops, wait; } Bot;

static Bot g_Bots[MAX_PLAYERS];

u8 Bot_Think(u8 slot, u8* data)
{
	Bot* bot = &g_Bots[slot];
	const Player* p = &g_Players[slot];
	i16 x = p->x, y = p->y;
	u8 room = p->room;
	i8 dx = 0, dy = 0;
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
		else if (bot->dir == 4)		// indo ao centro
		{
			dx = (x > 80) ? -1 : (x < 76);
			dy = (y > 92) ? -1 : (y < 88);
			if (dx == 0 && dy == 0)
			{
				bot->dir = random & 3;
				bot->wait = random >> 4;
			}
		}
		else if (bot->dir < 2)
			dy = bot->dir ? 1 : -1;
		else
			dx = (bot->dir == 2) ? -1 : 1;
		x += dx * CURSOR_SPEED;
		y += dy * CURSOR_SPEED;

		u8 dir = 4;
		if (y < 0)			{ dir = 0; y += 184; }
		else if (y >= 184)	{ dir = 1; y -= 184; }
		else if (x < 0)		{ dir = 2; x = 156; }
		else if (x >= 160)	{ dir = 3; x = 0; }
		if (dir != 4)
		{
			room = World_OtherExit(room, dir);
			bot->dir = 4;
		}
		if (p->held != NONE && random == 0)
			++bot->drops;
	}
	data[IN_EPOCH] = p->epoch;
	data[IN_ROOM] = room;
	data[IN_X] = PACK_X(x);
	data[IN_Y] = PACK_Y(y);
	data[IN_DIR] = PACK_DIR(dx, dy);
	data[IN_DROP] = bot->drops;
	return IN_SIZE;
}
