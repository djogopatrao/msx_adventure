// MSX Adventure - partida em rede: o jogador deste MSX, os pacotes e a tela
#include "netgame.h"
#include "bios_var.h"

#define CHAT_MAX		40
#define LAYER_OTHERS	14			// camadas 14 e 15, livres no jogo normal

// Estado: cabecalho, jogadores e objetos
#define ST_HEADER		5
#define ST_PLAYER		10
#define ST_SIZE			(ST_HEADER + MAX_PLAYERS * ST_PLAYER + NUM_MOVING * 3 + NUM_DRAGONS)

Player	g_Players[MAX_PLAYERS];
u8		g_DragonView[NUM_DRAGONS];
u16		g_TimeLeft;
bool	g_MatchOver;
u8		g_StepsPerSecond;

const u8 g_PlayerColor[MAX_PLAYERS] = { COLOR_DARK_YELLOW, COLOR_WHITE, COLOR_BLACK };

static u8	g_Slot;					// este MSX
static u8	g_Epoch;				// ultima mudanca de lugar aceita
static i16	g_HeldDX, g_HeldDY;
static u8	g_DropCount;
static bool g_TriggerDown;
static u8	g_Input[IN_SIZE];
static u8	g_State[ST_SIZE];
static bool g_Typing;
static c8	g_Chat[CHAT_MAX + 2];	// o primeiro byte e o tipo da mensagem
static u8	g_ChatLen;
static bool g_AskQuit;
static bool g_Shown[NUM_MOVING];
static u8	g_ShownRoom;
static c8	g_Names[MAX_PLAYERS][NAME_SIZE];
static bool g_Quit;
static u8	g_Burden;				// passos desde o ultimo descanso
bool	g_Resting;

//-----------------------------------------------------------------------------
// Mensagens

void Net_SendEvent(u8 event, u8 a, u8 b)
{
	u8 data[4];
	data[0] = MSG_EVENT;
	data[1] = event;
	data[2] = a;
	data[3] = b;
	Link_SendMessage(data, 4);
}

const c8* Net_GetName(u8 slot) { return g_Names[slot]; }

static void KeepNames()
{
	for (u8 s = 0; s < MAX_PLAYERS; ++s)
		if (Link_IsPresent(s))
			Mem_Copy(Link_GetName(s), g_Names[s], NAME_SIZE - 1);	// o zero do fim ja esta la
}

static void OnMessage(u8 from, const u8* data, u8 size)
{
	if (from >= MAX_PLAYERS || size < 2 || Link_GetStatus() != LINK_PLAYING)
		return;
	if (data[0] == MSG_CHAT)
	{
		c8 text[NAME_SIZE + 4 + CHAT_MAX];
		u8 n = 0;
		text[n++] = g_PlayerColor[from];
		const c8* name = Net_GetName(from);
		while (*name)
			text[n++] = *name++;
		text[n++] = COLOR_BLACK;
		text[n++] = ':';
		for (u8 i = 1; i < size && n < sizeof(text) - 1; ++i)
			if (data[i] >= ' ' && data[i] < 127)
				text[n++] = data[i];
		text[n] = 0;
		Panel_AddText(text);
	}
	else if (data[0] == MSG_EVENT && size >= 4
		&& data[1] < EV_COUNT && data[2] < MAX_PLAYERS && data[3] < MAX_PLAYERS)
	{
		u8 event = data[1];
		Panel_AddEvent(event, data[2], data[3]);
		if (event == EV_KILLED || event == EV_SLAIN)
			Sound_PlayEffect(SFX_KILL, 0);
		else if (event == EV_EATEN)
			Sound_PlayEffect(SFX_SWALLOW, 0);
		else if (event == EV_SCORED)
			Sound_PlaySong(SONG_PORTAL);
	}
}

// TAB comeca uma frase, ENTER manda, ESC desiste. ESC fora dela pede para sair.
static void ReadChat()
{
	u8 key;
	while ((key = Key_Get()) != 0)
	{
		if (!g_Typing)
		{
			if (g_AskQuit)
			{
				g_AskQuit = FALSE;
				Panel_ShowInput(NULL);
				if (key == 'Y' || key == 'y')
					g_Quit = TRUE;
			}
			else if (key == KEYB_TAB)
			{
				g_Typing = TRUE;
				g_ChatLen = 0;
				g_Chat[1] = 0;
				Panel_ShowInput(g_Chat + 1);
			}
			else if (key == KEYB_ESC)
			{
				g_AskQuit = TRUE;
				Panel_ShowInput("QUIT? Y/N");
			}
			continue;
		}
		if (key == KEYB_ENTER || key == KEYB_ESC)
		{
			if (key == KEYB_ENTER && g_ChatLen)
			{
				g_Chat[0] = MSG_CHAT;
				if (!Link_SendMessage((const u8*)g_Chat, g_ChatLen + 1))
					continue;		// fila cheia: a frase fica, para ENTER de novo
			}
			g_Typing = FALSE;
			Panel_ShowInput(NULL);
			continue;
		}
		if (key == KEYB_BS)
		{
			if (g_ChatLen)
				--g_ChatLen;
		}
		else if (key >= ' ' && key < 127 && g_ChatLen < CHAT_MAX)
			g_Chat[1 + g_ChatLen++] = key;
		g_Chat[1 + g_ChatLen] = 0;
		Panel_ShowInput(g_Chat + 1);
	}
}

//-----------------------------------------------------------------------------
// O jogador deste MSX

static bool InBridge()
{
	const Object* o = &g_Objects[OBJ_BRIDGE];
	return o->room == (i8)g_PlayerRoom && (u16)(g_PlayerX + 3 - o->x) < 44 && (u16)(g_PlayerY + 7 - o->y) < 55;	// sem sinal, vale pelas duas pontas
}

static bool HitsWall()
{
	return IS_WALL(Room_GetTile(g_PlayerX, g_PlayerY)) || IS_WALL(Room_GetTile(g_PlayerX + 3, g_PlayerY))
		|| IS_WALL(Room_GetTile(g_PlayerX, g_PlayerY + 7)) || IS_WALL(Room_GetTile(g_PlayerX + 3, g_PlayerY + 7));
}

// Um jogador nao atravessa o outro, nem dragao morto, nem boca aberta (o resto do corpo, sim).
// Se ja estao juntos, pode se afastar: e como se escapa da boca.
static bool g_Caught;				// dentro de uma boca aberta: anda a metade da velocidade

static bool Bumps(i16 oldX, i16 oldY)
{
	for (u8 i = 0; i < MAX_PLAYERS + NUM_DRAGONS; ++i)
	{
		i16 x, y;
		u8 w = BODY_W, h = BODY_H;
		if (i < MAX_PLAYERS)
		{
			const Player* p = &g_Players[i];
			if (i == g_Slot || p->room != g_PlayerRoom || !(p->flags & PF_ALIVE))
				continue;
			x = p->x;
			y = p->y;
		}
		else
		{
			const Object* o = &g_Objects[OBJ_DRAGON - MAX_PLAYERS + i];
			u8 view = g_DragonView[i - MAX_PLAYERS];
			if (o->room != (i8)g_PlayerRoom || view == DV_CHASE || view == DV_FULL)
				continue;
			x = o->x + 2;
			y = o->y + 2;
			w = DRAGON_W;
			h = MOUTH_H;
			if (view != DV_BITE)
			{
				y = o->y + DEAD_Y;
				h = DEAD_H;
			}
		}
		u8 dx = World_Distance(g_PlayerX, x), dy = World_Distance(g_PlayerY, y);
		if (dx < w && dy < h)
		{
			if (h == MOUTH_H)
				g_Caught = TRUE;
			if (dx < World_Distance(oldX, x) || dy < World_Distance(oldY, y))
				return TRUE;
		}
	}
	return FALSE;
}

// Um passo de v para perto de to
static i16 Toward(i16 v, i16 to)
{
	i16 d = to - v;
	if (d >= MAGNET_STEP)
		return v + MAGNET_STEP;
	return (d <= -MAGNET_STEP) ? v - MAGNET_STEP : v;
}

static bool IsStuck(i16 oldX, i16 oldY)
{
	return (u16)g_PlayerX >= 160 || (u16)g_PlayerY >= 184 || HitsWall() || Bumps(oldX, oldY);
}

// O ima de outro jogador puxa, mas nao atravessa paredes nem troca de sala
static void Pull()
{
	const Object* magnet = &g_Objects[OBJ_MAGNET];
	if ((g_Frame & 3) == 0)
		return;					// um pouco mais devagar que o jogador: da para fugir, com esforco
	i16 x = g_PlayerX, y = g_PlayerY;
	g_PlayerX = Toward(x, magnet->x);
	if (IsStuck(x, y))
		g_PlayerX = x;
	x = g_PlayerX;
	g_PlayerY = Toward(y, magnet->y);
	if (IsStuck(x, y))
		g_PlayerY = y;
}

// Entra nos castelos abertos, e no proprio mesmo com a porta fechada
static void EnterCastle(i8 dirY)
{
	for (u8 s = 0; s < MAX_PLAYERS; ++s)
	{
		const Object* door = &g_Objects[OBJ_DOOR + s];
		if (door->room != (i8)g_PlayerRoom)
			continue;
		bool enter;
		if (door->attr & DOOR_OPEN)
			enter = Object_Collide(NONE, OBJ_DOOR + s);
		else
			enter = (s == g_Slot && dirY < 0 && (u16)(g_PlayerX - 69) < 19 && (u16)(g_PlayerY - 136) < 13);
		// Saiu de dentro do proprio castelo fechado: o jogo o poe no portao, que aqui e parede
		if (s == g_Slot && dirY > 0 && g_PlayerY == 120 && !(door->attr & DOOR_OPEN))
			g_PlayerY = 144;
		if (enter)
		{
			g_PlayerRoom = (u8)door->attr;
			g_PlayerX = 78;
			g_PlayerY = 180;
			Room_Show();
		}
		return;
	}
}

static void MoveLocal()
{
	static const u8 weights[NUM_MOVING] = WEIGHTS;
	Player* me = &g_Players[g_Slot];
	u8 weight = (g_Held == NONE) ? 0 : weights[(u8)g_Held];
	g_Resting = FALSE;
	if (++g_Burden >= weight)
	{
		g_Burden = 0;
		g_Resting = (weight != 0);
	}
	if (g_Caught && (g_Frame & 1))
		g_Resting = TRUE;
	g_Caught = FALSE;
	Player_ReadInput();
	bool trigger = Player_IsTrigger() && !g_Typing;
	bool pressed = trigger && !g_TriggerDown;
	g_TriggerDown = trigger;
	if (!(me->flags & PF_ALIVE) || g_MatchOver || me->epoch != g_Epoch)
	{
		g_DirX = g_DirY = 0;
		return;
	}
	if (pressed && g_Held != NONE)
	{
		++g_DropCount;
		Sound_PlayEffect(SFX_DROP, 0);
	}

	u8 holder = World_HolderOf(OBJ_BRIDGE);
	g_BridgeSolid = (holder != MAX_PLAYERS && holder != g_Slot);

	i8 dirX = g_DirX, dirY = g_DirY;
	if (g_Resting)
		g_DirX = g_DirY = 0;
	bool wasInside = InBridge();
	i16 old = g_PlayerX;
	g_PlayerX += g_DirX * CURSOR_SPEED;
	if (Bumps(old, g_PlayerY))
	{
		g_PlayerX = old;
		g_DirX = 0;
	}
	old = g_PlayerY;
	g_PlayerY += g_DirY * CURSOR_SPEED;
	if (Bumps(g_PlayerX, old))
	{
		g_PlayerY = old;
		g_DirY = 0;
	}
	if (g_BridgeSolid && !wasInside && InBridge())
	{
		g_PlayerX -= g_DirX * CURSOR_SPEED;
		g_PlayerY -= g_DirY * CURSOR_SPEED;
		g_DirX = g_DirY = 0;
	}
	Player_CheckWalls(g_DirX != 0 || g_DirY != 0);
	if (me->flags & PF_PULLED)
		Pull();
	Player_ChangeRoom();
	EnterCastle(dirY);
	if (g_Rooms[g_PlayerRoom].flags & ROOM_DARK)
		Room_UpdateDark();

	g_Input[IN_DIR] = PACK_DIR(dirX, dirY);
}

static void PackInput()
{
	g_Input[IN_EPOCH] = g_Epoch;
	g_Input[IN_ROOM] = g_PlayerRoom;
	g_Input[IN_X] = PACK_X(g_PlayerX);
	g_Input[IN_Y] = PACK_Y(g_PlayerY);
	g_Input[IN_DROP] = g_DropCount;
}

// O dono mudou este jogador de lugar (inicio, renascer)?
static void SyncLocal()
{
	const Player* me = &g_Players[g_Slot];
	if (me->epoch != g_Epoch || (me->flags & PF_EATEN))		// na barriga, vai com o dragao
	{
		g_Epoch = me->epoch;
		bool moved = (g_PlayerRoom != me->room);
		g_PlayerRoom = me->room;
		g_PlayerX = me->x;
		g_PlayerY = me->y;
		Player_ResetWalk();
		if (moved)
			Room_Show();
		else if (g_Rooms[g_PlayerRoom].flags & ROOM_DARK)
			Room_UpdateDark();
	}
	if (me->held != g_Held)
	{
		if (me->held != NONE)
			Sound_PlayEffect(SFX_GRAB, 0);
		g_Held = me->held;
	}
	if (g_Held != NONE)
	{
		const Object* o = &g_Objects[(u8)g_Held];
		g_HeldDX = o->x - me->x;
		g_HeldDY = o->y - me->y;
	}
}

//-----------------------------------------------------------------------------
// Estado do mundo: do dono para os convidados

static void PackState()
{
	u8* d = g_State;
	*d++ = g_MatchOver;
	*d++ = (u8)g_TimeLeft;
	*d++ = (u8)(g_TimeLeft >> 8);
	u8 doors = 0;
	for (u8 s = 0; s < MAX_PLAYERS; ++s)
		if (g_Objects[OBJ_DOOR + s].attr & DOOR_OPEN)
			doors |= 1 << s;
	*d++ = doors;
	*d++ = (u8)(g_BatHeld + 1);
	const Player* p = g_Players;
	for (u8 s = 0; s < MAX_PLAYERS; ++s, ++p)
	{
		*d++ = p->flags;
		*d++ = p->room;
		*d++ = PACK_X(p->x);
		*d++ = PACK_Y(p->y);
		*d++ = (u8)(p->held + 1);
		*d++ = p->epoch;
		*d++ = p->score[0];
		*d++ = p->score[1];
		*d++ = p->score[2];
		*d++ = p->wait;
	}
	const Object* o = g_Objects;
	for (u8 i = 0; i < NUM_MOVING; ++i, ++o)
	{
		*d++ = (u8)o->room;
		*d++ = PACK_X(o->x);
		*d++ = PACK_Y(o->y);
	}
	for (u8 i = 0; i < NUM_DRAGONS; ++i)
		*d++ = g_DragonView[i];
}

static void OpenDoors(u8 doors)
{
	for (u8 s = 0; s < MAX_PLAYERS; ++s)
	{
		Object* door = &g_Objects[OBJ_DOOR + s];
		Room* room = &g_Rooms[(u8)door->room];
		if (!((doors >> s) & 1) || !(room->flags & ROOM_CLOSED))
			continue;
		room->flags &= ~ROOM_CLOSED;
		door->attr |= DOOR_OPEN;
		door->h = 8;
		door->sprite = 2;
		if (door->room == (i8)g_PlayerRoom)
			Room_Show();
	}
}

static void UnpackState(const u8* d, u8 size)
{
	if (size != ST_SIZE)
		return;
	g_MatchOver = d[0];
	g_TimeLeft = d[1] | ((u16)d[2] << 8);
	u8 doors = d[3];
	g_BatHeld = (i8)d[4] - 1;
	d += ST_HEADER;
	Player* p = g_Players;
	for (u8 s = 0; s < MAX_PLAYERS; ++s, ++p)
	{
		p->flags = d[0];
		p->room = d[1] & (NUM_ROOMS - 1);
		p->x = UNPACK_X(d[2]);
		p->y = UNPACK_Y(d[3]);
		p->held = (d[4] <= NUM_MOVING) ? (i8)d[4] - 1 : NONE;
		p->epoch = d[5];
		p->score[0] = d[6];
		p->score[1] = d[7];
		p->score[2] = d[8];
		p->wait = d[9];
		d += ST_PLAYER;
	}
	Object* o = g_Objects;
	for (u8 i = 0; i < NUM_MOVING; ++i, ++o)
	{
		o->room = d[0] & (NUM_ROOMS - 1);
		o->x = UNPACK_X(d[1]);
		o->y = UNPACK_Y(d[2]);
		d += 3;
	}
	for (u8 i = 0; i < NUM_DRAGONS; ++i)
		g_DragonView[i] = *d++;
	OpenDoors(doors);
}

//-----------------------------------------------------------------------------
// Tela

static void ShowPlayers()
{
	u8 layer = LAYER_OTHERS;
	const Player* p = g_Players;
	for (u8 s = 0; s < MAX_PLAYERS; ++s, ++p)
	{
		bool visible = (p->flags & (PF_ALIVE | PF_EATEN)) != 0;	// quem sai fica sem nenhum
		if ((p->flags & PF_PROTECT) && (g_Frame & 2))
			visible = FALSE;
		if (s == g_Slot)
		{
			if (visible)
				Sprite_Set(0, g_PlayerX, g_PlayerY, 0, g_PlayerColor[s]);
			else
				Sprite_Hide(0);
			continue;
		}
		if (visible && p->room == g_PlayerRoom)
			Sprite_Set(layer, p->x, p->y, 0, g_PlayerColor[s]);
		else
			Sprite_Hide(layer);
		++layer;
	}
}

static void ShowObjects()
{
	if (g_Held != NONE)
	{
		Object* o = &g_Objects[(u8)g_Held];
		o->x = g_PlayerX + g_HeldDX;		// sem esperar o dono da sala
		o->y = g_PlayerY + g_HeldDY;
		o->room = g_PlayerRoom;
	}
	Object* cup = &g_Objects[OBJ_CUP];
	cup->color = ((cup->color + 1) % 14) + 1;

	Object* bat = &g_Objects[OBJ_BAT];
	bool up = (g_Frame % 20 < 10);
	bat->sprite = up ? SPR_BAT_UP : SPR_BAT_DOWN;
	bat->h = up ? 20 : 16;
	if (!up)
		Sprite_Hide(OBJ_BAT + 10);

	for (u8 d = 0; d < NUM_DRAGONS; ++d)
	{
		Object* o = &g_Objects[OBJ_DRAGON + d];
		u8 view = g_DragonView[d];
		o->sprite = (view == DV_BITE) ? SPR_DRAGON_BITE : (view >= DV_DEAD) ? SPR_DRAGON_DEAD : SPR_DRAGON;
	}

	if (g_ShownRoom != g_PlayerRoom)		// o Room_Show ja mexeu em todos
	{
		g_ShownRoom = g_PlayerRoom;
		Mem_Set(TRUE, g_Shown, sizeof(g_Shown));
	}
	for (u8 id = 0; id < NUM_MOVING; ++id)
	{
		// Esconder custa tanto quanto desenhar: so na hora em que some
		bool here = (g_Objects[id].room == (i8)g_PlayerRoom);
		if (!here && !g_Shown[id])
			continue;
		g_Shown[id] = here;
		if (IS_DRAGON(id))
		{
			u8 view = g_DragonView[id - OBJ_DRAGON];
			if ((view == DV_BLINK && (g_Frame & 8)) || (view == DV_BLINK_FAST && (g_Frame & 2)))
			{
				Object_Show(id, 0, SPRITE_HIDE_Y);
				continue;
			}
		}
		Object_ShowInRoom(id);
	}
}

//-----------------------------------------------------------------------------
// Cada consulta a rede custa uns 5 ms: tres por passo bastam para 40 posicoes por segundo
#define MAX_POLLS		3
static u8 g_Polls;
static u8 g_PollTick;

void Net_Poll()
{
	u8 tick = (u8)g_JIFFY;
	if (g_Polls == 0 || tick == g_PollTick)
		return;
	g_PollTick = tick;
	--g_Polls;
	Link_Update();
}

// Convidado: manda a posicao se mudou, e de vez em quando, porque pode se perder
#define INPUT_REPEAT	4
static void SendInput()
{
	static u8 last[IN_SIZE];
	static u8 wait;
	bool changed = FALSE;
	for (u8 i = 0; i < IN_SIZE; ++i)
	{
		if (last[i] != g_Input[i])
			changed = TRUE;
		last[i] = g_Input[i];
	}
	if (changed)
		wait = 0;
	if ((wait++ & (INPUT_REPEAT - 1)) == 0 || wait == 2)		// a mudanca vai duas vezes
		Link_SendState(g_Input, IN_SIZE);
}

static void Match()
{
	bool host = Link_IsHost();
	g_Slot = Link_GetSlot();
	g_NetGame = TRUE;
	g_Typing = g_AskQuit = g_Quit = FALSE;
	g_TriggerDown = TRUE;
	g_DropCount = 0;
	g_Held = NONE;
	g_Frame = 0;
	g_MatchOver = FALSE;
	Mem_Set(0, g_Players, sizeof(g_Players));
	Mem_Set(0, g_DragonView, sizeof(g_DragonView));
	g_ShownRoom = 0xFF;
	Player_ResetWalk();
	Mem_Set(0, g_Names, sizeof(g_Names));
	KeepNames();
	Panel_Init();
	if (host)
		World_Start(Link_GetMinutes());
	else
	{
		Game_LoadNetLevel();
		g_Objects[OBJ_PORTAL].room = NONE;
		g_Objects[OBJ_DOT].room = NONE;
		for (u8 i = 0; i < NUM_MOVING; ++i)
			g_Objects[i].room = NONE;
		g_TimeLeft = (u16)Link_GetMinutes() * 60;
	}
	// Ate chegar o primeiro estado, espera na frente do proprio castelo
	g_PlayerRoom = g_Objects[OBJ_DOOR + g_Slot].room;
	g_PlayerX = 76;
	g_PlayerY = 160;
	g_Epoch = 0;
	Room_Show();

	u16 last = g_JIFFY;
	while (!g_Quit && Link_GetStatus() == LINK_PLAYING)
	{
		g_VBlank = 0;
		if (++g_Frame == 60)
			g_Frame = 0;
		g_Polls = MAX_POLLS;
		Net_Poll();
		KeepNames();
		ReadChat();
		MoveLocal();
		PackInput();
		Net_Poll();

		u8 from, size;
		const u8* data;
		if (host)
		{
			while ((data = Link_ReceiveState(&from, &size)) != NULL)
				World_Input(from, data, size);
			World_Input(g_Slot, g_Input, IN_SIZE);
			u16 now = g_JIFFY;
			World_Step((u8)(now - last));
			last = now;
			Net_Poll();
			PackState();
			OpenDoors(g_State[3]);
			Link_SendState(g_State, ST_SIZE);
		}
		else
		{
			while ((data = Link_ReceiveState(&from, &size)) != NULL)
				UnpackState(data, size);
			SendInput();
		}
		SyncLocal();
		ShowObjects();
		ShowPlayers();
		Panel_Update();
		Net_Poll();

		ShowStep();
		if (g_MatchOver)
			break;
	}
	// O dono continua mandando o fim por um tempo: o ultimo estado pode se perder
	if (g_MatchOver && host)
		for (u8 i = 0; i < 30; ++i)
		{
			Link_Update();
			Link_SendState(g_State, ST_SIZE);
			WaitVBlank();
		}
	g_NetGame = FALSE;
	g_BridgeSolid = FALSE;
	g_BatHeld = NONE;
	g_Held = NONE;
}

// Menus da rede e partidas, ate voltar ao menu principal
void Net_Main()
{
	Menu_ShowConnecting();
	Link_Init(OnMessage);
	g_StepsPerSecond = g_Is50Hz ? 17 : 20;
	while (Menu_Network())
	{
		Match();
		Menu_Results();
		Link_Leave();
	}
	Link_Close();
}
