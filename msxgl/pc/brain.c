// MSX Adventure - robos no PC: as decisoes
//
// O robo so aperta as setas e o botao; quem anda e o codigo do jogo. A cada poucos passos ele
// calcula o caminho mais barato ate cada ponto do mapa (Dijkstra sobre todas as salas), em que
// chegar perto de dragoes ou da espada de outro custa caro, e escolhe para onde ir.
//
// Ele so sabe o que uma pessoa saberia: o que esta na sua sala, onde viu cada objeto pela ultima vez
// e o que dizem as mensagens (ver Look). O mapa e as portas, que todos conhecem, ele tem desde o inicio.
#include <stdio.h>
#include <stdlib.h>
#include "netgame.h"

#define GW			176				// x de -8 a 167, y de -8 a 199
#define GH			208
#define NODES		(NUM_ROOMS * GW * GH)
#define NODE(r, x, y)	(((r) * GH + (y) + 8) * GW + (x) + 8)
#define FAR			1000000000
#define BUCKETS		1024			// potencia de 2, maior que o passo mais caro
#define POOL		4000000

typedef struct { int room, x, y; } Pos;
typedef struct { int dx, dy, held; } Load;	// o que o jogador carrega, e onde

enum { GOAL_HOME = NUM_MOVING, GOAL_GATE, GOAL_KILL, GOAL_NEAR = GOAL_KILL + MAX_PLAYERS, GOAL_SLAY = GOAL_NEAR + MAX_PLAYERS,
	GOAL_ROOM = GOAL_SLAY + NUM_DRAGONS, GOAL_MAX = GOAL_ROOM + NUM_ROOMS };
static const char* const g_ObjectName[NUM_MOVING] = { "yellow key", "white key", "black key", "sword", "magnet", "trophy", "bridge", "", "", "", "bat" };

static u8 g_RoomTiles[NUM_ROOMS][MAP_H][MAP_W];
static u8 g_Doors;
static int g_Cost[NODES], g_From[NODES];
static int g_Heads[BUCKETS];
static struct { int node, next; } g_Pool[POOL];
static int g_GoalCost[GOAL_MAX], g_GoalNode[GOAL_MAX];
static int g_Path[8192], g_PathSize, g_PathPos;
static int g_Wander = -1, g_Think, g_Stuck, g_Last, g_Pause, g_Random, g_RandomDir;
static int g_Goal;
static int g_CarrierHome;			// passos que faltam para quem leva a taca

// O que o robo sabe do mundo: os outros jogadores, os dragoes e o morcego, so se estao na sala dele
static Object k_Objects[NUM_OBJECTS];
static Player k_Players[MAX_PLAYERS];	// held vale tambem para quem saiu de vista: quem leva o que
static u8 k_DragonView[NUM_DRAGONS];

static int Me() { return Link_GetSlot(); }
static int Castle(int s) { return k_Objects[OBJ_DOOR + s].room; }
static int Inside(int s) { return (u8)k_Objects[OBJ_DOOR + s].attr; }
static bool Active(int s) { return (k_Players[s].flags & (PF_PRESENT | PF_ALIVE)) == (PF_PRESENT | PF_ALIVE); }
static bool Alive(int d) { return k_DragonView[d] < DV_DEAD; }

static int Holder(int id)
{
	int s = 0;
	while (s < MAX_PLAYERS && k_Players[s].held != id)
		++s;
	return s;
}

//-----------------------------------------------------------------------------
// Mapa e movimento: as mesmas contas de CheckWalls, ChangePlayerRoom e EnterCastle

static void ReadMap()
{
	u8 room = g_PlayerRoom;
	g_PcNoWait = TRUE;
	for (int r = 0; r < NUM_ROOMS; ++r)
	{
		g_PlayerRoom = r;
		Room_Show();
		for (int y = 0; y < MAP_H; ++y)
			for (int x = 0; x < MAP_W; ++x)
				g_RoomTiles[r][y][x] = Room_GetTile(x * 8, y * 8);
	}
	g_PlayerRoom = room;
	Room_Show();
	g_PcNoWait = FALSE;
}

static u8 Doors()
{
	u8 doors = 0;
	for (int s = 0; s < MAX_PLAYERS; ++s)
		doors |= ((k_Objects[OBJ_DOOR + s].attr & DOOR_OPEN) != 0) << s;
	return doors;
}

static bool Wall(int r, int x, int y)
{
	x = (x < 0) ? 0 : x >> 3;
	y = (y < 0) ? 0 : y >> 3;
	if (y >= MAP_H)
		return FALSE;
	return IS_WALL(x < MAP_W ? g_RoomTiles[r][y][x] : PANEL_ROW(y)[x - MAP_W]);
}

static bool Solid(int x, int y)		// no painel
{
	y = (y < 0) ? 0 : y >> 3;
	u8 tile = (y < MAP_H) ? PANEL_ROW(y)[(x >> 3) - MAP_W] : TILE_EMPTY;
	return IS_WALL(tile) && tile < TILE_LOGO;
}

static bool Blocked(int r, int x, int y)
{
	return Wall(r, x, y) || Wall(r, x + 2, y) || Wall(r, x, y + 7) || Wall(r, x + 2, y + 7);
}

static bool InBridge(const Pos* p)
{
	const Object* o = &k_Objects[OBJ_BRIDGE];
	return o->room == p->room && p->x + 4 > o->x && p->x <= o->x + 40 && p->y + 8 > o->y && p->y < o->y + 48;
}

static bool Overlaps(int x1, int y1, int w1, int h1, int x2, int y2, int w2, int h2)
{
	return y1 + h1 >= y2 && y1 <= y2 + h2 && x1 + w1 > x2 && x1 <= x2 + w2;
}

static const i8 g_StepX[8] = { 0, 0, -1, 1, -1, 1, -1, 1 };
static const i8 g_StepY[8] = { -1, 1, 0, 0, -1, -1, 1, 1 };

// Um passo do jogador slot. FALSE = nao da
static bool Step(int slot, Pos* p, int dir)
{
	Pos old = *p;
	int dx = g_StepX[dir], dy = g_StepY[dir], r = p->room;
	int x = p->x + dx * CURSOR_SPEED, y = p->y + dy * CURSOR_SPEED;
	if (dx && dy)
	{
		// Na diagonal, so em campo aberto
		if (x < 0 || x >= 160 || y < 0 || y >= 184 || Blocked(r, x, y) || Blocked(r, p->x, y) || Blocked(r, x, p->y))
			return FALSE;
		for (int s = 0; s < MAX_PLAYERS; ++s)
			if (Castle(s) == r && x > 60 && x < 96 && y > 104 && y < 156)
				return FALSE;
	}
	else if (dx)
	{
		int side = dx < 0 ? x : x + 2;
		bool panel = (side >= 160);			// andando para a direita, o logotipo nao barra
		if (!(dx < 0 && r == 3 && x <= 0) && !(panel && !Solid(side, y) && !Solid(side, y + 7))
			&& (Wall(r, side, y) || Wall(r, side, y + 7)))
			return FALSE;
	}
	else
	{
		int side = dy < 0 ? y : y + 7;
		if (Wall(r, x, side) || Wall(r, x + 2, side))
			return FALSE;
	}
	p->x = x;
	p->y = y;
	int bridge = Holder(OBJ_BRIDGE);
	if (bridge != MAX_PLAYERS && bridge != slot && InBridge(p) && !InBridge(&old))
		return FALSE;
	for (int s = 0; s < MAX_PLAYERS; ++s)		// os outros barram, mas da para se afastar
	{
		const Player* q = &k_Players[s];
		if (s == slot || !Active(s) || q->room != r)
			continue;
		int ax = abs(x - q->x), ay = abs(y - q->y);
		if (ax < BODY_W && ay < BODY_H && (ax < abs(old.x - q->x) || ay < abs(old.y - q->y)))
			return FALSE;
	}
	for (int d = 0; d < NUM_DRAGONS; ++d)		// e os dragoes mortos, e as bocas abertas
	{
		const Object* o = &k_Objects[OBJ_DRAGON + d];
		if (o->room != r || (Alive(d) && k_DragonView[d] != DV_BITE))
			continue;
		int cx = o->x + 2, cy = o->y + (Alive(d) ? 2 : DEAD_Y), h = Alive(d) ? MOUTH_H : DEAD_H;
		int ax = abs(x - cx), ay = abs(y - cy);
		if (ax < DRAGON_W && ay < h && (ax < abs(old.x - cx) || ay < abs(old.y - cy)))
			return FALSE;
	}

	const Room* room = &g_Rooms[r];
	if (y >= 184)
	{
		p->room = room->south;
		p->y -= 184;
		const Room* next = &g_Rooms[p->room];
		if (next->layout == LAYOUT_CASTLE && (u8)k_Objects[ROOM_DOOR(next)].attr == r)
		{
			p->x = 78;
			p->y = (k_Objects[ROOM_DOOR(next)].attr & DOOR_OPEN) ? 120 : 144;
		}
	}
	else if (y < 0)
	{
		p->room = room->north;
		p->y += 184;
	}
	else if (x >= 160)
	{
		p->room = Room_Next(room->east, r, p->y);
		p->x = 0;
	}
	else if (x < 0)
	{
		p->room = Room_Next(room->west, r, p->y);
		p->x = 156;
	}
	if (p->room != r)
		return !Blocked(p->room, p->x, p->y);		// dentro da parede, o jogo devolve ou prende

	for (int s = 0; s < MAX_PLAYERS; ++s)
	{
		const Object* door = &k_Objects[OBJ_DOOR + s];
		if (door->room != r)
			continue;
		bool enter = (door->attr & DOOR_OPEN) ? Overlaps(p->x, p->y, 4, 8, door->x, door->y, door->w, door->h)
			: (s == slot && dy < 0 && p->x + 4 > 72 && p->x < 88 && p->y >= 136 && p->y <= 148);
		if (enter)
			*p = (Pos){ Inside(s), 78, 180 };
	}
	return TRUE;
}

//-----------------------------------------------------------------------------
// O que se sabe

#define BELIEF_TIME		60			// segundos em que ainda acha que alguem leva algo, sem o ver

static int g_Now;					// passos
static int g_SeenAt[NUM_ROOMS];		// quando viu cada sala
static int g_CupLost;				// desde quando nao sabe da taca
static int g_Sweep;					// vezes que ja procurou em todas as salas
static int g_HeldAt[MAX_PLAYERS];	// quando soube do que cada um leva
// Ao sair de uma sala o robo esquece o dragao que o fez sair, e voltaria sem fim. Mas lembra de quantas
// vezes ja entrou nela sem que nada mudasse: a cada vez, tem menos medo.
static int g_Entries[NUM_ROOMS];
#define PATIENCE			2			// entradas com todo o medo

static void LoseCup()
{
	k_Objects[OBJ_CUP].room = NONE;
	g_CupLost = g_Now;
	g_Sweep = 0;
}

// s nao leva mais nada, ou nao se sabe
static void Unburden(int s)
{
	if (k_Players[s].held == OBJ_CUP && k_Objects[OBJ_CUP].room < 0)
		LoseCup();
	k_Players[s].held = NONE;
}

// De uma sala se ve por onde algo saiu, e portanto para onde foi
static bool Leads(int from, int to)
{
	for (int s = 0; s < MAX_PLAYERS; ++s)
		if ((Castle(s) == from && Inside(s) == to) || (Castle(s) == to && Inside(s) == from))
			return TRUE;
	for (int dir = 0; dir < 4; ++dir)
		if (to != from && World_OtherExit(from, dir) == to)
			return TRUE;
	return (from == 15 && to == 17) || (from == 17 && to == 15);		// ver Room_Next
}

// Uma vez por passo: olha a sala e atualiza a memoria
static void Look()
{
	int me = Me(), room = g_PlayerRoom;
	static int lastRoom;
	++g_Now;
	for (int s = 0; s < MAX_PLAYERS; ++s)
	{
		k_Objects[OBJ_DOOR + s] = g_Objects[OBJ_DOOR + s];		// as mensagens contam quais abriram
		const Player* p = &g_Players[s];
		if (s == me || (p->room == room && (p->flags & (PF_ALIVE | PF_EATEN))))
		{
			k_Players[s] = *p;
			g_HeldAt[s] = g_Now;
			continue;
		}
		k_Players[s].flags = 0;
		if (k_Players[s].held != NONE && g_Now - g_HeldAt[s] > BELIEF_TIME * g_StepsPerSecond)
			Unburden(s);
	}
	for (int id = 0; id <= OBJ_BAT; ++id)
	{
		Object* k = &k_Objects[id];
		const Object* o = &g_Objects[id];
		bool here = (o->room == room || k_Players[me].held == id);
		if (here)
		{
			*k = *o;
			k->room = room;
			for (int s = 0; s < MAX_PLAYERS; ++s)		// esta a vista: quem saiu nao o leva
				if (k_Players[s].held == id && !k_Players[s].flags)
					k_Players[s].held = NONE;
		}
		else if (IS_DRAGON(id) || id == OBJ_BAT)
			k->room = NONE;
		else if (k->room == room)
		{
			// Estava aqui. Se saiu agora, viu por onde; se nao, so sabe que nao esta mais
			if (room == lastRoom && o->room >= 0 && Leads(room, o->room))
				*k = *o;
			else if (id == OBJ_CUP)
				LoseCup();
			else
				k->room = NONE;
		}
		if (IS_DRAGON(id))
			k_DragonView[id - OBJ_DRAGON] = g_DragonView[id - OBJ_DRAGON];
	}
	g_SeenAt[room] = g_Now;
	static int lastHeld, lastCup, lastFlags;
	int alive = k_Players[me].flags & PF_ALIVE;
	if (k_Players[me].held != lastHeld || k_Objects[OBJ_CUP].room != lastCup || alive != lastFlags)
		memset(g_Entries, 0, sizeof(g_Entries));
	lastHeld = k_Players[me].held;
	lastCup = k_Objects[OBJ_CUP].room;
	lastFlags = alive;
	if (room != lastRoom)
		++g_Entries[room];
	lastRoom = room;
}

// O que as mensagens contam a todos
static void Hear(u8 event, u8 a)
{
	int me = Me();
	if (event == EV_GOT_CUP)
	{
		for (int s = 0; s < MAX_PLAYERS; ++s)
			if (k_Players[s].held == OBJ_CUP)
				k_Players[s].held = NONE;
		k_Players[a].held = OBJ_CUP;
		g_HeldAt[a] = g_Now;
		if (a != me)
			LoseCup();				// se esta a vista, o proximo Look a acha de novo
	}
	else if (event == EV_SCORED)
	{
		for (int s = 0; s < MAX_PLAYERS; ++s)
			if (k_Players[s].held == OBJ_CUP)
				k_Players[s].held = NONE;
		LoseCup();
	}
	else if (event == EV_KILLED || event == EV_EATEN || event == EV_LOST || event == EV_LEFT)
		Unburden(a);				// caiu onde ele estava
}

//-----------------------------------------------------------------------------
// Perigos

static int g_Avoid[NUM_ROOMS][24][20];		// custo a mais por pixel / 8

static void Danger(int room, int x, int y, int near, int cost)
{
	int tired = g_Entries[g_PlayerRoom] - PATIENCE;
	if (tired > 0)
		cost >>= (tired > 6) ? 6 : tired;
	if (room < 0 || room >= NUM_ROOMS)
		return;
	for (int ty = 0; ty < 24; ++ty)
		for (int tx = 0; tx < 20; ++tx)
		{
			int dx = abs(tx * 8 + 2 - x), dy = abs(ty * 8 + 4 - y), d = dx > dy ? dx : dy;
			if (d < near)
				g_Avoid[room][ty][tx] += cost * (near - d) / near + 1;
		}
}

static void FindDangers(int slot, const Load* load)
{
	memset(g_Avoid, 0, sizeof(g_Avoid));
	if (g_Pc.level < 2)
		return;
	bool armed = (load->held == OBJ_SWORD);
	for (int d = 0; d < NUM_DRAGONS; ++d)
	{
		const Object* o = &k_Objects[OBJ_DRAGON + d];
		if (!Alive(d) || k_DragonView[d] == DV_FULL)
			continue;
		Danger(o->room, o->x + 4, o->y + 20, armed ? 24 : 72, armed ? 8 : 40);
		if (!armed)
			Danger(o->room, 80, 92, 200, 3);	// a sala toda
	}
	int sword = Holder(OBJ_SWORD);
	if (sword != MAX_PLAYERS && sword != slot)
	{
		Danger(k_Objects[OBJ_SWORD].room, k_Objects[OBJ_SWORD].x + 4, k_Objects[OBJ_SWORD].y + 4, 64, 60);
		Danger(k_Objects[OBJ_SWORD].room, 80, 92, 200, 4);
	}
	int magnet = Holder(OBJ_MAGNET);
	if (magnet != MAX_PLAYERS && magnet != slot && load->held != NONE)
		Danger(k_Objects[OBJ_MAGNET].room, k_Objects[OBJ_MAGNET].x, k_Objects[OBJ_MAGNET].y, 72, 40);
}

// Encostar em outro objeto larga o que se carrega
static int Clutter(const Pos* p, const Load* load)
{
	if (load->held == NONE)
		return 0;
	for (int id = 0; id <= OBJ_BAT; ++id)
	{
		const Object* o = &k_Objects[id];
		if (IS_DRAGON(id) || id == load->held || o->room != p->room || Holder(id) != MAX_PLAYERS)
			continue;
		int margin = (id == OBJ_BAT) ? 16 : 2;
		if (Overlaps(p->x, p->y, 4, 8, o->x - margin, o->y - margin, (id == OBJ_BRIDGE ? 40 : o->w) + 2 * margin, o->h + 2 * margin))
			return id == OBJ_BAT ? 60 : 200;
	}
	return 0;
}

//-----------------------------------------------------------------------------
// Caminhos

static int g_PoolSize;

static void Push(int node, int cost)
{
	if (g_PoolSize == POOL)
		return;
	g_Pool[g_PoolSize].node = node;
	g_Pool[g_PoolSize].next = g_Heads[cost & (BUCKETS - 1)];
	g_Heads[cost & (BUCKETS - 1)] = g_PoolSize++;
}

static void Reach(int goal, int node, int cost)
{
	if (cost < g_GoalCost[goal])
	{
		g_GoalCost[goal] = cost;
		g_GoalNode[goal] = node;
	}
}

// O que se alcanca de p
static void Check(int slot, const Load* load, const Pos* p, int node, int cost)
{
	Reach(GOAL_ROOM + p->room, node, cost);
	if (p->room == Inside(slot))
		Reach(GOAL_HOME, node, cost);
	for (int id = 0; id <= OBJ_BAT; ++id)
	{
		const Object* o = &k_Objects[id];
		if (o->room == p->room && !IS_DRAGON(id) && Overlaps(p->x, p->y, 4, 8, o->x, o->y, o->w, o->h))
			Reach(id, node, cost);
	}
	int target = Holder(OBJ_CUP);
	if (target != MAX_PLAYERS && p->room == Castle(target) && abs(p->x - 76) < 12 && p->y > 132 && p->y < 156)
		Reach(GOAL_GATE, node, cost);
	const Object* sword = &k_Objects[OBJ_SWORD];
	for (int s = 0; s < MAX_PLAYERS; ++s)
	{
		const Player* q = &k_Players[s];
		if (s == slot || !Active(s) || q->room != p->room)
			continue;
		if (load->held == OBJ_SWORD && Overlaps(q->x, q->y, 4, 8, p->x + load->dx, p->y + load->dy, sword->w, sword->h))
			Reach(GOAL_KILL + s, node, cost);
		if (load->held == OBJ_MAGNET && abs(q->x - p->x - load->dx) < MAGNET_RANGE - 8 && abs(q->y - p->y - load->dy) < MAGNET_RANGE - 8)
			Reach(GOAL_NEAR + s, node, cost);
	}
	if (load->held == OBJ_SWORD)
		for (int d = 0; d < NUM_DRAGONS; ++d)
		{
			const Object* o = &k_Objects[OBJ_DRAGON + d];
			if (Alive(d) && o->room == p->room
				&& Overlaps(p->x + load->dx, p->y + load->dy, sword->w, sword->h, o->x, o->y, o->w, o->h))
				Reach(GOAL_SLAY + d, node, cost);
		}
}

static Pos ToPos(int node)
{
	return (Pos){ node / (GW * GH), node % GW - 8, node / GW % GH - 8 };
}

static void Flood(int slot, Pos start, const Load* load)
{
	FindDangers(slot, load);
	for (int i = 0; i < NODES; ++i)
		g_Cost[i] = FAR;
	for (int i = 0; i < GOAL_MAX; ++i)
		g_GoalCost[i] = FAR;
	memset(g_Heads, -1, sizeof(g_Heads));
	g_PoolSize = 0;
	int first = NODE(start.room, start.x, start.y), waiting = 1;
	g_Cost[first] = 0;
	g_From[first] = -1;
	Push(first, 0);
	for (int cost = 0, empty = 0; empty < BUCKETS && waiting; ++cost)
	{
		int* head = &g_Heads[cost & (BUCKETS - 1)];
		empty = (*head < 0) ? empty + 1 : 0;
		while (*head >= 0)
		{
			int node = g_Pool[*head].node;
			*head = g_Pool[*head].next;
			if (g_Cost[node] != cost)
				continue;						// ja se chegou aqui por menos
			Pos p = ToPos(node);
			Check(slot, load, &p, node, cost);
			for (int dir = 0; dir < 8; ++dir)
			{
				Pos q = p;
				if (!Step(slot, &q, dir))
					continue;
				int next = NODE(q.room, q.x, q.y);
				if (g_Cost[next] <= cost + 2)
					continue;
				int tx = (q.x < 0 ? 0 : q.x) >> 3, ty = (q.y < 0 ? 0 : q.y) >> 3;
				// 2 por passo, para a diagonal desempatar
				int c = cost + 2 + (dir >= 4) + 2 * g_Avoid[q.room][ty > 23 ? 23 : ty][tx > 19 ? 19 : tx] + 2 * Clutter(&q, load);
				if (c - cost >= BUCKETS)
					c = cost + BUCKETS - 1;
				if (c < g_Cost[next])
				{
					g_Cost[next] = c;
					g_From[next] = node;
					Push(next, c);
				}
			}
		}
	}
}

static bool Go(int goal)
{
	if (g_GoalCost[goal] >= FAR)
		return FALSE;
	int n = 0;
	for (int node = g_GoalNode[goal]; node >= 0; node = g_From[node])
		++n;
	if (n > (int)(sizeof(g_Path) / sizeof(g_Path[0])))
		return FALSE;
	g_PathSize = n;
	g_PathPos = 0;
	for (int node = g_GoalNode[goal]; node >= 0; node = g_From[node])
		g_Path[--n] = node;
	if (g_Pc.debug && goal != g_Goal)
	{
		char name[40];
		if (goal < NUM_MOVING)			snprintf(name, sizeof(name), "%s", g_ObjectName[goal]);
		else if (goal == GOAL_HOME)		snprintf(name, sizeof(name), "home");
		else if (goal == GOAL_GATE)		snprintf(name, sizeof(name), "gate of the carrier");
		else if (goal < GOAL_NEAR)		snprintf(name, sizeof(name), "kill %d", goal - GOAL_KILL);
		else if (goal < GOAL_SLAY)		snprintf(name, sizeof(name), "magnet on %d", goal - GOAL_NEAR);
		else if (goal < GOAL_ROOM)		snprintf(name, sizeof(name), "slay %d", goal - GOAL_SLAY);
		else							snprintf(name, sizeof(name), "room %d", goal - GOAL_ROOM);
		fprintf(stderr, "%s: %s (%d steps)\n", (const char*)g_MyName, name, g_PathSize);
	}
	g_Goal = goal;
	return TRUE;
}

//-----------------------------------------------------------------------------
// Escolhas

static Load LoadOf(int s)
{
	const Player* p = &k_Players[s];
	Load load = { 0, 0, p->held };
	if (p->held != NONE)
	{
		load.dx = k_Objects[p->held].x - (s == Me() ? g_PlayerX : p->x);
		load.dy = k_Objects[p->held].y - (s == Me() ? g_PlayerY : p->y);
	}
	return load;
}

static bool Roam()
{
	for (int tries = 0; tries < 50; ++tries)
	{
		if (g_Wander < 0 || g_Wander == g_PlayerRoom || g_GoalCost[GOAL_ROOM + g_Wander] >= FAR)
			g_Wander = rand() % NUM_ROOMS;
		else if (Go(GOAL_ROOM + g_Wander))
			return TRUE;
	}
	return FALSE;
}

// Nao sabe onde esta a taca: visita as salas em que ela pode estar e que nao viu desde que ela sumiu
static bool Search()
{
	static const u8 neutral[] = { 2, 3, 4, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 23, 24, 25, 26 };	// como em Scatter
	for (int tries = 0; tries < 2; ++tries)
	{
		int best = -1, bestCost = FAR;
		for (int i = 0; i < (g_Sweep ? NUM_ROOMS : (int)sizeof(neutral)); ++i)	// depois, em qualquer uma: pode ter caido
		{
			int r = g_Sweep ? i : neutral[i];
			if (g_SeenAt[r] >= g_CupLost || r == g_PlayerRoom || g_GoalCost[GOAL_ROOM + r] >= FAR)
				continue;
			int cost = g_GoalCost[GOAL_ROOM + r] + rand() % 60;		// para dois robos nao andarem juntos
			if (r == g_Wander)
				cost -= 60;
			if (cost < bestCost)
			{
				bestCost = cost;
				best = r;
			}
		}
		if (best >= 0)
		{
			g_Wander = best;
			return Go(GOAL_ROOM + best);
		}
		g_CupLost = g_Now;			// viu todas: comeca de novo
		++g_Sweep;
	}
	return Roam();
}

static bool Chase(int carrier)
{
	Load load = LoadOf(Me());
	const int* cost = g_GoalCost;
	if (load.held == OBJ_SWORD)
	{
		// Quem chega antes ao portao espera la; ate ver o outro
		if (k_Players[carrier].room != g_PlayerRoom && cost[GOAL_GATE] < g_CarrierHome && Go(GOAL_GATE))
			return TRUE;
		return Go(GOAL_KILL + carrier);
	}
	if (load.held == OBJ_MAGNET)
		return Go(GOAL_NEAR + carrier);
	int sword = Holder(OBJ_SWORD) == MAX_PLAYERS ? cost[OBJ_SWORD] : FAR;
	int magnet = Holder(OBJ_MAGNET) == MAX_PLAYERS ? cost[OBJ_MAGNET] : FAR;
	// De maos vazias tambem da: encostar na taca a derruba
	if (cost[OBJ_CUP] < sword && cost[OBJ_CUP] < magnet && Go(OBJ_CUP))
		return TRUE;
	if (sword < FAR && sword <= magnet * 3LL / 2 && Go(OBJ_SWORD))
		return TRUE;
	return Go(magnet < FAR ? OBJ_MAGNET : cost[OBJ_CUP] < FAR ? OBJ_CUP : GOAL_GATE);
}

static void Decide()
{
	int me = Me(), carrier = Holder(OBJ_CUP);
	Load load = LoadOf(me);
	g_PathSize = 0;

	// Antes, o ponto de vista dos outros: quem chega primeiro?
	int rival = MAX_PLAYERS, rivalCost = FAR;
	g_CarrierHome = FAR;
	if (g_Pc.level >= 2)
		for (int s = 0; s < MAX_PLAYERS; ++s)
		{
			if (s == me || !Active(s) || (carrier != MAX_PLAYERS && carrier != s))
				continue;
			const Player* p = &k_Players[s];
			Load other = LoadOf(s);
			if (p->x < -8 || p->x >= 168 || p->y < -8 || p->y >= 200)
				continue;
			Flood(s, (Pos){ p->room, p->x, p->y }, &other);
			if (carrier == s)
				g_CarrierHome = (g_GoalCost[GOAL_HOME] < FAR) ? g_GoalCost[GOAL_HOME] * 5 / 4 : FAR;	// o peso da taca
			else if (g_GoalCost[OBJ_CUP] < rivalCost)
			{
				rival = s;
				rivalCost = g_GoalCost[OBJ_CUP];
			}
		}

	Flood(me, (Pos){ g_PlayerRoom, g_PlayerX, g_PlayerY }, &load);
	const int* cost = g_GoalCost;
	if (g_Goal >= 0 && cost[g_Goal] < FAR)
		g_GoalCost[g_Goal] = cost[g_Goal] * 2 / 3;		// nao muda de ideia por pouco
	if (carrier == me)
	{
		Go(GOAL_HOME);
		return;
	}
	if (load.held == OBJ_SWORD && g_Pc.level >= 2)
	{
		// O que estiver no caminho, se nao houver pressa
		int limit = (carrier == MAX_PLAYERS) ? 60 : 30;
		for (int d = 0; d < NUM_DRAGONS; ++d)
			if (cost[GOAL_SLAY + d] < limit && Go(GOAL_SLAY + d))
				return;
		for (int s = 0; s < MAX_PLAYERS; ++s)
			if (cost[GOAL_KILL + s] < limit * 2 && !(k_Players[s].flags & PF_PROTECT) && Go(GOAL_KILL + s))
				return;
	}
	if (carrier != MAX_PLAYERS)
	{
		if (g_Pc.level >= 2 && Chase(carrier))
			return;
		Roam();
		return;
	}
	if (cost[OBJ_CUP] < FAR)
	{
		// Perde a corrida para a taca: melhor se armar e tirar de quem a pegar
		if (g_Pc.level >= 2 && rival != MAX_PLAYERS && rivalCost + 80 < cost[OBJ_CUP])
		{
			if (load.held == OBJ_SWORD && cost[GOAL_KILL + rival] < FAR && Go(GOAL_KILL + rival))
				return;
			if (load.held != OBJ_SWORD && Holder(OBJ_SWORD) == MAX_PLAYERS && cost[OBJ_SWORD] < cost[OBJ_CUP] * 3LL / 2 && Go(OBJ_SWORD))
				return;
		}
		Go(OBJ_CUP);
		return;
	}
	if (k_Objects[OBJ_CUP].room < 0)
	{
		Search();
		return;
	}
	// Dentro de uma parede: o ima tira de la
	if (load.held == OBJ_MAGNET)
	{
		int room = k_Objects[OBJ_CUP].room;
		if (room >= 0 && room < NUM_ROOMS && g_PlayerRoom != room && Go(GOAL_ROOM + room))
			return;
	}
	else if (Holder(OBJ_MAGNET) == MAX_PLAYERS && Go(OBJ_MAGNET))
		return;
	Search();
}

//-----------------------------------------------------------------------------

void Brain_Start()
{
	g_Doors = 0xFF;					// o mapa e lido na primeira decisao
	g_Wander = g_Goal = -1;
	g_PathSize = g_PathPos = g_Think = g_Stuck = g_Random = 0;
	for (int id = 0; id < NUM_OBJECTS; ++id)
		k_Objects[id].room = NONE;
	for (int s = 0; s < MAX_PLAYERS; ++s)
		k_Players[s] = (Player){ .held = NONE };
	g_Now = 1;
	memset(g_SeenAt, 0, sizeof(g_SeenAt));
	LoseCup();
	Pc_Say(g_Pc.level == 1 ? "HI! GO EASY ON ME" : g_Pc.level == 2 ? "HI FROM THE PC" : "THAT CUP IS MINE");
}

void Brain_OnEvent(u8 event, u8 a, u8 b)
{
	int me = Me();
	Hear(event, a);
	if (event == EV_KILLED && b == me && rand() % 3 == 0)
		Pc_Say("GOTCHA!");
	else if (event == EV_KILLED && a == me && rand() % 3 == 0)
		Pc_Say("OUCH!");
	else if (event == EV_SCORED && a == me && rand() % 3 == 0)
		Pc_Say("ONE MORE!");
	else if (event == EV_EATEN && a != me && rand() % 5 == 0)
		Pc_Say("YUMMY");
}

static u8 Keys(int dir)
{
	static const u8 key[8] = { KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT };
	u8 keys = 0xFF;
	if (dir < 4)
		return keys & ~(1 << KEY_IDX(key[dir]));
	keys &= ~(1 << KEY_IDX(g_StepX[dir] < 0 ? KEY_LEFT : KEY_RIGHT));
	keys &= ~(1 << KEY_IDX(g_StepY[dir] < 0 ? KEY_UP : KEY_DOWN));
	return keys;
}

// Uma vez por passo do jogo
u8 Brain_Keys()
{
	static const int think[4] = { 0, 24, 10, 4 }, pause[4] = { 0, 30, 8, 0 };
	Look();
	if (!Active(Me()) || g_MatchOver)
	{
		g_PathSize = 0;
		return 0xFF;
	}
	if (g_PlayerX < -8 || g_PlayerX >= 168 || g_PlayerY < -8 || g_PlayerY >= 200)
		return 0xFF;
	if (g_Resting)
		return 0xFF;					// o peso: a tecla deste passo nao vale
	if (g_Doors != Doors())
	{
		g_Doors = Doors();
		ReadMap();
	}
	// Uma pessoa nao anda sem parar
	if (g_Pause)
	{
		--g_Pause;
		return 0xFF;
	}
	if (rand() % 100 < pause[g_Pc.level])
		g_Pause = rand() % 8;

	int here = NODE(g_PlayerRoom, g_PlayerX, g_PlayerY);
	g_Stuck = (here == g_Last) ? g_Stuck + 1 : 0;
	g_Last = here;
	// Em cima da taca sem a pegar: caiu agora, e e preciso se afastar antes
	bool fallen = (g_Goal == OBJ_CUP && g_PathSize == 1 && g_Stuck > 3);
	if ((g_Stuck > 10 || fallen) && !g_Random)
	{
		g_Random = 3 + rand() % 6;
		g_RandomDir = rand() % 8;
	}
	if (g_Random)
	{
		if (--g_Random == 0)
			g_PathSize = g_Stuck = 0;
		return Keys(g_RandomDir);
	}

	if (--g_Think <= 0 || g_PathPos >= g_PathSize - 1 || g_Path[g_PathPos] != here)
	{
		// O jogo pode ter mudado o jogador de lugar: um passo do caminho pode ter falhado
		Decide();
		g_Think = think[g_Pc.level];
	}
	if (g_PathPos >= g_PathSize - 1)
		return 0xFF;					// chegou, e espera
	for (int dir = 0; dir < 8; ++dir)
	{
		Pos p = { g_PlayerRoom, g_PlayerX, g_PlayerY };
		if (Step(Me(), &p, dir) && NODE(p.room, p.x, p.y) == g_Path[g_PathPos + 1])
		{
			++g_PathPos;
			return Keys(dir);
		}
	}
	g_PathSize = 0;
	return 0xFF;
}
