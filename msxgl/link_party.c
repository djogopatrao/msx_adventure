// MSX Adventure - a rede de link.h, pelo modulo de salas do MSXgl (network/net_party)
#include "netgame.h"
#include "network/net_party.h"
#include "math.h"
#include "bios_var.h"

#define GAME_ID			"ADVENT1"		// quem tem outra versao ve a sala, mas o dono recusa: ver tools/trim_net.py

static LinkMessageCB g_OnMessage;
static bool g_Practice;					// sem rede: dois robos
static u8 g_PracticeStatus;
static u8 g_BotTurn;
static u8 g_Ended;						// LINK_REFUSED ou LINK_CLOSED, ate tentar de novo

// O ultimo estado de cada um; so o mais novo interessa
static u8 g_State[LINK_STATE_MAX];		// do dono
static u8 g_Inputs[MAX_PLAYERS - 1][LINK_INPUT_MAX];
static u8 g_Sizes[MAX_PLAYERS];

// Na rede, o lugar 0 e do dono. O dono sorteia as cores ao comecar a partida, com todos na sala; elas
// vao nas opcoes, no mesmo pacote que avisa o comeco. Ate la, cada um tem o numero do seu lugar.
// A conta desfaz a si mesma, e cada um tem a mesma chance de cada cor.
#define OPTION_COLORS	1
#define NO_COLORS		0xFF
static u8 g_Colors;
static u8 g_Options[NETPARTY_OPTIONS_SIZE];		// do dono; [0] = minutos

static u8 Swap(u8 slot)
{
	if (g_Colors == NO_COLORS)
		return slot;
	slot = g_Colors - slot;
	return (slot & 0x80) ? slot + MAX_PLAYERS : slot;
}

static u8* Buffer(u8 slot) { return slot ? g_Inputs[slot - 1] : g_State; }

static void OnParty(u8 event, u8 slot, const u8* data, u8 size)
{
	switch (event)
	{
	case NETPARTY_EVENT_REFUSED:
		g_Ended = (slot == NETPARTY_REASON_VERSION) ? LINK_VERSION : LINK_REFUSED;
		break;
	case NETPARTY_EVENT_ENDED:
		if (slot != NETPARTY_REASON_FINISHED)
			g_Ended = LINK_CLOSED;
		break;
	case NETPARTY_EVENT_START:
		g_Colors = NetParty_GetOptions()[OPTION_COLORS] % MAX_PLAYERS;
		Mem_Set(0, g_Sizes, sizeof(g_Sizes));
		break;
	case NETPARTY_EVENT_INPUT:
	case NETPARTY_EVENT_STATE:
		if (slot < MAX_PLAYERS && size && size <= (slot ? LINK_INPUT_MAX : LINK_STATE_MAX))
		{
			Mem_Copy(data, Buffer(slot), size);
			g_Sizes[slot] = size;
		}
		break;
	case NETPARTY_EVENT_GAME:
		g_OnMessage(Swap(slot), data, size);
		break;
	}
}

void Link_Init(LinkMessageCB cb)
{
	g_OnMessage = cb;
	g_Ended = LINK_OFF;
	g_PracticeStatus = LINK_OFF;
	g_Practice = !Net_Initialize() || !NetParty_Open(GAME_ID, "", OnParty);
}

void Link_Close()
{
	NetParty_Close();
	Net_Shutdown();						// devolve a interrupcao como a encontrou: com a nossa
}

void Link_Update()
{
	if (!g_Practice)
		NetParty_Update();
}

bool Link_IsPractice() { return g_Practice; }

u8 Link_GetStatus()
{
	if (g_Practice)
		return g_PracticeStatus;
	switch (NetParty_GetStatus())
	{
	case NETPARTY_JOINING:	return LINK_JOINING;
	case NETPARTY_LOBBY:	return LINK_LOBBY;
	case NETPARTY_MATCH:	return LINK_PLAYING;
	}
	return g_Ended;
}

void Link_ListRooms() {}				// o modulo procura sozinho

u8 Link_GetRoomCount() { return g_Practice ? 0 : NetParty_GetRoomCount(); }

const LinkRoom* Link_GetRoom(u8 index)
{
	static LinkRoom room;
	const NetParty_Room* r = NetParty_GetRoom(index);
	room.id = index;
	room.players = r->Players;
	room.minutes = r->Options[0];
	Mem_Copy(r->Name, room.name, ROOM_NAME_SIZE - 1);
	Mem_Copy(r->Host, room.host, NAME_SIZE - 1);
	room.name[ROOM_NAME_SIZE - 1] = 0;
	room.host[NAME_SIZE - 1] = 0;
	return &room;
}

void Link_Create(const c8* player, const c8* room, u8 minutes)
{
	g_Ended = LINK_REFUSED;				// se nao criar
	g_Options[0] = minutes;
	g_Colors = NO_COLORS;
	if (g_Practice)
	{
		g_PracticeStatus = LINK_LOBBY;
		return;
	}
	NetParty_SetName(player);
	NetParty_Create(room, g_Options);
}

void Link_Join(const c8* player, u8 id)
{
	g_Ended = LINK_REFUSED;
	g_Colors = NO_COLORS;
	if (g_Practice)
		return;
	NetParty_SetName(player);
	NetParty_Join(id);
}

void Link_Start()
{
	u8 colors = (u8)(Math_GetRandom8() + (u8)g_JIFFY) % MAX_PLAYERS;
	if (g_Practice)
	{
		g_Colors = colors;
		g_PracticeStatus = LINK_PLAYING;
		return;
	}
	g_Options[OPTION_COLORS] = colors;
	NetParty_SetOptions(g_Options);
	NetParty_Start();					// daqui vem o NETPARTY_EVENT_START
}

void Link_Leave()
{
	g_Ended = LINK_OFF;
	g_PracticeStatus = LINK_OFF;
	if (!g_Practice)
		NetParty_Leave();
}

bool Link_IsHost() { return g_Practice || NetParty_IsHost(); }
u8 Link_GetSlot() { return Swap(g_Practice ? 0 : NetParty_GetSlot()); }

bool Link_IsPresent(u8 slot)
{
	slot = Swap(slot);
	return g_Practice || (NetParty_IsPlaying(slot) && !NetParty_IsLost(slot));
}

const c8* Link_GetName(u8 slot)
{
	slot = Swap(slot);
	if (!g_Practice)
		return NetParty_GetName(slot);
	return (slot == 0) ? g_MyName : (slot == 1) ? "ROBO A" : "ROBO B";
}

u8 Link_GetMinutes()
{
	u8 minutes = (g_Practice ? g_Options : NetParty_GetOptions())[0];
	return (minutes == 0 || minutes > 60) ? 60 : minutes;
}

void Link_SendState(const u8* data, u8 size)
{
	if (g_Practice)
		return;
	if (NetParty_IsHost())
		NetParty_SendState(data, size);
	else
		NetParty_SendInput(data, size);
}

const u8* Link_ReceiveState(u8* from, u8* size)
{
	if (g_Practice)
	{
		// Um estado de cada robo por passo
		if (g_PracticeStatus != LINK_PLAYING || ++g_BotTurn >= MAX_PLAYERS)
		{
			g_BotTurn = 0;
			return NULL;
		}
		*from = Swap(g_BotTurn);
		*size = Bot_Think(*from, g_State);
		return g_State;
	}
	for (u8 s = 0; s < MAX_PLAYERS; ++s)
		if (g_Sizes[s])
		{
			*from = Swap(s);
			*size = g_Sizes[s];
			g_Sizes[s] = 0;
			return Buffer(s);
		}
	return NULL;
}

bool Link_SendMessage(const u8* data, u8 size)
{
	if (!g_Practice)
		return NetParty_SendEvent(data, size);
	g_OnMessage(Swap(0), data, size);
	return TRUE;
}
