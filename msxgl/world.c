// MSX Adventure - partida em rede: as regras, que rodam so no dono da sala
#include "netgame.h"
#include "math.h"

#pragma opt_code_speed		// menos no que roda pouco, para caber no .COM


#define NEUTRAL_COUNT	16
// Salas fora dos castelos e do que so se alcanca por dentro deles
// As ultimas, so para a taca: a 8 e o labirinto entre ela e a 23
static const u8 g_Neutral[] = { 2, 3, 4, 9, 10, 11, 12, 13, 18, 19, 20, 21, 23, 24, 25, 26, 8, 14, 15, 16, 17 };

// Onde a taca nasce, nas salas em que nao e no lugar da tabela: sala, x, y
static const u8 g_CupSpots[] =
{
	8, 76, 153,		12, 76, 153,	13, 76, 153,	// no corredor de quem vem do castelo preto (R, H e I do docs/map.txt)
	9, 88, 153,		10, 112, 25,	11, 16, 153,	// E, F e G: equilibram os castelos (ver o repositorio netadventure-balancing)
	16, 36, 153,									// na 16, o lugar da tabela e uma parede
	17, 20, 25,										// na 17, uma camara fechada
};

#define FORM_POINTS		16
#define PLAN_STEPS		4			// potencia de 2; as duas duracoes abaixo sao multiplas
#define FORM_CIRCLE		60			// passos em volta do jogador
#define FORM_STRIKE		24			// passos do ataque
// Voltas em torno do alvo: um circulo e um quadrado
static const i8 g_FormX[2][FORM_POINTS] =
{
	{ 44, 41, 31, 17, 0, -17, -31, -41, -44, -41, -31, -17, 0, 17, 31, 41 },
	{ 40, 40, 40, 20, 0, -20, -40, -40, -40, -40, -40, -20, 0, 20, 40, 40 },
};
static const i8 g_FormY[2][FORM_POINTS] =
{
	{ 0, 17, 31, 41, 44, 41, 31, 17, 0, -17, -31, -41, -44, -41, -31, -17 },
	{ 0, 20, 40, 40, 40, 40, 40, 20, 0, -20, -40, -40, -40, -40, -40, -20 },
};

// Em volta do que guardam, os dragoes ficam a distancias iguais, numa volta de RING_STEPS passos
#define RING_STEPS		96			// 4 por ponto da tabela; divisivel por 2 e por 3
#define RING_RADIUS		30
static const i8 g_Ring[RING_STEPS / 4] = { 0, 31, 60, 85, 104, 116, 120, 116, 104, 85, 60, 31, 0, -31, -60, -85, -104, -116, -120, -116, -104, -85, -60, -31 };	// 4 * 30 * seno

u16 g_DragonTimer[NUM_DRAGONS];	// morto: ate reviver; cheio: ate digerir; vivo: imunidade
static u8  g_DragonHome[NUM_DRAGONS];
static u8  g_FightTime[NUM_DRAGONS];	// passos com um jogador na mesma sala
static u8  g_FormStep, g_FormPhase, g_FormKind;
static bool g_FormSwap;
static u8  g_Prey[NUM_DRAGONS];			// jogador cacado
#define NO_GOAL			0xFF
static u8  g_Goal[NUM_DRAGONS];			// objeto que este dragao guarda
u16 g_GuardTime[NUM_DRAGONS];	// passos em volta da chave, e depois sem ligar para ela
static u8  g_RingStep;					// em que ponto da volta estao
static u8  g_Pack[NUM_DRAGONS];			// quantos dragoes cacam na mesma sala
static u8  g_Place[NUM_DRAGONS];		// e o lugar deste entre eles
static u8  g_PlanStep;
static u8  g_PackSize;
static u8  g_ClockVBlanks;
static u8  g_StartX[NUM_MOVING], g_StartY[NUM_MOVING];	// da tabela da fase
static u8  g_CupSafe;					// passos em que ninguem derruba a taca que acabou de ser pega
static u8  g_Lost;						// jogadores que sairam, um bit cada
static u8  g_Given;						// medalhas ja dadas, um bit cada
static u8  g_Slain[MAX_PLAYERS];		// dragoes que cada um matou, um bit cada
static u8  g_Puller;					// quem puxou a taca com o ima, se ninguem mais a pegou
u8  g_Idle[2];							// segundos em que ninguem toca no ima e na taca
static u8  g_Wanted;					// qual deles o morcego vai buscar (0 = nenhum)
static i8  g_BatRoom;					// de onde o morcego calculou o caminho ate um deles
static u8  g_BatWay;

//-----------------------------------------------------------------------------
// Utilidades

// Uma chamada ocupa bem menos que a multiplicacao em cada lugar
static Object* Obj(u8 id) { return &g_Objects[id]; }
static Player* Who(u8 slot) { return &g_Players[slot]; }

static u8 CastleRoom(u8 slot) { return Obj(OBJ_DOOR + slot)->room; }
static u8 InsideRoom(u8 slot) { return (u8)Obj(OBJ_DOOR + slot)->attr; }

u8 World_Distance(i16 a, i16 b)
{
	i16 d = a - b;
	if (d < 0)
		d = -d;
	return (d > 255) ? 255 : (u8)d;
}
#define Distance	World_Distance

static bool IsActive(const Player* p) { return (p->flags & PF_ALIVE) != 0; }		// quem sai fica sem nenhum

// Quem carrega o objeto (MAX_PLAYERS = ninguem)
u8 World_HolderOf(u8 id)
{
	u8 s = 0;
	while (s < MAX_PLAYERS && Who(s)->held != (i8)id)
		++s;
	return s;
}

static bool Touches(const Player* p, u8 id)
{
	const Object* o = Obj(id);
	if (o->room != (i8)p->room)
		return FALSE;
	// Sem sinal, uma so comparacao vale pelas duas pontas do intervalo
	u16 d = p->y + 8 - o->y;
	if (d > (u8)(8 + o->h))
		return FALSE;
	d = p->x + 3 - o->x;
	if (d < (u8)(4 + o->w))
		return TRUE;
	return (id == OBJ_BRIDGE) && (d >= 32) && (d < 44);
}

// Poe o objeto numa sala neutra, no lugar da tabela, que e livre em todas elas
#pragma save
#pragma opt_code_size
static void Scatter(u8 id)
{
	Object* o = Obj(id);
	u8 room = g_Neutral[Math_GetRandom8() & (NEUTRAL_COUNT - 1)], x = g_StartX[id], y = g_StartY[id];
	if (id == OBJ_CUP)
	{
		// Todas as salas fora dos castelos, com a mesma chance
		u8 i;
		do
			i = Math_GetRandom8() & 31;
		while (i >= sizeof(g_Neutral));
		room = g_Neutral[i];
		for (i = 0; i < sizeof(g_CupSpots); i += 3)
			if (g_CupSpots[i] == room)
			{
				x = g_CupSpots[i + 1];
				y = g_CupSpots[i + 2];
			}
	}
	o->room = room;
	o->x = x;
	o->y = y;
}

static void Drop(Player* p)
{
	if (p->held == NONE)
		return;
	u8 id = (u8)p->held;
	p->held = NONE;
	p->dropped = id;
	p->pull = 0;
	if (id != OBJ_BRIDGE)
	{
		// Ao lado do jogador poderia ser dentro de uma parede, de onde ninguem o tiraria
		Object* o = Obj(id);
		o->x = p->x;
		o->y = p->y;
	}
	Object_ChangeRoom(id);			// pode ter ficado para fora da tela
}

static void Place(Player* p, u8 room, i16 x, i16 y)
{
	p->room = room;
	p->x = x;
	p->y = y;
	++p->epoch;
	p->flags = (p->flags & ~PF_EATEN) | PF_ALIVE;
	p->dropped = NONE;
}

static void Kill(Player* p)
{
	Drop(p);
	p->flags &= ~(PF_ALIVE | PF_PULLED | PF_PROTECT);
	p->timer = RESPAWN_TIME * g_StepsPerSecond;
	if (g_BatHeld != NONE && World_HolderOf(OBJ_BAT) != MAX_PLAYERS)
		g_BatHeld = NONE;
}

static void GiveMedal(u8 slot, u8 medal)
{
	u8 bit = 1 << medal;
	if (g_Given & bit)
		return;
	g_Given |= bit;
	++Who(slot)->score[SCORE_MEDAL];
	Net_SendEvent(EV_MEDAL, slot, medal);
}

//-----------------------------------------------------------------------------
void World_Start(u8 minutes)
{
	Game_LoadNetLevel();
	g_Objects[OBJ_PORTAL].room = NONE;
	g_Objects[OBJ_DOT].room = NONE;
	g_BatHeld = NONE;
	for (u8 id = 0; id < NUM_MOVING; ++id)
	{
		g_StartX[id] = (u8)Obj(id)->x;
		g_StartY[id] = (u8)Obj(id)->y;
		Scatter(id);
	}
	for (u8 d = 0; d < NUM_DRAGONS; ++d)
	{
		g_DragonHome[d] = Obj(OBJ_DRAGON + d)->room;
		g_DragonTimer[d] = 0;
		g_FightTime[d] = 0;
		g_Goal[d] = NO_GOAL;
		g_GuardTime[d] = 0;
		g_Prey[d] = MAX_PLAYERS;
		g_DragonView[d] = DV_CHASE;
	}
	g_FormStep = g_FormPhase = g_FormKind = 0;
	g_FormSwap = FALSE;
	g_PlanStep = g_RingStep = 0;
	g_PackSize = 0;
	g_ClockVBlanks = 0;
	g_Lost = g_Given = 0;
	g_Puller = MAX_PLAYERS;
	Mem_Set(0, g_Slain, sizeof(g_Slain));
	g_Idle[0] = g_Idle[1] = g_Wanted = 0;
	g_TimeLeft = (u16)minutes * 60;
	g_MatchOver = FALSE;
	for (u8 s = 0; s < MAX_PLAYERS; ++s)
	{
		Player* p = Who(s);
		Mem_Set(0, p, sizeof(Player));
		p->held = NONE;
		Place(p, CastleRoom(s), 76, 160);
		if (Link_IsPresent(s))
			p->flags |= PF_PRESENT;
	}
}

#pragma restore
// Foi de um lado de at para o outro? Posicoes como nos pacotes, em um byte
static bool Crosses(u8 from, u8 to, u8 at)
{
	if (from < at)
		return to >= at;
	return from > at && to <= at;
}

static bool IsNear(u8 a, u8 b, u8 size)
{
	return (u8)(a - b + size - 1) < (u8)(2 * size - 1);
}

// Com a rede lenta, dois jogadores podem se ver tarde demais: aqui ninguem atravessa o outro
static bool PassesThrough(const Player* p, const u8* data)
{
	u8 room = p->room;
	if (data[IN_ROOM] != room)
		return FALSE;
	u8 x = data[IN_X], y = data[IN_Y], oldX = PACK_X(p->x), oldY = PACK_Y(p->y);
	const Player* q = g_Players;
	for (u8 s = MAX_PLAYERS; s; --s, ++q)
	{
		if (q == p || q->room != room || !IsActive(q))
			continue;
		u8 atX = PACK_X(q->x), atY = PACK_Y(q->y);
		if ((Crosses(oldX, x, atX) && IsNear(y, atY, BODY_H)) || (Crosses(oldY, y, atY) && IsNear(x, atX, BODY_W)))
			return TRUE;
	}
	return FALSE;
}

// Posicao mandada por um jogador
void World_Input(u8 slot, const u8* data, u8 size)
{
	Player* p = Who(slot);
	if (slot >= MAX_PLAYERS || size < IN_SIZE || data[IN_ROOM] >= NUM_ROOMS)
		return;
	if (data[IN_DROP] != p->dropCount)
	{
		p->dropCount = data[IN_DROP];
		p->drop = TRUE;
	}
	if (data[IN_EPOCH] != p->epoch || !(p->flags & PF_ALIVE))
		return;						// ainda nao sabe que foi mudado de lugar
	if (PassesThrough(p, data))
	{
		++p->epoch;					// volta para onde estava
		return;
	}
	p->room = data[IN_ROOM];
	p->x = UNPACK_X(data[IN_X]);
	p->y = UNPACK_Y(data[IN_Y]);
	p->dirX = (i8)(data[IN_DIR] & 3) - 1;
	p->dirY = (i8)((data[IN_DIR] >> 2) & 3) - 1;
}

//-----------------------------------------------------------------------------
// Jogadores e o que eles carregam

static void Grab(Player* p, u8 slot, u8 id)
{
	Object* o = Obj(id);
	Drop(p);
	g_Wanted = 0;
	if (g_BatHeld == (i8)id)			// toma do morcego
	{
		g_BatHeld = NONE;
		g_Objects[OBJ_BAT].attr = BAT_SEARCH;
	}
	p->held = id;
	p->dx = o->x + 8 * p->dirX - p->x;
	p->dy = o->y + 8 * p->dirY - p->y;
	if (id == OBJ_CUP)
	{
		if (g_Puller != slot)
			g_Puller = MAX_PLAYERS;
		g_CupSafe = g_StepsPerSecond;		// senao, pega ao lado do outro, cairia no mesmo instante
		Net_SendEvent(EV_GOT_CUP, slot, 0);
	}
}

static void StepPlayer(u8 slot)
{
	Player* p = Who(slot);
	bool present = Link_IsPresent(slot);
	u8 bit = 1 << slot;
	if (!present)
	{
		if (p->flags & PF_PRESENT)
		{
			Drop(p);
			p->flags = 0;
			g_Lost |= bit;
			Net_SendEvent(EV_LEFT, slot, 0);
		}
		return;
	}
	if (!(p->flags & PF_PRESENT))
	{
		p->flags |= PF_PRESENT;
		p->timer = 1;
		if (g_Lost & bit)
			Net_SendEvent(EV_BACK, slot, 0);
	}

	if (p->timer)
		--p->timer;
	if (!(p->flags & PF_ALIVE))
	{
		p->wait = p->timer / g_StepsPerSecond + 1;
		p->drop = FALSE;
		if (p->timer == 0)
		{
			// Renasce dentro do proprio castelo, na entrada
			Place(p, InsideRoom(slot), 78, 172);
			p->flags |= PF_PROTECT;
			p->timer = PROTECT_TIME * g_StepsPerSecond;
		}
		return;
	}
	p->wait = 0;
	if (p->timer == 0)
		p->flags &= ~PF_PROTECT;

	if (p->drop)
	{
		p->drop = FALSE;
		Drop(p);
	}
	const Object* near = g_Objects;
	i8 room = p->room;
	for (u8 id = 0; id <= OBJ_BAT; ++id, ++near)
	{
		if (IS_DRAGON(id))
			continue;
		if (near->room != room || !Touches(p, id))
		{
			if (p->dropped == (i8)id)
				p->dropped = NONE;
			continue;
		}
		if (p->held != (i8)id && p->dropped != (i8)id && World_HolderOf(id) == MAX_PLAYERS)
			Grab(p, slot, id);
	}

	if (p->held != NONE)
	{
		Object* o = Obj((u8)p->held);
		o->room = p->room;
		o->x = p->x + p->dx;
		o->y = p->y + p->dy;
	}
}

static u8 g_Owner;

// Quem encosta no objeto que outro (g_Owner) carrega, fora os que tem a marca avoid
static u8 FindToucher(u8 id, u8 avoid)
{
	u8 s = MAX_PLAYERS;
	g_Owner = World_HolderOf(id);
	if (g_Owner != MAX_PLAYERS)
	{
		const Player* p = g_Players;
		for (s = 0; s < MAX_PLAYERS; ++s, ++p)
			if (s != g_Owner && IsActive(p) && !(p->flags & avoid) && Touches(p, id))
				break;
	}
	return s;
}

// Encostar na espada que um jogador carrega mata; nele, nao. Se forem dois, o outro e no passo seguinte
static void StepSword()
{
	u8 s = FindToucher(OBJ_SWORD, PF_PROTECT);
	if (s == MAX_PLAYERS)
		return;
	Kill(Who(s));
	++Who(g_Owner)->score[SCORE_KILL];
	Net_SendEvent(EV_KILLED, s, g_Owner);
}

// Encostar na taca que outro leva a derruba. Nenhum dos dois a pega antes de se afastar dela.
static void StepCup()
{
	if (g_CupSafe)
	{
		--g_CupSafe;
		return;
	}
	u8 s = FindToucher(OBJ_CUP, 0);
	if (s == MAX_PLAYERS)
		return;
	Drop(Who(g_Owner));
	if (Who(s)->held != OBJ_MAGNET)		// com o ima, ela vem ate a mao
		Who(s)->dropped = OBJ_CUP;
	Net_SendEvent(EV_LOST, g_Owner, s);
}

static i8 Sign(i16 v)
{
	if (v > 0)
		return 1;
	return (v < 0) ? -1 : 0;
}

// Um passo de um objeto solto na direcao do ima
static void Attract(i16* v, i16 to, u8 speed)
{
	if (Distance(*v, to) >= MAGNET_STEP)
		*v += (*v < to) ? speed : -(i16)speed;
}

static void StepMagnet()
{
	const Object* magnet = &g_Objects[OBJ_MAGNET];
	u8 owner = World_HolderOf(OBJ_MAGNET);

	// Na mao de um jogador, atrai os outros que carregam algo
	for (u8 s = 0; s < MAX_PLAYERS; ++s)
	{
		Player* p = Who(s);
		p->flags &= ~PF_PULLED;
		if (owner == MAX_PLAYERS || s == owner || !IsActive(p) || p->held == NONE || (i8)p->room != magnet->room)
		{
			p->pull = 0;
			continue;
		}
		p->flags |= PF_PULLED;
		if (Distance(p->x, magnet->x) > MAGNET_RANGE || Distance(p->y, magnet->y) > MAGNET_RANGE)
		{
			if (p->pull)
				--p->pull;
		}
		else if (++p->pull >= MAGNET_TIME * g_StepsPerSecond)
		{
			Drop(p);
			Net_SendEvent(EV_LOST, s, owner);
		}
	}

	// E sempre atrai um objeto solto da sala, a taca antes dos outros. Na mao de alguem, a taca vem
	// ate a mao; os outros so acompanham, sem encostar, porque encostar trocaria o ima por eles.
	static const u8 order[] = { OBJ_CUP, OBJ_SWORD, OBJ_BRIDGE, OBJ_KEY_YELLOW, OBJ_KEY_WHITE, OBJ_KEY_BLACK };
	bool carried = (owner != MAX_PLAYERS);
	i16 x = carried ? Who(owner)->x : magnet->x;
	i16 y = carried ? Who(owner)->y : magnet->y + 16;
	u8 speed = carried ? MAGNET_STEP : MAGNET_SPEED;
	for (u8 j = 0; j < sizeof(order); ++j)
	{
		u8 id = order[j];
		Object* o = Obj(id);
		if (o->room != magnet->room || g_BatHeld == (i8)id || World_HolderOf(id) != MAX_PLAYERS)
			continue;
		u8 near = (carried && id != OBJ_CUP) ? MAGNET_FOLLOW : MAGNET_STEP;
		if (Distance(o->x, x) < near && Distance(o->y, y) < near)
			continue;						// este ja chegou: a vez e do proximo
		if (id == OBJ_CUP)
			g_Puller = owner;
		Attract(&o->x, x, speed);
		Attract(&o->y, y, speed);
		Object_ChangeRoom(id);
		return;
	}
}

#pragma save
#pragma opt_code_size
static void StepDoorsAndCup()
{
	for (u8 s = 0; s < MAX_PLAYERS; ++s)
	{
		Object* door = Obj(OBJ_DOOR + s);
		if (!(door->attr & DOOR_OPEN) && Object_Collide(OBJ_KEY_YELLOW + s, OBJ_DOOR + s))
		{
			door->attr |= DOOR_OPEN;
			u8 who = World_HolderOf(OBJ_KEY_YELLOW + s);
			if (who != MAX_PLAYERS)
				Net_SendEvent(EV_GATE, who, s);
		}
		if (g_Objects[OBJ_CUP].room == (i8)InsideRoom(s) && (Who(s)->flags & PF_PRESENT))
		{
			u8 who = World_HolderOf(OBJ_CUP);
			if (who != MAX_PLAYERS)
				Who(who)->held = NONE;
			++Who(s)->score[SCORE_TROPHY];
			Net_SendEvent(EV_SCORED, s, 0);
			if (g_BatHeld == OBJ_CUP)
			{
				g_BatHeld = NONE;
				GiveMedal(s, MEDAL_OUTSOURCED);
			}
			if (g_Puller == s)
				GiveMedal(s, MEDAL_MAGNET);
			g_Puller = MAX_PLAYERS;
			Scatter(OBJ_CUP);
		}
	}
}

#pragma restore
//-----------------------------------------------------------------------------
// Dragoes

static void MoveTo(Object* o, i16 x, i16 y, u8 speed)
{
	i16 d = x - o->x;
	if (d > speed)
		d = speed;
	else if (d < -(i16)speed)
		d = -(i16)speed;
	o->x += d;
	o->vx = Sign(d) * DRAGON_SPEED;
	d = y - o->y;
	if (d > speed)
		d = speed;
	else if (d < -(i16)speed)
		d = -(i16)speed;
	o->y += d;
	o->vy = Sign(d) * DRAGON_SPEED;
}

static i16 Clamp(i16 v, i16 max)
{
	if (v < 4)
		return 4;
	return (v > max) ? max : v;
}

// Jogador mais proximo de um dragao, ou da chave que ele guarda, na mesma sala (MAX_PLAYERS = nenhum)
static u8 FindPrey(const Object* from)
{
	u8 best = MAX_PLAYERS, bestDist = 255;
	const Player* p = g_Players;
	i8 room = from->room;
	for (u8 s = 0; s < MAX_PLAYERS; ++s, ++p)
	{
		if ((i8)p->room != room || (p->flags & (PF_ALIVE | PF_PROTECT)) != PF_ALIVE)
			continue;
		u8 dx = Distance(p->x, from->x) >> 1, dy = Distance(p->y, from->y) >> 1;
		u8 dist = dx + dy;
		if (dist < bestDist)
		{
			bestDist = dist;
			best = s;
		}
	}
	return best;
}

#pragma save
#pragma opt_code_size
// dir: 0 a 3 = norte, sul, oeste, leste. Em Room os campos sao south, north, east, west
u8 World_OtherExit(u8 room, u8 dir)
{
	return (&g_Rooms[room].south)[dir ^ 1];
}

// Primeiro passo do caminho mais curto entre duas salas (4 = nao ha)
static u8 FindWay(u8 from, u8 to)
{
	static u8 first[NUM_ROOMS];		// direcao da saida usada, + 1
	static u8 queue[NUM_ROOMS];
	u8 head = 0, tail = 0;
	Mem_Set(0, first, sizeof(first));
	first[from] = 0xFF;
	queue[tail++] = from;
	while (head != tail)
	{
		u8 room = queue[head++];
		for (u8 dir = 0; dir < 4; ++dir)
		{
			u8 next = World_OtherExit(room, dir);
			if (first[next])
				continue;
			u8 way = (room == from) ? dir + 1 : first[room];
			if (next == to)
				return way - 1;
			first[next] = way;
			queue[tail++] = next;
		}
	}
	return 4;
}

static void SetCourse(Object* o, u8 dir)
{
	static const i8 vx[4] = { 0, 0, -DRAGON_SPEED, DRAGON_SPEED };
	static const i8 vy[4] = { -DRAGON_SPEED, DRAGON_SPEED, 0, 0 };
	o->vx = vx[dir];
	o->vy = vy[dir];
}

// Sem presa: vai ajudar quem esta lutando ha algum tempo, ou passeia
static void Roam(u8 d)
{
	Object* o = Obj(OBJ_DRAGON + d);
	i8 room = o->room;
	u8 random = Math_GetRandom8();
	bool lost = (o->vx == 0 && o->vy == 0);
	if (lost || (random & 31) == 0)
	{
		u8 dir = 4;
		for (u8 i = 0; i < NUM_DRAGONS; ++i)
			if (i != d && g_FightTime[i] > DRAGON_CALL * g_StepsPerSecond && Obj(OBJ_DRAGON + i)->room != room)
			{
				dir = FindWay((u8)room, (u8)Obj(OBJ_DRAGON + i)->room);
				break;
			}
		if (dir < 4)
			SetCourse(o, dir);
		else if (lost || (random & 0x60) == 0)
			SetCourse(o, Math_GetRandom8() & 3);
	}
	o->x += o->vx;
	o->y += o->vy;
}

#pragma restore
static u8 g_Belly[NUM_DRAGONS];			// o jogador que cada um engoliu
static bool g_Told[NUM_DRAGONS];		// ja se avisou que o morcego leva os dois

static bool InClaws(u8 d) { return g_BatHeld == (i8)(OBJ_DRAGON + d); }

static void CloseMouth(u8 d)
{
	Object* o = Obj(OBJ_DRAGON + d);
	Player* p = g_Players;
	for (u8 s = 0; s < MAX_PLAYERS; ++s, ++p)
	{
		if (!IsActive(p) || (i8)p->room != o->room || Distance(p->x, o->x + 2) >= DRAGON_W || Distance(p->y, o->y + 2) >= MOUTH_H)
			continue;
		Kill(p);
		p->flags |= PF_EATEN;
		g_Belly[d] = s;
		g_Told[d] = FALSE;
		g_Goal[d] = NO_GOAL;			// e passeia, ate ele renascer
		o->attr = DRAGON_FULL;
		Net_SendEvent(EV_EATEN, s, d);
		return;
	}
}

static i16 FormX(const Player* p, u8 i) { return Clamp(p->x + g_FormX[g_FormKind][i & (FORM_POINTS - 1)], 148); }
static i16 FormY(const Player* p, u8 i) { return Clamp(p->y + g_FormY[g_FormKind][i & (FORM_POINTS - 1)], 144); }

#pragma save
#pragma opt_code_size
// Antes de cada volta, escolhe os lugares mais perto de onde os dragoes estao: assim cercam o alvo
// por fora, sem passar por cima dele
static void ChoosePlaces(const u8* prey, const u8* pack, u8* place)
{
	u16 best = 0xFFFF;
	u8 bestPhase = 0;
	bool bestSwap = FALSE;
	for (u8 swap = 0; swap < 2; ++swap)
		for (u8 phase = 0; phase < FORM_POINTS; phase += 2)
		{
			u16 sum = 0;
			for (u8 d = 0; d < NUM_DRAGONS; ++d)
				if (pack[d] >= 2)
				{
					const Object* o = Obj(OBJ_DRAGON + d);
					const Player* p = Who(prey[d]);
					u8 n = place[d];
					if (swap && n)
						n = pack[d] - n;
					u8 i = phase + n * (FORM_POINTS / pack[d]);
					sum += Distance(FormX(p, i), o->x);
					sum += Distance(FormY(p, i), o->y);
				}
			if (sum < best)
			{
				best = sum;
				bestPhase = phase;
				bestSwap = swap;
			}
		}
	g_FormPhase = bestPhase;
	g_FormSwap = bestSwap;
}

#pragma restore
// O objeto atrai o dragao? Na mao de alguem, ele caca essa pessoa. No chao, da voltas em torno do
// objeto, e so avanca em quem chegar perto. Da sala ao lado ele vem, e entra num castelo aberto.
static bool LureTo(u8 d, u8 id)
{
	Object* o = Obj(OBJ_DRAGON + d);
	const Object* target = Obj(id);
	i8 room = o->room, goal = target->room;
	if (goal == room)
	{
		u8 s = World_HolderOf(id);
		if (s != MAX_PLAYERS)
		{
			if (!(Who(s)->flags & PF_PROTECT))
				g_Prey[d] = s;
			return TRUE;
		}
		s = FindPrey(target);
		if (s != MAX_PLAYERS && (Distance(Who(s)->x, target->x) > GUARD_RANGE || Distance(Who(s)->y, target->y) > GUARD_RANGE))
			s = MAX_PLAYERS;
		g_Prey[d] = s;
		if (s == MAX_PLAYERS)
			g_Goal[d] = id;
		return TRUE;
	}
	if (g_Prey[d] != MAX_PLAYERS)
		return FALSE;
	for (u8 s = 0; s < MAX_PLAYERS; ++s)
		if (goal == (i8)InsideRoom(s) && (Obj(OBJ_DOOR + s)->attr & DOOR_OPEN))
		{
			goal = CastleRoom(s);
			if (goal == room)
			{
				o->room = InsideRoom(s);
				o->x = 76;
				o->y = 140;
				return TRUE;
			}
		}
	for (u8 dir = 0; dir < 4; ++dir)
		if ((i8)World_OtherExit((u8)room, dir) == goal)
		{
			SetCourse(o, dir);
			return TRUE;
		}
	return FALSE;
}

// A taca atrai todos os dragoes, que nao a largam. Sem ela, cada um e atraido pela sua chave (amarelo,
// verde e vermelho: amarela, branca e preta); depois de um minuto em volta dela, a esquece por um tempo.
static void Lure(u8 d)
{
	u16 full = GUARD_TIME * (u16)g_StepsPerSecond;
	u16 time = g_GuardTime[d];
	bool bored = (time >= full);
	if (bored)
	{
		time += PLAN_STEPS;
		if (time >= full + BORED_TIME * (u16)g_StepsPerSecond)
			time = 0;
	}
	if (!LureTo(d, OBJ_CUP) && !bored)
	{
		u8 key = OBJ_KEY_YELLOW + d;
		LureTo(d, key);
		if (Obj(key)->room == Obj(OBJ_DRAGON + d)->room && World_HolderOf(key) == MAX_PLAYERS)
			time += PLAN_STEPS;
		else
			time = 0;
	}
	g_GuardTime[d] = time;
}

static i16 RingAt(u8 step)
{
	while (step >= RING_STEPS)
		step -= RING_STEPS;
	u8 i = step >> 2;
	i16 v = g_Ring[i];
	i16 next = g_Ring[(i == RING_STEPS / 4 - 1) ? 0 : i + 1];
	v += ((next - v) * (step & 3)) >> 2;
	return v >> 2;
}

// O centro da volta fica onde ela cabe inteira na sala
static i16 RingCenter(i16 v, i16 max)
{
	if (v < 4 + RING_RADIUS)
		return 4 + RING_RADIUS;
	return (v > max - RING_RADIUS) ? max - RING_RADIUS : v;
}

// Quem caca quem, e em que formacao. Um passo em cada PLAN_STEPS: e a parte mais demorada.
static void PlanDragons()
{
	u8 biggest = 0;
	const Object* o = &g_Objects[OBJ_DRAGON];
	for (u8 d = 0; d < NUM_DRAGONS; ++d, ++o)
	{
		g_Prey[d] = MAX_PLAYERS;
		g_Goal[d] = NO_GOAL;
		if (o->attr == DRAGON_CHASE && !InClaws(d))
		{
			g_Prey[d] = FindPrey(o);
			Lure(d);
		}
		if (g_Prey[d] == MAX_PLAYERS)
			g_FightTime[d] = 0;
		else if (g_FightTime[d] < 255 - PLAN_STEPS)
			g_FightTime[d] += PLAN_STEPS;
	}
	o = &g_Objects[OBJ_DRAGON];
	for (u8 d = 0; d < NUM_DRAGONS; ++d, ++o)
	{
		g_Pack[d] = g_Place[d] = 0;
		if (g_Prey[d] == MAX_PLAYERS)
		{
			// Os que guardam o mesmo objeto dividem a volta
			for (u8 i = 0; i < NUM_DRAGONS; ++i)
				if (g_Goal[d] != NO_GOAL && g_Goal[i] == g_Goal[d])
				{
					if (i < d)
						++g_Place[d];
					++g_Pack[d];
				}
			continue;
		}
		const Object* other = &g_Objects[OBJ_DRAGON];
		for (u8 i = 0; i < NUM_DRAGONS; ++i, ++other)
			if (g_Prey[i] != MAX_PLAYERS && other->room == o->room)
			{
				if (i < d)
				{
					++g_Place[d];
					g_Prey[d] = g_Prey[i];		// todos atras do mesmo
				}
				++g_Pack[d];
			}
		if (g_Pack[d] > biggest)
			biggest = g_Pack[d];
	}

	// A volta e o ataque sao os mesmos para todos, para chegarem juntos
	if (biggest >= 2)
	{
		bool start = (g_PackSize != biggest);
		if (g_PackSize < 2)
		{
			g_FormStep = 0;
			Net_SendEvent(EV_PACK, 0, 0);
		}
		else
			g_FormStep += PLAN_STEPS;
		if (g_FormStep >= FORM_CIRCLE + FORM_STRIKE)
		{
			g_FormStep = 0;
			g_FormKind ^= 1;
		}
		if (start || g_FormStep == 0)
			ChoosePlaces(g_Prey, g_Pack, g_Place);
		else
			++g_FormPhase;
		for (u8 d = 0; d < NUM_DRAGONS; ++d)
			if (g_FormSwap && g_Place[d])
				g_Place[d] = g_Pack[d] - g_Place[d];
	}
	g_PackSize = biggest;
}

static void StepDragons()
{
	if (++g_RingStep == RING_STEPS)
		g_RingStep = 0;
	if ((++g_PlanStep & (PLAN_STEPS - 1)) == 0)
		PlanDragons();

	for (u8 d = 0; d < NUM_DRAGONS; ++d)
	{
		u8 id = OBJ_DRAGON + d;
		Object* o = Obj(id);
		u16 timer = g_DragonTimer[d];
		u8 prey = g_Prey[d];
		if (prey != MAX_PLAYERS && (Who(prey)->room != (u8)o->room || !IsActive(Who(prey))))
			prey = MAX_PLAYERS;		// fugiu ou morreu desde o ultimo plano
		if (timer)
			g_DragonTimer[d] = --timer;

		if (o->attr == DRAGON_DEAD)
		{
			g_DragonView[d] = DV_DEAD;
			if (timer < DRAGON_BLINK * (u16)g_StepsPerSecond)
				g_DragonView[d] = (timer < 3 * (u16)g_StepsPerSecond) ? DV_BLINK_FAST : DV_BLINK;
			if (timer == 0)
			{
				o->attr = DRAGON_CHASE;
				g_DragonView[d] = DV_CHASE;
				g_DragonTimer[d] = DRAGON_IMMUNE * g_StepsPerSecond;
				for (u8 s = 0; s < MAX_PLAYERS; ++s)
					if (o->room == (i8)InsideRoom(s))		// nao prende quem renasce ali
					{
						o->room = g_DragonHome[d];
						o->x = g_StartX[id];
						o->y = g_StartY[id];
					}
				Net_SendEvent(EV_REVIVED, 0, d);
			}
			continue;
		}

		if (o->attr > 0)
		{
			g_DragonView[d] = DV_BITE;
			if (--o->attr == 0)
				CloseMouth(d);
		}
		else
		{
			g_DragonView[d] = DV_CHASE;
			const Object* target = Obj(g_Goal[d]);
			bool lured = g_Goal[d] != NO_GOAL && target->room == o->room;
			bool carried = InClaws(d);
			const Player* p = Who(prey);
			if (carried)
				;							// vai onde o morcego for
			else if (prey == MAX_PLAYERS && !lured)
				Roam(d);
			else if (lured)
			{
				u8 i = g_RingStep;
				if (g_Place[d])
					i += (g_Pack[d] == 2) ? RING_STEPS / 2 : g_Place[d] * (RING_STEPS / 3);
				MoveTo(o, RingCenter(target->x, 148) + RingAt(i + RING_STEPS / 4), RingCenter(target->y - 12, 144) + RingAt(i), GUARD_SPEED);
			}
			else if (g_Pack[d] < 2)
				MoveTo(o, p->x, p->y, (id == OBJ_DRAGON_RED) ? DRAGON_SPEED * 2 : DRAGON_SPEED);
			else if (g_FormStep < FORM_CIRCLE)
			{
				u8 i = g_FormPhase + g_Place[d] * (FORM_POINTS / g_Pack[d]);
				MoveTo(o, FormX(p, i), FormY(p, i), 5);
			}
			else
				MoveTo(o, p->x, p->y, 6);
			if (o->attr == DRAGON_FULL)
			{
				p = Who(g_Belly[d]);
				if (!(p->flags & PF_EATEN))
					o->attr = DRAGON_CHASE;
			}
			else
				for (u8 s = 0; s < MAX_PLAYERS; ++s)
				{
					const Player* q = Who(s);
					if ((i8)q->room != o->room || !IsActive(q) || (q->flags & PF_PROTECT) || !Touches(q, id))
						continue;
					o->attr = (id == OBJ_DRAGON_RED) ? BITE_TIME_RED : BITE_TIME;
					o->x = q->x - 2;
					o->y = q->y - 2;
					break;
				}
			if (!carried)
				Object_ChangeRoom(id);
			if (o->attr == DRAGON_FULL)
			{
				Player* e = Who(g_Belly[d]);
				g_DragonView[d] = DV_FULL;
				e->room = o->room;
				e->x = o->x + 2;
				e->y = o->y + 20;
				if (carried && !g_Told[d])
				{
					g_Told[d] = TRUE;
					Net_SendEvent(EV_RIDE, g_Belly[d], 0);
					GiveMedal(g_Belly[d], MEDAL_RIDE);
				}
			}
		}

		if (g_DragonTimer[d] == 0 || o->attr != DRAGON_CHASE)
			if (Object_Collide(OBJ_SWORD, id))
			{
				o->attr = DRAGON_DEAD;
				g_DragonTimer[d] = DRAGON_TIME * (u16)g_StepsPerSecond;
				u8 who = World_HolderOf(OBJ_SWORD);
				if (who != MAX_PLAYERS)
				{
					++Who(who)->score[SCORE_DRAGON];
					Net_SendEvent(EV_SLAIN, who, d);
					g_Slain[who] |= 1 << d;
					if (g_Slain[who] == 7)
						GiveMedal(who, MEDAL_SLAYER);
				}
			}
	}
}

//-----------------------------------------------------------------------------
// Morcego: igual ao do jogo normal. Leva tambem dragoes, vivos ou mortos, que nas garras dele so mordem

#pragma save
#pragma opt_code_size
// Uma vez por segundo: ha quanto tempo ninguem toca na taca e no ima?
static void CountIdle()
{
	g_Wanted = 0;
	u8* idle = g_Idle;
	for (u8 id = OBJ_MAGNET; id <= OBJ_CUP; ++id, ++idle)
	{
		if (g_BatHeld == (i8)id || World_HolderOf(id) != MAX_PLAYERS)
			*idle = 0;
		if (*idle < IDLE_TIME)
			++*idle;
		else if (g_BatHeld != OBJ_CUP)	// nao a troca pelo ima, que a deixaria la
			g_Wanted = id;				// a taca antes do ima
	}
}

// O que ninguem toca ha um minuto pode estar numa parede: o morcego vai direto ate la
static void Rescue()
{
	Object* const bat = &g_Objects[OBJ_BAT];
	u8 goal = g_Wanted;
	if (goal == 0)
	{
		g_BatRoom = NONE;
		return;
	}
	const Object* o = Obj(goal);
	i8 to = o->room;
	if (bat->room == to)
	{
		bat->attr = goal;
		// Perto da borda, um passo a mais o levaria a sala vizinha
		if (IsNear((u8)bat->x, (u8)o->x, BAT_SPEED))
			bat->vx = 0;
		if (IsNear((u8)bat->y, (u8)o->y, BAT_SPEED))
			bat->vy = 0;
		return;
	}
	if (bat->room != g_BatRoom)
	{
		g_BatRoom = bat->room;
		g_BatWay = FindWay((u8)g_BatRoom, (u8)to);
	}
	if (g_BatWay > 3)
		return;							// dentro de um castelo
	bat->attr = BAT_SEARCH;
	SetCourse(bat, g_BatWay);
	bat->vx <<= 1;						// BAT_SPEED e o dobro de DRAGON_SPEED
	bat->vy <<= 1;
	if (bat->vx)						// pelo meio, porque o alto do labirinto leva a outra sala
		bat->vy = ((u8)bat->y < 96) ? BAT_SPEED : -BAT_SPEED;
}

#pragma restore
static void StepBat()
{
	Object* bat = &g_Objects[OBJ_BAT];
	bool held = (World_HolderOf(OBJ_BAT) != MAX_PLAYERS);

	Object_SteerBat();
	Rescue();
	if (bat->vx == 0 && bat->vy == 0 && bat->attr < 0)
		bat->vy = BAT_SPEED;
	if (!held)
	{
		bat->x += bat->vx;
		bat->y += bat->vy;
		Object_ChangeRoom(OBJ_BAT);
	}
	if (g_BatHeld != NONE)
	{
		Object* o = Obj((u8)g_BatHeld);
		o->x = bat->x + bat->w + 4;
		o->y = bat->y;
		o->room = bat->room;
	}

	if (bat->attr < 0 || !Object_Collide(OBJ_BAT, (u8)bat->attr))
		return;
	u8 id = (u8)bat->attr;
	u8 victim = World_HolderOf(id);
	if (victim != MAX_PLAYERS)
	{
		if (held)
			return;					// nas maos de alguem, nao rouba
		Who(victim)->held = NONE;
		Who(victim)->dropped = id;
	}
	if (g_BatHeld != NONE)
		Object_ChangeRoom((u8)g_BatHeld);
	g_BatHeld = id;
	g_Wanted = 0;
	bat->attr = BAT_FLY_TIME;
}

//-----------------------------------------------------------------------------
void World_Step(u8 vblanks)
{
	if (g_MatchOver)
		return;
	u8 second = g_Is50Hz ? 50 : 60;
	g_ClockVBlanks += vblanks;
	while (g_ClockVBlanks >= second)
	{
		g_ClockVBlanks -= second;
		CountIdle();
		if (g_TimeLeft && --g_TimeLeft == 0)
		{
			g_MatchOver = TRUE;
			return;
		}
	}
	for (u8 s = 0; s < MAX_PLAYERS; ++s)
		StepPlayer(s);
	StepSword();
	StepCup();
	StepMagnet();
	StepDoorsAndCup();
	StepBat();			// antes dos dragoes: quem esta na barriga vai junto com o que ele leva
	StepDragons();
}
