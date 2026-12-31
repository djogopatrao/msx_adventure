// Extrai o mapa da partida em rede, com as contas do proprio jogo (pc/brain.c), para o map.py.
#include "brain.c"
#include <string.h>
void World_Start(u8 minutes);
void Game_LoadNetLevel();

static bool g_Seen[NODES];			// alcancavel de algum castelo: portas fechadas, cada um entra so na sua
static int g_Region[NODES], g_Todo[NODES];

static void Explore(int slot)
{
	static bool seen[NODES];
	memset(seen, 0, sizeof(seen));
	int head = 0, tail = 0, n = NODE(Castle(slot), 76, 160);
	seen[n] = TRUE;
	g_Todo[tail++] = n;
	while (head < tail)
	{
		g_Seen[g_Todo[head]] = TRUE;
		Pos p = ToPos(g_Todo[head++]);
		for (int dir = 0; dir < 4; ++dir)
		{
			Pos q = p;
			if (!Step(slot, &q, dir) || seen[n = NODE(q.room, q.x, q.y)])
				continue;
			seen[n] = TRUE;
			g_Todo[tail++] = n;
		}
	}
}

int main()
{
	g_NetGame = TRUE;				// o mapa da rede
	Game_LoadNetLevel();			// o lugar da tabela, antes do sorteio
	int cupX = g_Objects[OBJ_CUP].x, cupY = g_Objects[OBJ_CUP].y, w = g_Objects[OBJ_CUP].w, h = g_Objects[OBJ_CUP].h;
	World_Start(5);
	memcpy(k_Objects, g_Objects, sizeof(k_Objects));
	g_PlayerRoom = 1;
	ReadMap();
	g_Pc.level = 1;					// sem contar perigos
	for (int s = 0; s < MAX_PLAYERS; ++s)
	{
		g_Players[s].flags = 0;
		g_Players[s].held = NONE;
	}
	for (int i = 0; i < NUM_MOVING; ++i)
		g_Objects[i].room = NONE;
	memcpy(k_Objects, g_Objects, sizeof(k_Objects));		// aqui o robo sabe tudo
	memcpy(k_Players, g_Players, sizeof(k_Players));
	FILE* f = fopen("tiles.bin", "wb");
	fwrite(g_RoomTiles, 1, sizeof(g_RoomTiles), f);
	fclose(f);
	Load none = { 0, 0, NONE };
	printf("cup %d %d %d %d\n", cupX, cupY, w, h);
	static const int spots[][3] = { { 8, 76, 153 }, { 12, 76, 153 }, { 13, 76, 153 }, { 9, 88, 153 }, { 10, 112, 25 }, { 11, 16, 153 }, { 16, 36, 153 }, { 17, 20, 25 } };	// como g_CupSpots
	int spotX[NUM_ROOMS], spotY[NUM_ROOMS];
	for (int r = 0; r < NUM_ROOMS; ++r)
	{
		spotX[r] = cupX;
		spotY[r] = cupY;
	}
	for (int i = 0; i < (int)(sizeof(spots) / sizeof(spots[0])); ++i)
	{
		spotX[spots[i][0]] = spots[i][1];
		spotY[spots[i][0]] = spots[i][2];
		printf("spot %d %d %d\n", spots[i][0], spots[i][1], spots[i][2]);
	}
	for (int s = 0; s < MAX_PLAYERS; ++s)
	{
		printf("castle %d %d %d\n", s, Castle(s), Inside(s));
		Explore(s);
		Flood(s, (Pos){ Castle(s), 76, 160 }, &none);
		for (int r = 0; r < NUM_ROOMS; ++r)
		{
			int best = FAR;
			for (int y = 0; y < 184; ++y)
				for (int x = 0; x < 160; ++x)
					if (Overlaps(x, y, 4, 8, spotX[r], spotY[r], w, h) && g_Cost[NODE(r, x, y)] < best)
						best = g_Cost[NODE(r, x, y)];
			if (best < FAR)
				printf("time %d %d %d\n", s, r, best);
		}
	}
	// Passagens separadas de cada sala, e aonde leva cada saida
	int count = 0;
	for (int n = 0; n < NODES; ++n)
	{
		if (g_Region[n] || !g_Seen[n])
			continue;
		int head = 0, tail = 0;
		g_Todo[tail++] = n;
		g_Region[n] = ++count;
		while (head < tail)
		{
			Pos p = ToPos(g_Todo[head++]);
			for (int s = 0; s < MAX_PLAYERS; ++s)
				for (int dir = 0; dir < 4; ++dir)
				{
					Pos q = p;
					if (!Step(s, &q, dir))
						continue;
					int m = NODE(q.room, q.x, q.y);
					if (q.room != p.room)
						printf("exit %d %c %d %d %d\n", n, "NSWE"[dir], m, p.x, p.y);
					else if (!g_Region[m])
					{
						g_Region[m] = count;
						g_Todo[tail++] = m;
					}
				}
		}
	}
	f = fopen("regions.bin", "wb");
	fwrite(g_Region, sizeof(int), NODES, f);
	fclose(f);
	return 0;
}
