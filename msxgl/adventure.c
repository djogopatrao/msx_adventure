// MSX Adventure - (L) Diogo Ferreira da Costa Patrao 2023
// Versao em C com o MSXgl, a partir do adventur.asc (msxbas2rom)
//
// Based on code by Diogo Patrao - Rutabagagames
// https://github.com/djogopatrao/msx_adventure
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version. See ../LICENSE.
#include "game.h"
#include "bios_var.h"
#if (ADV_DOS)
#include "netgame.h"
#endif
#include "input.h"
#include "math.h"

#define PAC_START_ROOM	9
#define PAC_DOTS		500
#define START_X			76
#define START_Y			160

//-----------------------------------------------------------------------------
// Estado compartilhado (game.h)

u8		g_Level;
Room	g_Rooms[NUM_ROOMS];
Object	g_Objects[NUM_OBJECTS];
u8		g_Frame;
u8		g_EndGame;

u8		g_PlayerRoom;
i16		g_PlayerX, g_PlayerY;
i16		g_CursorX, g_CursorY;
i8		g_DirX, g_DirY;
i8		g_Held;
i8		g_BatHeld;
i8		g_Attracted;
bool	g_UpdatePriority;
u8		g_DragonsKilled;
bool	g_NetGame;
bool	g_BridgeSolid;
i16		g_PacDots;

//-----------------------------------------------------------------------------
// Estado deste modulo

static bool g_Randomize;			// AL: jogo 3
static i8	g_StartRoom;			// StartAtOtherRoom
static u8	g_Portal;				// I2: portal em que o jogador entrou
static i16	g_HeldDX, g_HeldDY;		// DeltaOpX/Y: objeto carregado em relacao ao jogador
static i8	g_BridgeRoom;			// BRBRP: sala para onde voltar se a ponte acabar numa parede
static i16	g_BridgeY;				// BRBYP
static u8	g_BiteTime;				// ContaDragao
static u8	g_DoorAnim;				// AP
static u8	g_DoorObject;			// APF
static i8	g_ComboTimer;			// S2Timer

static bool g_Trigger;				// SG
static bool g_KeyReset, g_KeySelect;	// F1, F6 (ou botoes 1 + 2 + cima/baixo)
static bool g_F1Down;
#if (ADV_DOS)
static bool g_KeyQuit;				// ESC
#endif

//-----------------------------------------------------------------------------
// Interrupcao e entrada

void WaitVBlank()
{
	u8 now = g_VBlank;
	while (g_VBlank == now)
		Halt();
}

// Se sobra tempo, os sprites andam um terco do passo por interrupcao. Se o passo demorou, aparecem
// ja no lugar que cabe a este instante.
void ShowStep()
{
	if (g_VBlank < TICK_VBLANKS)
		WaitVBlank();
	while (TRUE)
	{
		u8 part = g_VBlank;
		if (part > TICK_VBLANKS)
			part = TICK_VBLANKS;
		Video_Flush(part);
		if (part == TICK_VBLANKS)
			return;
#if (ADV_DOS)
		if (g_NetGame)
			Net_Poll();
#endif
		while (g_VBlank == part)
			Halt();
	}
}

// Le o teclado direto, como o STICK do BASIC: a tabela NEWKEY do BIOS so e renovada a cada
// algumas interrupcoes. A leitura e protegida porque o BIOS usa a mesma porta.
static u8 ReadKeyRow(u8 row)
{
	DisableInterrupt();
	u8 keys = Keyboard_Read(row);
	EnableInterrupt();
	return keys;
}

#define IS_KEY_DOWN(keys, key)	(((keys) & (1 << KEY_IDX(key))) == 0)

static bool IsTriggerDown()
{
	return IS_KEY_DOWN(ReadKeyRow(KEY_ROW(KEY_SPACE)), KEY_SPACE) || IS_JOY_PRESSED(Joystick_Read(JOY_PORT_1), JOY_INPUT_TRIGGER_A);
}

static void ReadInput()
{
	u8 joy = Joystick_Read(JOY_PORT_1);
	u8 arrows = ReadKeyRow(KEY_ROW(KEY_UP));	// setas e espaco: linha 8
	u8 func = ReadKeyRow(KEY_ROW(KEY_F1));		// F1 e Shift: linha 6

	g_DirX = 0;
	g_DirY = 0;
	if (IS_KEY_DOWN(arrows, KEY_UP))		--g_DirY;
	if (IS_KEY_DOWN(arrows, KEY_DOWN))	++g_DirY;
	if (IS_KEY_DOWN(arrows, KEY_LEFT))	--g_DirX;
	if (IS_KEY_DOWN(arrows, KEY_RIGHT))	++g_DirX;
	if (g_DirX == 0 && g_DirY == 0)
	{
		if (IS_JOY_PRESSED(joy, JOY_INPUT_DIR_UP))		--g_DirY;
		if (IS_JOY_PRESSED(joy, JOY_INPUT_DIR_DOWN))	++g_DirY;
		if (IS_JOY_PRESSED(joy, JOY_INPUT_DIR_LEFT))	--g_DirX;
		if (IS_JOY_PRESSED(joy, JOY_INPUT_DIR_RIGHT))	++g_DirX;
	}
	g_Trigger = IS_KEY_DOWN(arrows, KEY_SPACE) || IS_JOY_PRESSED(joy, JOY_INPUT_TRIGGER_A);

	// F1 = nova vida; F6 (Shift + F1) = volta para a escolha de fase
	bool f1 = IS_KEY_DOWN(func, KEY_F1);
	bool shift = IS_KEY_DOWN(func, KEY_SHIFT);
	bool pressed = f1 && !g_F1Down;
	g_F1Down = f1;
	g_KeyReset = pressed && !shift;
	g_KeySelect = pressed && shift;
#if (ADV_DOS)
	g_KeyQuit = IS_KEY_DOWN(ReadKeyRow(KEY_ROW(KEY_ESC)), KEY_ESC);
#endif

	// O mesmo no joystick: botoes 1 + 2 e cima/baixo
	if (g_Trigger && IS_JOY_PRESSED(joy, JOY_INPUT_TRIGGER_B))
	{
		if (g_ComboTimer < 0)
			g_ComboTimer = 20;
		else if (--g_ComboTimer < 0 && g_DirX == 0)
		{
			if (g_DirY < 0)
				g_KeyReset = TRUE;
			else if (g_DirY > 0 && g_Level > 0)
				g_KeySelect = TRUE;
		}
	}
}

//-----------------------------------------------------------------------------
// Jogador

// Alterna entre a posicao real e a pretendida, para dar impressao de movimento
void DrawCursor()
{
	if (g_Frame & 1)
		Sprite_Set(0, g_PlayerX, g_PlayerY, 0, COLOR_LIGHT_YELLOW);
	else
		Sprite_Set(0, g_CursorX, g_CursorY, 0, COLOR_LIGHT_YELLOW);
}

// F1: volta para a frente do castelo e revive os dragoes (BASIC 6900)
static void NewLife()
{
	g_PlayerRoom = 1;
	g_PlayerX = START_X;
	g_PlayerY = START_Y;
	g_Held = NONE;
	for (u8 i = OBJ_DRAGON; i <= OBJ_DRAGON_RED; ++i)
	{
		g_Objects[i].attr = DRAGON_CHASE;
		g_Objects[i].sprite = SPR_DRAGON;
	}
	Room_Show();
}

// Pega objetos e esbarra em dragoes (BASIC 2100)
static void TouchObjects()
{
	for (u8 i = 0; i <= LAST_KEY; ++i)
	{
		if (i == OBJ_DOOR)
			i = OBJ_DOT;				// pula as portas e o portal
#if (ADV_LEVEL)
		else if (i == OBJ_DOT + 1)
			i = OBJ_KEY_GREEN;
#endif
		if (!Object_Collide(NONE, i) || (i8)i == g_Held)
			continue;
		if (IS_DRAGON(i))
		{
			Object_TouchDragon(i);
			continue;
		}

		if (g_BatHeld == (i8)i)			// toma do morcego
		{
			g_BatHeld = NONE;
			g_Objects[OBJ_BAT].attr = BAT_SEARCH;
			g_Attracted = i;
		}
		g_Held = i;
		Object* obj = &g_Objects[i];
		obj->x += 8 * g_DirX;
		obj->y += 8 * g_DirY;
		g_HeldDX = obj->x - g_PlayerX;
		g_HeldDY = obj->y - g_PlayerY;
		Sound_PlayEffect(SFX_GRAB, 0);
	}
}

// Guarda para onde voltar se o jogador trocar de sala pela ponte e sair dentro de uma parede
static void MarkBridgeExit()
{
	if ((g_DirY > 0 && g_PlayerY >= 184) || (g_DirY < 0 && g_PlayerY < 0))
	{
		g_BridgeRoom = g_PlayerRoom;
		g_BridgeY = g_PlayerY - CURSOR_SPEED * g_DirY;
	}
}

// Cantos testados contra as paredes, em pixels (XI, XJ, YI, YJ). Quando um eixo e barrado, o
// original refaz os cantos dele com outra folga, e o teste do outro eixo usa esse valor: e o
// que define como o jogador escorrega pelas quinas.
static i16 g_X0, g_X1, g_Y0, g_Y1;

static bool IsSolid(u8 tile) { return IS_WALL(tile) && tile < TILE_LOGO; }

// BASIC 2480
static void CheckWallX()
{
	if (g_DirX == 0)
		return;
	// Parede fina da sala 4: com o ponto cinza na sala, passa
	if (g_PlayerRoom == 4 && g_Objects[OBJ_DOT].room == 4)
		return;
	bool hit;
	if (g_DirX < 0)
	{
		if (g_PlayerRoom == 3 && g_PlayerX <= 0)
			return;
		hit = IS_WALL(Room_GetTile(g_X0, g_Y0)) || IS_WALL(Room_GetTile(g_X0, g_Y1));
	}
	else
		hit = IsSolid(Room_GetTile(g_X1, g_Y0)) || IsSolid(Room_GetTile(g_X1, g_Y1));
	if (hit)
	{
		i8 step = CURSOR_SPEED * g_DirX;
		g_PlayerX -= step;
		g_X0 = g_PlayerX;
		g_X1 = g_PlayerX - step;
		g_DirX = 0;
	}
}

// BASIC 2390
static void CheckWallY()
{
	if (g_DirY == 0)
		return;
	bool down = (g_DirY > 0);
	i16 y = down ? g_Y1 : g_Y0;
	if (IS_WALL(Room_GetTile(g_X0, y)) || IS_WALL(Room_GetTile(g_X1, y)))
	{
		i8 step = CURSOR_SPEED * g_DirY;
		g_PlayerY -= step;
		g_Y0 = g_PlayerY;
		g_Y1 = g_PlayerY - step;
		g_DirY = 0;
	}
	if (down || g_PlayerRoom == 5)
		MarkBridgeExit();
}

// Colisao do jogador com as paredes (BASIC 2300)
static void CheckWalls()
{
	// Andando na vertical dentro da ponte, ignora as paredes
	const Object* bridge = &g_Objects[OBJ_BRIDGE];
	if (g_DirY != 0 && g_DirX == 0 && g_Held != OBJ_BRIDGE && !g_BridgeSolid
		&& bridge->room == (i8)g_PlayerRoom
		&& g_PlayerX > bridge->x && g_PlayerX < bridge->x + 32
		&& g_PlayerY + 8 > bridge->y && g_PlayerY < bridge->y + 48)
	{
		MarkBridgeExit();
		return;
	}

	// Teleporte do jogo 4
	if (Room_GetTile(g_PlayerX, g_PlayerY) == TILE_TELEPORT)
	{
		g_PlayerRoom = 7;
		Room_Show();
		return;
	}

	g_X0 = g_PlayerX;
	g_X1 = g_PlayerX + 2;
	g_Y0 = g_PlayerY;
	g_Y1 = g_PlayerY + 7;
	if (g_Frame & 1)
	{
		CheckWallY();
		CheckWallX();
	}
	else
	{
		CheckWallX();
		CheckWallY();
	}
}

// Saiu pela ponte e caiu dentro de uma parede? Volta. (BASIC 1125)
static void CheckBridgeExit()
{
	if (g_BridgeRoom == NONE)
		return;
	bool empty = (Room_GetTile(g_PlayerX, g_PlayerY) == TILE_EMPTY);
	if (g_DirY == 0 && !empty)
	{
		g_PlayerRoom = g_BridgeRoom;
		g_PlayerY = g_BridgeY;
		g_BridgeRoom = NONE;
		Room_Show();
	}
	else if (empty)
		g_BridgeRoom = NONE;
}

// Dragao gigante da sala 14 do nivel 0 (BASIC 1152)
static void GiantDragon()
{
	if (g_Level != 0 || g_PlayerRoom != 14)
		return;
	Room* room = &g_Rooms[14];
	bool inMouth = (g_PlayerX > 72 && g_PlayerY < 96);
	if (room->layout == LAYOUT_DRAGON && inMouth)
	{
		room->layout = LAYOUT_BITE;
		g_BiteTime = 20;
		Room_Show();
		Sound_PlayEffect(SFX_BITE, 0);
	}
	if (room->layout == LAYOUT_BITE)
	{
		if (g_BiteTime > 0)
			--g_BiteTime;
		else
		{
			room->layout = LAYOUT_DRAGON;
			Room_Show();
			if (inMouth)
			{
				Sound_PlayEffect(SFX_SWALLOW, 0);
				g_PlayerX = 104;
				g_PlayerY = 104;
			}
		}
	}
}

// Leva o objeto carregado e solta com o botao (BASIC 1170)
static void MoveHeldObject()
{
	if (g_Held == NONE)
		return;
	u8 id = g_Held;
	Object* obj = &g_Objects[id];
	i8 oldRoom = obj->room;
	obj->x = g_PlayerX + g_HeldDX;
	obj->y = g_PlayerY + g_HeldDY;
	obj->room = g_PlayerRoom;
	Object_ChangeRoom(id);

	// Carregando o morcego, o que ele carrega vai junto
	if (id == OBJ_BAT && g_BatHeld != NONE)
	{
		Object* carried = &g_Objects[g_BatHeld];
		carried->x = obj->x + obj->w + 4;
		carried->y = obj->y;
		carried->room = obj->room;
	}
	if (obj->room != oldRoom)
		g_UpdatePriority = TRUE;
	Object_ShowInRoom(id);

	if (g_Trigger)
	{
		g_Held = NONE;
		Sound_PlayEffect(SFX_DROP, 0);
		if (g_Objects[OBJ_MAGNET].room == (i8)g_PlayerRoom)
			Object_UpdateMagnetPriority();
	}
}

// Passa para a sala vizinha (BASIC 2000)
static void ChangePlayerRoom()
{
	const Room* room = &g_Rooms[g_PlayerRoom];
	if (g_PlayerY >= 184 && g_DirY == 1)
	{
		u8 last = g_PlayerRoom;
		g_PlayerRoom = room->south;
		g_PlayerY -= 184;
		Room_Show();
		if (g_BridgeRoom != NONE && !IS_WALL(Room_GetTile(g_PlayerX, g_PlayerY)))
			g_BridgeRoom = NONE;

		// Saindo de um castelo, aparece na frente da porta
		room = &g_Rooms[g_PlayerRoom];
		if (room->layout == LAYOUT_CASTLE && (u8)g_Objects[ROOM_DOOR(room)].attr == last)
		{
			if (g_Held != NONE)
				g_Objects[g_Held].x -= g_PlayerX - 78;
			g_PlayerY = 120;
			g_PlayerX = 78;
		}
	}
	else
	{
		u8 next;
		if (g_PlayerY < 0 && g_DirY == -1)
		{
			next = room->north;
			g_PlayerY += 184;
		}
		else if (g_PlayerX >= 160 && g_DirX == 1)
		{
			next = room->east;
			g_PlayerX = 0;
		}
		else if (g_PlayerX < 0 && g_DirX == -1)
		{
			next = room->west;
			g_PlayerX = 156;
		}
		else
			return;
		g_PlayerRoom = Room_Next(next, g_PlayerRoom, (u8)g_PlayerY);
		Room_Show();
	}
}

//-----------------------------------------------------------------------------
// Portas e portais

// Entra nas portas abertas; a chave certa abre as fechadas (BASIC 1500)
static void CheckDoors()
{
	for (u8 i = OBJ_DOOR; i <= LAST_DOOR; ++i)
	{
#if (ADV_LEVEL)
		if (i == OBJ_DOOR_LAST + 1)
			i = OBJ_DOOR_GREEN;
#endif
		Object* door = &g_Objects[i];
		if (door->room != (i8)g_PlayerRoom)
			continue;
		if (door->attr & DOOR_OPEN)
		{
			if (Object_Collide(NONE, i))
			{
				g_PlayerRoom = (u8)door->attr;
				g_PlayerY = 180;
				Room_Show();
				return;
			}
		}
		else if (Object_Collide(KEY_OF(i), i))
		{
			g_Rooms[g_PlayerRoom].flags &= ~ROOM_CLOSED;
			door->attr |= DOOR_OPEN;
			door->h = 8;
			door->sprite = 2;
			g_DoorAnim = 8;
			g_DoorObject = i;
			Room_OpenDoor();
			return;
		}
	}
}

// Portais dos niveis 0 e 2; devolve TRUE se o jogador entrou em um (BASIC 1610)
static bool CheckPortals()
{
	if (g_Level != 0 && g_Level != 2)
		return FALSE;
	for (u8 i = OBJ_PORTAL; i <= OBJ_PORTAL3; ++i)
	{
		if (i == OBJ_DOT)
			continue;
		Object* portal = &g_Objects[i];
		if (portal->room != (i8)g_PlayerRoom)
			continue;
		portal->sprite = SPR_PORTAL + ((g_Frame >> 1) & 3);
		Object_Show(i, portal->x, portal->y);
		if (Object_Collide(NONE, i))
		{
			g_Portal = i;
			g_EndGame = END_PORTAL;
			return TRUE;
		}
	}
	return FALSE;
}

// Porta do castelo subindo (BASIC 1640)
static void AnimateDoor()
{
	if (g_DoorAnim == 0)
		return;
	const Object* door = &g_Objects[g_DoorObject];
	u8 sprite;
	if (g_DoorAnim > 3)
	{
		sprite = 4;
		Sprite_Set(23, door->x, door->y + 16, g_DoorAnim - 4, COLOR_BLACK);
	}
	else
	{
		sprite = g_DoorAnim + 1;
		Sprite_Hide(23);
	}
	Sprite_Set(12, door->x, door->y, sprite, COLOR_BLACK);
	--g_DoorAnim;
}

// A tela pisca ao som da vitoria (BASIC 7500)
static void PlayVictory()
{
	Video_Flush(TICK_VBLANKS);
	Sound_SetLoop(FALSE);
	Sound_PlaySong(SONG_VICTORY);
	for (u8 i = 0; i <= 200; ++i)
	{
		Video_FlashColor(COLORS((i % 14) + 1));
		WaitVBlank();
	}
}

//-----------------------------------------------------------------------------
// Um passo do jogo (BASIC 1000)
void Tick()
{
	ReadInput();
	if (g_KeyReset)
		NewLife();
	if (g_KeySelect)
	{
		g_EndGame = END_SELECT;
		return;
	}
#if (ADV_DOS)
	if (g_KeyQuit)
	{
		g_EndGame = END_QUIT;
		return;
	}
#endif

	bool moving = (g_DirX != 0 || g_DirY != 0);
	g_PlayerX += g_DirX * CURSOR_SPEED;
	g_PlayerY += g_DirY * CURSOR_SPEED;
	g_CursorX = g_PlayerX;
	g_CursorY = g_PlayerY;
	if (moving && (g_Rooms[g_PlayerRoom].flags & ROOM_DARK))
		Room_UpdateDark();

	// Objetos antes das paredes, para poder pegar o que esta dentro delas
	TouchObjects();
	CheckBridgeExit();
	if (moving)
		CheckWalls();
	Pac_Update(moving);
	GiantDragon();
	DrawCursor();
	MoveHeldObject();
	ChangePlayerRoom();
	CheckDoors();
	if (CheckPortals())
		return;
	AnimateDoor();

	// A taca pisca
	Object* cup = &g_Objects[OBJ_CUP];
	if (cup->room == (i8)g_PlayerRoom || g_Held == OBJ_CUP)
	{
		cup->color = ((cup->color + 1) % 14) + 1;
		if (g_Held != OBJ_CUP)
			Object_Show(OBJ_CUP, cup->x, cup->y);
	}
	if (cup->room == 0)
	{
		Award_CheckCup();
		g_EndGame = END_CUP;
		PlayVictory();
		return;
	}

	if (g_UpdatePriority)
	{
		Object_UpdateDragonPriority();
		Object_UpdateMagnetPriority();
		g_UpdatePriority = FALSE;
	}
	Object_MoveDragons();
	Object_MoveBat();
	Object_MoveMagnet();
}

//-----------------------------------------------------------------------------
// Fases

static void LoadLevel(u8 level)
{
	g_Level = level;
#if (ADV_DOS)
	static const u8* const rooms[NUM_LEVELS] = ROOM_LEVELS;
	static const u8* const objects[NUM_LEVELS] = OBJECT_LEVELS;
	Data_UnpackToRAM(rooms[level], g_Rooms);
	Data_UnpackToRAM(objects[level], g_Objects);
#else
	Mem_Copy(g_RoomData[level], g_Rooms, sizeof(g_Rooms));
	Mem_Copy(g_ObjectData[level], g_Objects, sizeof(g_Objects));
#endif
}

// Jogo 3: sorteia a sala dos objetos (BASIC 7210)
static void RandomizeObjects()
{
	for (u8 i = 0; i < NUM_RANDOM; ++i)
	{
		u8 room;
		u8 flags;
		do
		{
			room = Math_GetRandom8() % 31;
			flags = (u8)g_Rooms[room].flags;
		}
		while (flags & (g_RandomFlag[i] | ROOM_NO_RANDOM));
		g_Objects[i].room = room;
	}
}

// Prepara o jogador e mostra a primeira sala (BASIC 60)
static void StartLevel()
{
	if (g_Level == 0 && g_StartRoom == PAC_START_ROOM)
		Sound_PlaySong(SONG_PACMAN);
	g_BatHeld = NONE;
	g_Held = NONE;
	g_Attracted = NONE;
	g_BridgeRoom = NONE;
	g_DoorAnim = 0;
	g_Frame = 0;
	g_PacDots = PAC_DOTS;
	g_EndGame = END_NONE;
	g_ComboTimer = 0;
	g_BiteTime = 0;
	g_DragonsKilled = 0;
	g_PlayerX = g_CursorX = START_X;
	g_PlayerY = g_CursorY = START_Y;
	if (g_StartRoom != NONE)
	{
		g_PlayerRoom = g_StartRoom;
		g_StartRoom = NONE;
	}
	else
		g_PlayerRoom = (g_Level == 0) ? 0 : 1;

	if (g_Randomize)
		RandomizeObjects();
	Room_Show();
	for (u8 i = 24; i < 32; ++i)		// logotipo preto
		Video_SetColor(i << 3, COLORS(COLOR_BLACK));
}

// Escolhe a proxima fase conforme o fim desta (BASIC 250)
static void EndLevel()
{
	if (g_EndGame == END_PORTAL)
	{
		if (g_Level == 0)
		{
			// Portal da tela inicial: jogos 1 e 2; 3 = fase 2 com sorteio; 4 = fase 3
			u8 game = (u8)g_Objects[g_Portal].attr;
			g_Randomize = (game == 3);
			LoadLevel(game < 3 ? game : game - 1);
			Sound_SetLoop(TRUE);
			Sound_PlaySong(SONG_PORTAL);
		}
		else
		{
			// Portal escondido do nivel 2: labirinto dos pontinhos. O original deixava o
			// sorteio do jogo 3 ligado (AL=1), e a taca podia cair ja no castelo.
			g_Randomize = FALSE;
			g_StartRoom = PAC_START_ROOM;
			LoadLevel(0);
			Pac_Prepare();
		}
		return;
	}
	if (g_EndGame == END_CUP && g_Level == 3)
		Award_Give(AWARD_GAME4);
	g_Randomize = FALSE;
	LoadLevel(0);
}

// Devolve FALSE para sair do programa
static bool TitleScreen()
{
	Video_SetMode(TRUE);
	VDP_EnableDisplay(FALSE);
	VDP_SetColor(COLOR_BLACK);
	Data_UnpackToVRAM(g_TitleScreen, 0x0000);		// a VRAM inteira, com os sprites
	Sound_PlaySong(SONG_TITLE);
	VDP_EnableDisplay(TRUE);
#if (ADV_DOS)
	while (IS_KEY_DOWN(ReadKeyRow(KEY_ROW(KEY_ESC)), KEY_ESC))		// o ESC que trouxe ate aqui
		WaitVBlank();
#endif
	while (!IsTriggerDown())
	{
		WaitVBlank();
#if (ADV_DOS)
		if (IS_KEY_DOWN(ReadKeyRow(KEY_ROW(KEY_ESC)), KEY_ESC))
			return FALSE;
#endif
	}
	Sound_PlaySong(SONG_SILENCE);
	Math_SetRandomSeed8(g_JIFFY | 1);
	return TRUE;
}

#if (ADV_DOS)
//-----------------------------------------------------------------------------
// Partes do jogador que a partida em rede tambem usa

// O mapa da rede e o da fase NET_LEVEL com estas trocas: byte de g_Rooms e valor
#define ROOM_BYTE(room, field)	((room) * 8 + (field))
enum { R_LAYOUT = 0, R_COLOR, R_SOUTH, R_NORTH, R_EAST, R_WEST };	// ordem de Room
static const u8 g_NetMap[] =
{
	// Dentro dos castelos branco e preto, uma camara vazia, como no amarelo
	ROOM_BYTE(27, R_LAYOUT), EXIT_SOUTH,	ROOM_BYTE(27, R_COLOR), COLOR_WHITE,
	ROOM_BYTE(27, R_NORTH), 27,				ROOM_BYTE(27, R_EAST), 27,				ROOM_BYTE(27, R_WEST), 27,
	ROOM_BYTE(7, R_LAYOUT), EXIT_SOUTH,		ROOM_BYTE(7, R_COLOR), COLOR_BLACK,
	ROOM_BYTE(7, R_NORTH), 7,				ROOM_BYTE(7, R_EAST), 7,				ROOM_BYTE(7, R_WEST), 7,
	// Sala 8 (R no docs/map.txt), entre a frente do castelo preto e a 13
	ROOM_BYTE(8, R_LAYOUT), EXIT_NORTH | EXIT_SOUTH,	ROOM_BYTE(8, R_COLOR), COLOR_BLACK,
	ROOM_BYTE(8, R_NORTH), 6,				ROOM_BYTE(8, R_SOUTH), 13,
	ROOM_BYTE(8, R_EAST), 8,				ROOM_BYTE(8, R_WEST), 17,
	ROOM_BYTE(6, R_SOUTH), 8,				ROOM_BYTE(13, R_NORTH), 8,
	// O labirinto que ficava atras do castelo preto liga a 8 a 23, perto do branco (ver Room_Next).
	// De cima para baixo: 15, 14, 16 e 17, que e fechada embaixo
	ROOM_BYTE(17, R_EAST), 8,				ROOM_BYTE(15, R_WEST), 23,
	ROOM_BYTE(23, R_EAST), 15,				ROOM_BYTE(14, R_SOUTH), 16,
	ROOM_BYTE(16, R_NORTH), 14,				ROOM_BYTE(17, R_SOUTH), 17,
};

void Game_LoadNetLevel()
{
	LoadLevel(NET_LEVEL);
	const u8* p = g_NetMap;
	for (u8 i = sizeof(g_NetMap) / 2; i; --i)
	{
		u8 at = *p++;
		((u8*)g_Rooms)[at] = *p++;
	}
	g_Objects[OBJ_DRAGON + 1].x = 132;		// o verde
	g_Objects[OBJ_DRAGON + 1].y = 76;
}
void Player_ReadInput() { ReadInput(); }
bool Player_IsTrigger() { return g_Trigger; }

u8 Player_ReadMenuJoystick()
{
	u8 joy = Joystick_Read(JOY_PORT_1);
	if (IS_JOY_PRESSED(joy, JOY_INPUT_DIR_UP))		return KEYB_UP;
	if (IS_JOY_PRESSED(joy, JOY_INPUT_DIR_DOWN))	return KEYB_DOWN;
	if (IS_JOY_PRESSED(joy, JOY_INPUT_TRIGGER_A))	return KEYB_ENTER;
	return 0;
}

void Player_ResetWalk()
{
	g_BridgeRoom = NONE;
	g_DoorAnim = 0;
	g_ComboTimer = 0;
	g_CursorX = g_PlayerX;
	g_CursorY = g_PlayerY;
}

void Player_CheckWalls(bool moving)
{
	CheckBridgeExit();
	if (moving)
		CheckWalls();
}

void Player_ChangeRoom() { ChangePlayerRoom(); }

#endif

// Do titulo ate sair com ESC (no cartucho, para sempre)
static void Play()
{
	g_StartRoom = NONE;
	g_Randomize = FALSE;
	LoadLevel(0);
	while (TRUE)
	{
		StartLevel();
		while (TRUE)
		{
			g_VBlank = 0;
			Tick();
			if (++g_Frame == 60)
				g_Frame = 0;
			if (g_EndGame != END_NONE)
				break;
			ShowStep();
		}
#if (ADV_DOS)
		if (g_EndGame == END_QUIT)
			return;
#endif
		EndLevel();
	}
}

#if (ADV_DOS)
u8 main()		// o crt0 devolve ao DOS o valor de A
{
	if (!System_Init())
		return 1;
#else
void main()
{
	System_Init();
#endif
	g_F1Down = FALSE;		// o crt0 da ROM nao zera a RAM
	Room_Init();
	Sound_Init();
	System_InstallHook();
	g_NetGame = FALSE;
	g_BridgeSolid = FALSE;
	while (TitleScreen())
	{
		Video_InitGame();
#if (ADV_DOS)
		u8 choice = Menu_Main();
		if (choice == MENU_NETWORK)
			Net_Main();
		if (choice != MENU_REGULAR)
			continue;
		Video_InitGame();		// a tela como o jogo a espera
#endif
		Play();
		Sound_SetLoop(TRUE);
	}
#if (ADV_DOS)
	System_Exit();
	return 0;
#endif
}
