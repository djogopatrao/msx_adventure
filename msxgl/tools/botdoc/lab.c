// Roda as decisoes dos robos (pc/brain.c) em situacoes montadas e grava o que eles calcularam.
// Le os comandos de scenarios.sh; maps.py desenha o resultado. Ver build.sh.
#include "brain.c"
#include <string.h>
#include <time.h>
void World_Start(u8 minutes);
static void Bin(const char* f, const void* p, size_t n) { FILE* o = fopen(f, "wb"); fwrite(p, 1, n, o); fclose(o); }
// O robo ja viu todos os objetos nos lugares em que estao, e soube pela mensagem quem pegou a taca.
// Os jogadores, os dragoes e o morcego, so ve se estiverem na sala dele.
static void Remember()
{
	Brain_Start();
	memcpy(k_Objects, g_Objects, sizeof(k_Objects));
	for (int s = 0; s < MAX_PLAYERS; ++s)
		if (g_Players[s].flags && g_Players[s].held == OBJ_CUP && g_Players[s].room != g_PlayerRoom)
			Hear(EV_GOT_CUP, s);
	Look();
}

int main()
{
	char line[200], a[100]; int v[8];
	srand(3);
	g_NetGame = TRUE;
	World_Start(5);
	g_StepsPerSecond = 20;
	memcpy(k_Objects, g_Objects, sizeof(k_Objects));
	g_PlayerRoom = 1;
	ReadMap();
	g_Pc.level = 2;
	while (fgets(line, sizeof line, stdin))
	{
		if (sscanf(line, "obj %d %d %d %d", v, v+1, v+2, v+3) == 4)
		{ Object* o = &g_Objects[v[0]]; o->room = v[1]; o->x = v[2]; o->y = v[3]; }
		else if (sscanf(line, "view %d %d", v, v+1) == 2) g_DragonView[v[0]] = v[1];
		else if (sscanf(line, "player %d %d %d %d %d", v, v+1, v+2, v+3, v+4) == 5)
		{
			Player* p = &g_Players[v[0]]; p->flags = PF_PRESENT | PF_ALIVE; p->room = v[1]; p->x = v[2]; p->y = v[3]; p->held = v[4];
			if (v[0] == Me()) { g_PlayerRoom = v[1]; g_PlayerX = v[2]; g_PlayerY = v[3]; g_Held = v[4]; }
		}
		else if (sscanf(line, "gone %d", v) == 1) { g_Players[v[0]].flags = 0; g_Players[v[0]].held = NONE; }
		else if (sscanf(line, "level %d", v) == 1) g_Pc.level = v[0];
		else if (sscanf(line, "decide %s", a) == 1)
		{
			Remember(); g_Doors = Doors(); ReadMap();
			clock_t t0 = clock(); Decide(); fprintf(stderr, "%.0f ms\n", (clock() - t0) * 1000. / CLOCKS_PER_SEC);
			char f[160];
			snprintf(f, 160, "%s.cost", a); Bin(f, g_Cost, sizeof g_Cost);
			snprintf(f, 160, "%s.avoid", a); Bin(f, g_Avoid, sizeof g_Avoid);
			snprintf(f, 160, "%s.path", a); Bin(f, g_Path, g_PathSize * 4);
			snprintf(f, 160, "%s.goals", a); Bin(f, g_GoalCost, sizeof g_GoalCost);
			printf("%s goal=%d steps=%d home=%d cup=%d sword=%d magnet=%d gate=%d carrierhome=%d\n", a, g_Goal, g_PathSize, g_GoalCost[GOAL_HOME], g_GoalCost[OBJ_CUP], g_GoalCost[OBJ_SWORD], g_GoalCost[OBJ_MAGNET], g_GoalCost[GOAL_GATE], g_CarrierHome);
		}
		else if (!strncmp(line, "world", 5))
		{
			Bin("tiles.bin", g_RoomTiles, sizeof g_RoomTiles);
			for (int r = 0; r < NUM_ROOMS; ++r) printf("room %d layout=%d color=%d flags=%x n=%d s=%d w=%d e=%d\n", r, g_Rooms[r].layout, g_Rooms[r].color, g_Rooms[r].flags, g_Rooms[r].north, g_Rooms[r].south, g_Rooms[r].west, g_Rooms[r].east);
			for (int i = 0; i < NUM_OBJECTS; ++i) printf("obj %d room=%d x=%d y=%d attr=%d color=%d sprite=%d w=%d h=%d\n", i, g_Objects[i].room, g_Objects[i].x, g_Objects[i].y, g_Objects[i].attr, g_Objects[i].color, g_Objects[i].sprite, g_Objects[i].w, g_Objects[i].h);
		}
		fflush(stdout);
	}
	return 0;
}
