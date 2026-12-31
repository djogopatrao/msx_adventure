// MSX Adventure - salas: desenho, labirinto invisivel, labirinto dos pontinhos e conquistas
#include "game.h"

#define NT(x, y)		(VDP_G1_ADDR_NT + (y) * 32 + (x))
#define PAC_FIRST		9			// salas 9-13 do nivel 0
#define PAC_COUNT		5
#define PAC_ROOM(r)		((g_Level == 0) && ((r) >= PAC_FIRST) && ((r) < PAC_FIRST + PAC_COUNT))
#define DARK_RADIUS		3

static u8 g_Map[MAP_W * MAP_H];						// area de jogo da sala atual (SC)
static u8 g_PacMap[PAC_COUNT][MAP_W * MAP_H];		// labirintos com pontinhos (PacManSc)
static u8 g_PacSound;								// PacManCount
static u8 g_DarkX, g_DarkY;							// tile no centro da area visivel
static bool g_Awards[AWARD_MAX];					// Conquistas

void Room_Init()
{
	Mem_Set(0, g_Awards, sizeof(g_Awards));
	Mem_Set(0, g_PacMap, sizeof(g_PacMap));
	g_PacSound = 0;
}

//-----------------------------------------------------------------------------
// Tile sob um ponto da tela. Coordenada negativa vale 0, como a divisao inteira do BASIC.
u8 Room_GetTile(i16 x, i16 y)
{
	u8 tx = (x < 0) ? 0 : (u8)(x >> 3);
	u8 ty = (y < 0) ? 0 : (u8)(y >> 3);
	if (ty >= MAP_H)
		return TILE_EMPTY;
	if (tx >= MAP_W)
		return PANEL_ROW(ty)[tx - MAP_W];
	return g_Map[ty * MAP_W + tx];
}

static void SetTile(u8 tx, u8 ty, u8 tile)
{
	g_Map[ty * MAP_W + tx] = tile;
	VDP_Poke_16K(tile, NT(tx, ty));
}

//-----------------------------------------------------------------------------
// Conquistas (BASIC 13000-14530)

static void ShowAwards()
{
	if (g_NetGame)
		return;
	for (u8 i = 0; i < AWARD_MAX; ++i)
		if (g_Awards[i])
			VDP_Poke_16K(144 + i, NT(22 + i, 10));
}

void Award_Give(u8 award)
{
	if (g_Awards[award])
		return;
	g_Awards[award] = TRUE;
	ShowAwards();
}

// A taca chegou ao castelo
void Award_CheckCup()
{
	if (g_DragonsKilled == 0)
		Award_Give(AWARD_PACIFIST);
	if (g_Attracted == OBJ_CUP)
		Award_Give(AWARD_ATTRACTED);
	u8 i = 0;
	while (i <= OBJ_BRIDGE && g_Objects[i].room == 0)
		++i;
	if (i > OBJ_BRIDGE)
		Award_Give(AWARD_HOARDER);
	if (g_BatHeld == OBJ_CUP)
		Award_Give(AWARD_OUTSOURCED);
}

//-----------------------------------------------------------------------------
// Labirinto invisivel (BASIC 3000-4390): so aparece o que esta a 3 tiles do jogador

static bool InDarkView(u8 x, u8 y)
{
	// Sem sinal, uma so comparacao vale para os dois lados
	return (u8)(x - g_DarkX + DARK_RADIUS) <= 2 * DARK_RADIUS && (u8)(y - g_DarkY + DARK_RADIUS) <= 2 * DARK_RADIUS;
}

static void SetDarkCenter()
{
	g_DarkX = (g_PlayerX < 0) ? 0 : (u8)(g_PlayerX >> 3);
	g_DarkY = (g_PlayerY < 0) ? 0 : (u8)(g_PlayerY >> 3);
}

// Desenha (ou apaga) o que esta em volta de (cx, cy) e fora da area visivel atual
static void DrawAround(u8 cx, u8 cy, bool draw)
{
	u8 x0 = (cx < DARK_RADIUS) ? 0 : cx - DARK_RADIUS;
	u8 y0 = (cy < DARK_RADIUS) ? 0 : cy - DARK_RADIUS;
	for (u8 y = y0; y <= cy + DARK_RADIUS && y < MAP_H; ++y)
		for (u8 x = x0; x <= cx + DARK_RADIUS && x < MAP_W; ++x)
			if (!InDarkView(x, y))
				VDP_Poke_16K(draw ? g_Map[y * MAP_W + x] : TILE_EMPTY, NT(x, y));
}

void Room_UpdateDark()
{
	u8 oldX = g_DarkX, oldY = g_DarkY;
	SetDarkCenter();
	u8 newX = g_DarkX, newY = g_DarkY;
	if (newX == oldX && newY == oldY)
		return;
	DrawAround(oldX, oldY, FALSE);		// o que saiu da area visivel
	g_DarkX = oldX;
	g_DarkY = oldY;
	DrawAround(newX, newY, TRUE);		// o que entrou
	g_DarkX = newX;
	g_DarkY = newY;
}

//-----------------------------------------------------------------------------
// Desenho da sala (BASIC 7000)

// Sala comum: moldura com as saidas dadas pelos bits do layout
static void BuildRoom(u8 exits)
{
	Mem_Set(TILE_EMPTY, g_Map, sizeof(g_Map));

	u8 north = (exits & EXIT_NORTH) ? TILE_EMPTY : TILE_WALL;
	u8 south = (exits & EXIT_SOUTH) ? TILE_EMPTY : TILE_WALL;
	for (u8 x = 0; x < MAP_W; ++x)
	{
		bool gap = (x >= 8 && x <= 11);
		u8 n = gap ? north : TILE_WALL;
		u8 s = gap ? south : TILE_WALL;
		g_Map[x] = n;
		g_Map[x + MAP_W] = n;
		g_Map[x + MAP_W * (MAP_H - 2)] = s;
		g_Map[x + MAP_W * (MAP_H - 1)] = s;
	}

	// Nas saidas laterais o original grava o tile 0, que tambem e vazio
	u8 side = (exits & THIN_WALLS) ? TILE_THIN : TILE_WALL;
	u8 west = (exits & EXIT_WEST) ? 0 : side;
	u8 east = (exits & EXIT_EAST) ? 0 : side;
	u8* row = &g_Map[MAP_W * 2];
	for (u8 y = 2; y < MAP_H - 2; ++y)
	{
		row[0] = west;
		row[MAP_W - 1] = east;
		row += MAP_W;
	}
}

// Abre a porta do castelo (BASIC 7900)
void Room_OpenDoor()
{
	for (u8 y = 14; y <= 17; ++y)
	{
		SetTile(9, y, TILE_EMPTY);
		SetTile(10, y, TILE_EMPTY);
	}
}

// Cor da parede fina; com o ponto cinza e mais dois objetos na sala 4 ela some (BASIC 6800)
void Room_SetThinWallColor()
{
	u8 color = COLORS(COLOR_BLACK);
	if (g_PlayerRoom == 4 && g_Objects[OBJ_DOT].room == 4)
	{
		u8 count = 0;
		for (u8 i = 0; i <= OBJ_BRIDGE; ++i)
			if (g_Objects[i].room == 4)
				++count;
		if (count >= 2)
		{
			color = COLORS(COLOR_BG);
			Award_Give(AWARD_EASTER_EGG);
		}
	}
	Video_SetColor(TILE_THIN, color);
}

static void DrawMap(bool dark)
{
	const u8* map = g_Map;
	u16 nt = VDP_G1_ADDR_NT;
	for (u8 y = 0; y < MAP_H; ++y)
	{
		if (dark)
			VDP_FillVRAM_16K(TILE_EMPTY, nt, MAP_W);
		else
			VDP_WriteVRAM_16K(map, nt, MAP_W);
		if (!g_NetGame)
			VDP_WriteVRAM_16K(PANEL_ROW(y), nt + MAP_W, PANEL_W);
		map += MAP_W;
		nt += 32;
	}
	if (dark)
	{
		SetDarkCenter();
		u8 x = g_DarkX, y = g_DarkY;
		g_DarkX = g_DarkY = 128;		// nada visivel ainda
		DrawAround(x, y, TRUE);
		g_DarkX = x;
		g_DarkY = y;
	}
}

// Na rede, os lados do labirinto levam a duas salas: pelo alto, 17 e 15 ainda se ligam; pelo meio,
// a tabela leva a 8 e a 23. Nas fases de um jogador estes pares nao existem
u8 Room_Next(u8 to, u8 from, u8 y)
{
	if (y < 64)
	{
		if (from == 17 && to == 8)
			return 15;
		if (from == 15 && to == 23)
			return 17;
	}
	return to;
}

#if (ADV_DOS)
// Na rede, 4 linhas de uma coluna mudam nestas salas, e o pe da 14 e da 17
static void PatchMap()
{
	u8 room = g_PlayerRoom, tile = TILE_EMPTY;
	if (room == 14 || room == 17)
	{
		// A 14 desce para a 16 por duas passagens, como as do alto da 16; a 17 e fechada
		u8* row = &g_Map[(MAP_H - 2) * MAP_W];
		for (u8 x = 0; x < MAP_W; ++x)
		{
			u8 t = (room == 14 && (x == 4 || x == 5 || x == 14 || x == 15)) ? TILE_EMPTY : TILE_WALL;
			if (room == 14)
				row[x] = t;
			row[x + MAP_W] = t;			// da 17, so a ultima linha
		}
	}
	u8* p = &g_Map[10 * MAP_W];
	if (room == 23)					// abre a direita, para a 15
		p += MAP_W - 1;
	else if (room == 15 || room == 17)
	{
		// Fecha a passagem de baixo entre a 17 e a 15, que atalhava o labirinto
		tile = TILE_WALL;
		p += 8 * MAP_W;
		if (room == 17)
			p += MAP_W - 1;
	}
	else if (room != 8)				// abre a esquerda, para a 17
		return;
	for (u8 i = 4; i; --i)
	{
		*p = tile;
		p += MAP_W;
	}
}
#endif

// Mostra a sala g_PlayerRoom. A tela so volta a ser ligada no proximo Video_Flush.
void Room_Show()
{
	const Room* room = &g_Rooms[g_PlayerRoom];

	WaitVBlank();
	VDP_EnableDisplay(FALSE);
	Video_SetColor(152, COLORS(COLOR_WHITE));		// quadro das conquistas
	Video_SetColor(TILE_WALL, COLORS(room->color));
	Video_SetColor(TILE_EMPTY, COLORS(COLOR_BLACK));
	Room_SetThinWallColor();

	if (PAC_ROOM(g_PlayerRoom))
		Mem_Copy(g_PacMap[g_PlayerRoom - PAC_FIRST], g_Map, sizeof(g_Map));
	else if (room->layout & LAYOUT_FIXED)
		Data_UnpackToRAM(g_Layouts[room->layout & 0x7F], g_Map);
	else
		BuildRoom(room->layout);
	if (room->layout == LAYOUT_CASTLE && !(room->flags & ROOM_CLOSED))
		Room_OpenDoor();

#if (ADV_DOS)
	if (g_NetGame)
		PatchMap();
#endif

	// Apaga os sprites da porta
	Sprite_Hide(12);
	Sprite_Hide(23);

	// No nivel 0 o mesmo portal serve aos jogos 1 e 4, conforme a sala
	if (g_Level == 0 && (g_PlayerRoom == 1 || g_PlayerRoom == 4))
	{
		g_Objects[OBJ_PORTAL].attr = g_PlayerRoom;
		g_Objects[OBJ_PORTAL].room = g_PlayerRoom;
	}
	Object_ShowAll();

	DrawMap(room->flags & ROOM_DARK);
	g_UpdatePriority = TRUE;
	ShowAwards();
}

//-----------------------------------------------------------------------------
// Labirinto dos pontinhos (BASIC 10000-12210)

void Pac_Prepare()
{
	for (u8 r = 0; r < PAC_COUNT; ++r)
	{
		u8* map = g_PacMap[r];
		Data_UnpackToRAM(g_Layouts[1 + r], map);
		for (u16 i = 0; i < MAP_W * MAP_H; ++i)
			if (map[i] == TILE_EMPTY)
				map[i] = TILE_DOT;
	}
}

// Mostra os pontinhos restantes, como o PRINT do BASIC
static void ShowDots()
{
	u8 text[6];
	u8 len = 0;
	u16 value = g_PacDots;
	text[len++] = ' ';
	if (value >= 100)
		text[len++] = '0' + (u8)(value / 100);
	if (value >= 10)
		text[len++] = '0' + (u8)((value / 10) % 10);
	text[len++] = '0' + (u8)(value % 10);
	text[len++] = ' ';
	VDP_WriteVRAM_16K(text, NT(23, 12), len);
}

static void EatDot()
{
	if (g_PacSound)
		--g_PacSound;
	if (Room_GetTile(g_PlayerX, g_PlayerY) != TILE_DOT)
		return;

	u8 tx = (g_PlayerX < 0) ? 0 : (u8)(g_PlayerX >> 3);
	u8 ty = (g_PlayerY < 0) ? 0 : (u8)(g_PlayerY >> 3);
	SetTile(tx, ty, TILE_EMPTY);
	g_PacMap[g_PlayerRoom - PAC_FIRST][ty * MAP_W + tx] = TILE_EMPTY;
	if (g_PacSound == 0)
	{
		Sound_PlayEffect(SFX_DOT, 1);
		g_PacSound = 3;
	}
	--g_PacDots;
	ShowDots();

	if (g_PacDots == 0)
	{
		// Terminou: abre a saida para a sala do dragao e poe as setinhas
		g_Rooms[13].north = 14;
		for (u8 r = 0; r < PAC_COUNT; ++r)
			g_PacMap[r][MAP_W + 7] = 137;
		g_PacMap[1][MAP_W + 7] = 140;
		Room_Show();
		g_PacDots = -1;
	}
}

void Pac_Update(bool moved)
{
	if (!PAC_ROOM(g_PlayerRoom))
		return;
	if (moved && g_PacDots > 0)
		EatDot();
	if (g_PacDots <= 0)
	{
		// Pisca as setinhas e deixa o dragao amarelo em paz
		Video_SetColor(TILE_THIN, (u8)(((g_Frame & 15) << 4) | 13));
		g_Objects[OBJ_DRAGON].attr = DRAGON_DEAD;
	}
}
