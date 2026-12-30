// MSX Adventure - menu principal, salas da rede e resultado
#include "netgame.h"
#include "bios_var.h"
#include "gen/version.h"

#define KEYBUF			0xFBF0
#define KEYBUF_END		0xFC18
#define DEFAULT_MINUTES	10
#define MAX_MINUTES		60

c8 g_MyName[NAME_SIZE] = "";
static c8 g_RoomName[ROOM_NAME_SIZE] = "";
static u8 g_Minutes = DEFAULT_MINUTES;
static bool g_JoyDown;

//-----------------------------------------------------------------------------
// Teclas, do buffer do BIOS

void Key_Clear()
{
	DisableInterrupt();
	g_GETPNT = (const c8*)g_PUTPNT;
	EnableInterrupt();
}

u8 Key_Get()
{
	const c8* p = (const c8*)g_GETPNT;
	if (p == (const c8*)g_PUTPNT)
		return 0;
	u8 key = *p++;
	if (p == (const c8*)KEYBUF_END)
		p = (const c8*)KEYBUF;
	g_GETPNT = p;
	return key;
}

// Espera um quadro e devolve a tecla; o joystick 1 vale por setas e ENTER
static u8 WaitKey()
{
	WaitVBlank();
	Link_Update();
	u8 joy = Player_ReadMenuJoystick();
	if (joy == 0)
		g_JoyDown = FALSE;
	else if (!g_JoyDown)
	{
		g_JoyDown = TRUE;
		return joy;
	}
	return Key_Get();
}

//-----------------------------------------------------------------------------
// Tela

// As letras sao as do painel, duas por tile: os menus ocupam as colunas do meio
#define LEFT			9
#define WIDTH			15

static void OpenScreen(const c8* title)
{
	WaitVBlank();
	VDP_EnableDisplay(FALSE);
	for (u8 i = 0; i < 32; ++i)
		Sprite_Hide(i);
	Text_SetColors();
	Text_Start();
	Text_Print(LEFT, 2, title);
	VDP_FillVRAM_16K(17, VDP_G1_ADDR_NT + 3 * 32 + LEFT, WIDTH);
}

// Escolhe uma linha: count itens a partir de (x, y), um a cada duas linhas. 0xFF = ESC
static u8 Choose(u8 x, u8 y, u8 count, u8 current)
{
	while (TRUE)
	{
		Text_Print(x - 1, y + current * 2, ">");
		u8 key;
		do
			key = WaitKey();
		while (key == 0);
		Text_Print(x - 1, y + current * 2, " ");
		if (key == KEYB_UP)
			current = current ? current - 1 : count - 1;
		else if (key == KEYB_DOWN)
			current = (current + 1 < count) ? current + 1 : 0;
		else if (key == KEYB_ENTER || key == ' ')
			return current;
		else if (key == KEYB_ESC)
			return 0xFF;
	}
}

// Le letras e numeros. FALSE = ESC
static bool ReadText(u8 x, u8 y, c8* text, u8 size, bool spaces)
{
	u8 len = 0;
	while (text[len])
		++len;
	while (TRUE)
	{
		c8 line[ROOM_NAME_SIZE + 2];
		Mem_Copy(text, line, len);
		line[len] = '_';
		line[len + 1] = 0;
		Text_Fill(x, y, line, 6);
		u8 key;
		do
			key = WaitKey();
		while (key == 0);
		if (key == KEYB_ESC)
			return FALSE;
		if (key == KEYB_ENTER && len)
		{
			Text_Fill(x, y, text, 6);
			return TRUE;
		}
		if (key == KEYB_BS && len)
			text[--len] = 0;
		if (key >= 'a' && key <= 'z')
			key -= 32;
		bool valid = (key >= 'A' && key <= 'Z') || (key >= '0' && key <= '9') || (spaces && key == ' ' && len);
		if (valid && len < size - 1)
		{
			text[len++] = key;
			text[len] = 0;
		}
	}
}

//-----------------------------------------------------------------------------
u8 Menu_Main()
{
	WaitVBlank();
	VDP_EnableDisplay(FALSE);
	Text_SetLogoColors();
	Text_Start();
	for (u8 y = 0; y < 9; ++y)
		VDP_WriteVRAM_16K(g_Panel + y * PANEL_W, VDP_G1_ADDR_NT + (y + 2) * 32 + 10, PANEL_W);
	Text_Print(13, 14, "REGULAR GAME");
	Text_Print(13, 16, "NETWORK GAME");
	Text_Print(13, 20, "VERSION " GAME_VERSION);
	Key_Clear();
	g_JoyDown = TRUE;
	Video_Flush(TICK_VBLANKS);
	u8 item = Choose(13, 14, 2, 0);
	return (item == 0xFF) ? MENU_QUIT : MENU_REGULAR + item;
}

// Espera na sala ate a partida comecar. FALSE = saiu
static bool Lobby()
{
	OpenScreen("ROOM");
	u8 shown = 0xFF;
	Video_Flush(TICK_VBLANKS);
	Key_Clear();
	while (TRUE)
	{
		u8 status = Link_GetStatus();
		if (status == LINK_PLAYING)
			return TRUE;
		if (status >= LINK_REFUSED)
		{
			Text_Fill(LEFT, 18, (status == LINK_CLOSED) ? "THE HOST LEFT" : (status == LINK_VERSION) ? "OTHER GAME VERSION" : "COULD NOT JOIN THE ROOM", WIDTH);
			Text_Fill(LEFT, 20, "PRESS A KEY", WIDTH);
			while (!WaitKey()) {}
			return FALSE;
		}
		if (status == LINK_LOBBY)
		{
			u8 mask = 0;
			for (u8 s = 0; s < MAX_PLAYERS; ++s)
				if (Link_IsPresent(s))
					mask |= 1 << s;
			if (mask != shown)
			{
				shown = mask;
				static const c8* const castle[MAX_PLAYERS] = { "YELLOW CASTLE", "WHITE CASTLE", "BLACK CASTLE" };
				for (u8 s = 0; s < MAX_PLAYERS; ++s)
				{
					u8 y = 6 + s * 3;
					VDP_Poke_16K(TILE_MARK(s), VDP_G1_ADDR_NT + y * 32 + LEFT);
					Text_Fill(LEFT + 1, y, Link_IsPresent(s) ? Link_GetName(s) : "...", 5);
					Text_Print(LEFT + 7, y, castle[s]);
				}
				Text_Print(LEFT, 16, "MINUTES:");
				Text_PrintNumber(LEFT + 5, 16, Link_GetMinutes());
				if (Link_IsPractice())
					Text_Print(LEFT, 18, "NO NETWORK: PRACTICE");
				Text_Print(LEFT, 20, Link_IsHost() ? "ENTER: START   ESC: LEAVE" : "WAITING FOR THE HOST");
			}
		}
		u8 key = WaitKey();
		if (key == KEYB_ESC)
			return FALSE;
		if (key == KEYB_ENTER && status == LINK_LOBBY && Link_IsHost())
			Link_Start();
	}
}

static bool CreateRoom()
{
	OpenScreen("CREATE ROOM");
	Text_Print(LEFT, 6, "ROOM NAME:");
	Text_Print(LEFT, 9, "MINUTES:");
	Text_PrintNumber(LEFT + 6, 9, g_Minutes);
	Video_Flush(TICK_VBLANKS);
	Key_Clear();
	if (!ReadText(LEFT + 6, 6, g_RoomName, ROOM_NAME_SIZE, TRUE))
		return FALSE;
	Text_Print(LEFT, 12, "UP/DOWN: CHANGE   ENTER: OK");
	while (TRUE)
	{
		Text_PrintNumber(LEFT + 6, 9, g_Minutes);
		u8 key = WaitKey();
		if (key == KEYB_ESC)
			return FALSE;
		if (key == KEYB_ENTER)
			break;
		if ((key == KEYB_UP || key == KEYB_RIGHT) && g_Minutes < MAX_MINUTES)
			++g_Minutes;
		if ((key == KEYB_DOWN || key == KEYB_LEFT) && g_Minutes > 1)
			--g_Minutes;
	}
	Link_Create(g_MyName, g_RoomName, g_Minutes);
	return Lobby();
}

static bool JoinRoom()
{
	OpenScreen("JOIN ROOM");
	Text_Print(LEFT, 20, "ENTER: JOIN   ESC: BACK");
	Video_Flush(TICK_VBLANKS);
	Key_Clear();
	u8 current = 0, timer = 0;
	while (TRUE)
	{
		if (timer == 0)
		{
			Link_ListRooms();
			timer = 60;
		}
		--timer;
		u8 count = Link_GetRoomCount();
		if (current >= count)
			current = 0;
		if ((timer & 15) == 0)
		{
			for (u8 i = 0; i < LINK_MAX_ROOMS; ++i)
			{
				u8 y = 6 + i * 2;
				const LinkRoom* room = Link_GetRoom(i);
				if (i >= count)
				{
					Text_Fill(LEFT, y, "", WIDTH);
					continue;
				}
				static c8 players[4] = "0/3";
				players[0] = '0' + room->players;
				Text_Print(LEFT, y, (i == current) ? ">" : " ");
				Text_Fill(LEFT + 1, y, room->name, 5);
				Text_Fill(LEFT + 6, y, room->host, 5);
				Text_Print(LEFT + 11, y, players);
				Text_PrintNumber(LEFT + 14, y, room->minutes);
			}
			if (count == 0)
				Text_Print(LEFT + 1, 6, Link_IsPractice() ? "NO NETWORK FOUND" : "LOOKING FOR ROOMS...");
		}
		u8 key = WaitKey();
		if (key == KEYB_ESC)
			return FALSE;
		if (key == KEYB_DOWN && current + 1 < count)
		{
			++current;
			timer = 16;
		}
		if (key == KEYB_UP && current)
		{
			--current;
			timer = 16;
		}
		if (key == KEYB_ENTER && count)
		{
			Link_Join(g_MyName, Link_GetRoom(current)->id);
			return Lobby();
		}
	}
}

void Menu_ShowConnecting()
{
	OpenScreen("NETWORK GAME");
	Text_Print(LEFT, 6, "LOOKING FOR THE NETWORK...");
	Video_Flush(TICK_VBLANKS);
}

bool Menu_Network()
{
	Text_LoadMarks();
	while (TRUE)
	{
		OpenScreen("NETWORK GAME");
		Text_Print(LEFT, 6, "YOUR NAME:");
		Video_Flush(TICK_VBLANKS);
		Key_Clear();
		if (!ReadText(LEFT + 6, 6, g_MyName, NAME_SIZE - 1, FALSE))
			return FALSE;
		Text_Print(LEFT + 2, 10, "CREATE ROOM");
		Text_Print(LEFT + 2, 12, "JOIN ROOM");
		u8 item = Choose(LEFT + 2, 10, 2, 0);
		if (item == 0xFF)
			continue;
		if (item == 0 ? CreateRoom() : JoinRoom())
			return TRUE;
		Link_Leave();
	}
}

//-----------------------------------------------------------------------------
// Tacas decidem; depois, medalhas, jogadores e dragoes mortos
static bool IsBetter(const Player* a, const Player* b)
{
	for (u8 i = 0; i < SCORE_MAX; ++i)
		if (a->score[i] != b->score[i])
			return a->score[i] > b->score[i];
	return FALSE;
}

void Menu_Results()
{
	if (!g_MatchOver)
	{
		if (Link_GetStatus() != LINK_CLOSED)
			return;					// saiu porque quis
		OpenScreen("THE HOST LEFT");
	}
	else
		OpenScreen("TIME IS UP!");

	u8 order[MAX_PLAYERS];
	for (u8 s = 0; s < MAX_PLAYERS; ++s)
	{
		u8 i = s;
		while (i && IsBetter(&g_Players[s], &g_Players[order[i - 1]]))
		{
			order[i] = order[i - 1];
			--i;
		}
		order[i] = s;
	}
	Text_Print(LEFT + 7, 5, "TROPHY MEDAL KILL DRG");
	for (u8 i = 0; i < MAX_PLAYERS; ++i)
	{
		u8 s = order[i], y = 7 + i * 2;
		const Player* p = &g_Players[s];
		if (!(p->flags & PF_PRESENT))
			continue;
		VDP_Poke_16K(TILE_MARK(s), VDP_G1_ADDR_NT + y * 32 + LEFT);
		Text_Print(LEFT + 1, y, Link_GetName(s));
		Text_PrintNumber(LEFT + 8, y, p->score[SCORE_TROPHY]);
		Text_PrintNumber(LEFT + 11, y, p->score[SCORE_MEDAL]);
		Text_PrintNumber(LEFT + 14, y, p->score[SCORE_KILL]);
		Text_PrintNumber(LEFT + 16, y, p->score[SCORE_DRAGON]);
	}
	if (g_MatchOver)
	{
		if (IsBetter(&g_Players[order[0]], &g_Players[order[1]]))
		{
			Text_Print(LEFT, 15, "WINNER:");
			Text_Print(LEFT + 4, 15, Link_GetName(order[0]));
		}
		else
			Text_Print(LEFT, 15, "DRAW GAME");
		Sound_SetLoop(FALSE);
		Sound_PlaySong(SONG_VICTORY);
	}
	Text_Print(LEFT, 20, "PRESS ENTER");
	Video_Flush(TICK_VBLANKS);
	Key_Clear();
	u8 key;
	do
		key = WaitKey();
	while (key != KEYB_ENTER && key != KEYB_ESC);
	Sound_SetLoop(TRUE);
	Sound_PlaySong(SONG_SILENCE);
}
