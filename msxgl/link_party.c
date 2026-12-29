// MSX Adventure - a rede de link.h, pelo modulo de salas do MSXgl (network/net_party)
#include "netgame.h"
#include "network/net_party.h"

#define GAME_ID			"ADVENT1"		// mudar quando as regras ou os pacotes mudarem

static LinkMessageCB g_OnMessage;
static bool g_Practice;					// sem rede: dois robos
static u8 g_PracticeStatus;
static u8 g_BotTurn;
static u8 g_Ended;						// LINK_REFUSED ou LINK_CLOSED, ate tentar de novo

// O ultimo estado de cada um; so o mais novo interessa
static u8 g_State[LINK_STATE_MAX];		// do dono
static u8 g_Inputs[MAX_PLAYERS - 1][LINK_INPUT_MAX];
static u8 g_Sizes[MAX_PLAYERS];

static u8* Buffer(u8 slot) { return slot ? g_Inputs[slot - 1] : g_State; }

static void OnParty(u8 event, u8 slot, const u8* data, u8 size)
{
	switch (event)
	{
	case NETPARTY_EVENT_REFUSED:
		g_Ended = LINK_REFUSED;
		break;
	case NETPARTY_EVENT_ENDED:
		if (slot != NETPARTY_REASON_FINISHED)
			g_Ended = LINK_CLOSED;
		break;
	case NETPARTY_EVENT_START:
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
		g_OnMessage(slot, data, size);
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

static u8 g_Minutes;

void Link_Create(const c8* player, const c8* room, u8 minutes)
{
	g_Ended = LINK_REFUSED;				// se nao criar
	g_Minutes = minutes;
	if (g_Practice)
	{
		g_PracticeStatus = LINK_LOBBY;
		return;
	}
	u8 options[NETPARTY_OPTIONS_SIZE];
	Mem_Set(0, options, sizeof(options));
	options[0] = minutes;
	NetParty_SetName(player);
	NetParty_Create(room, options);
}

void Link_Join(const c8* player, u8 id)
{
	g_Ended = LINK_REFUSED;
	if (g_Practice)
		return;
	NetParty_SetName(player);
	NetParty_Join(id);
}

void Link_Start()
{
	if (g_Practice)
		g_PracticeStatus = LINK_PLAYING;
	else
		NetParty_Start();
}

void Link_Leave()
{
	g_Ended = LINK_OFF;
	g_PracticeStatus = LINK_OFF;
	if (!g_Practice)
		NetParty_Leave();
}

u8 Link_GetSlot() { return g_Practice ? 0 : NetParty_GetSlot(); }

bool Link_IsPresent(u8 slot)
{
	return g_Practice || (NetParty_IsPlaying(slot) && !NetParty_IsLost(slot));
}

const c8* Link_GetName(u8 slot)
{
	if (!g_Practice)
		return NetParty_GetName(slot);
	return (slot == 0) ? g_MyName : (slot == 1) ? "ROBO A" : "ROBO B";
}

u8 Link_GetMinutes()
{
	u8 minutes = g_Practice ? g_Minutes : NetParty_GetOptions()[0];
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
		*from = g_BotTurn;
		*size = Bot_Think(g_BotTurn, g_State);
		return g_State;
	}
	for (u8 s = 0; s < MAX_PLAYERS; ++s)
		if (g_Sizes[s])
		{
			*from = s;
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
	g_OnMessage(0, data, size);
	return TRUE;
}
