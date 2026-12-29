// MSX Adventure - no lugar da rede, so para os testes das regras (ver link.h; build.sh stub)
//
// Com o tests/rede3.py, os pacotes passam por uma caixa de correio na RAM: o script do openMSX a
// le e escreve como se fosse uma placa de rede, e um programa no PC faz o papel das salas.
// Sem ele, a sala criada recebe dois robos.
//
// Cada anel guarda [tamanho][tipo][dados]. Quem escreve so mexe no "head", e por ultimo.
#include "netgame.h"

#define BOX_MAGIC		0x5A

enum { TX_LIST = 1, TX_CREATE, TX_JOIN, TX_START, TX_LEAVE, TX_STATE, TX_MSG };
enum { RX_ROOMS = 1, RX_JOINED, RX_REFUSED, RX_PLAYERS, RX_STARTED, RX_CLOSED, RX_STATE, RX_MSG };

volatile u8 g_BoxPresent;		// o script escreve BOX_MAGIC a cada quadro
volatile u8 g_BoxTxHead, g_BoxTxTail, g_BoxRxHead, g_BoxRxTail;
u8 g_BoxTx[256];
u8 g_BoxRx[256];

static LinkMessageCB g_OnMessage;
static bool g_Practice;
static u8 g_Status;
static u8 g_Slot;
static bool g_Host;
static u8 g_Present;			// um bit por jogador
static u8 g_Minutes;
static c8 g_Names[MAX_PLAYERS][NAME_SIZE];
static LinkRoom g_RoomList[LINK_MAX_ROOMS];
static u8 g_RoomCount;

static u8 g_Packet[LINK_STATE_MAX + 2];
static u8 g_StateSize;			// > 0: ha um estado em g_Packet
static bool g_StateRead;		// e ja foi entregue
static u8 g_BotTurn;

static void Send(u8 type, const u8* data, u8 size)
{
	u8 head = g_BoxTxHead;
	u8 used = head - g_BoxTxTail;
	if (g_Practice || (u8)(255 - used) < (u8)(size + 2))
		return;
	g_BoxTx[head++] = size;
	g_BoxTx[head++] = type;
	while (size--)
		g_BoxTx[head++] = *data++;
	g_BoxTxHead = head;
}

static void CopyText(c8* dst, const u8* src, u8 size)
{
	while (--size && *src)
		*dst++ = *src++;
	*dst = 0;
}

void Link_Init(LinkMessageCB cb)
{
	g_OnMessage = cb;
	g_Status = LINK_OFF;
	g_RoomCount = 0;
	g_StateSize = 0;
	g_StateRead = FALSE;
	g_BoxTxHead = g_BoxTxTail = 0;
	g_BoxRxHead = g_BoxRxTail = 0;
	g_BoxPresent = 0;				// por ultimo: o script so mexe nos aneis depois de ver o zero
	for (u8 i = 0; i < 5; ++i)
		WaitVBlank();
	g_Practice = (g_BoxPresent != BOX_MAGIC);
}

void Link_Close() { Link_Leave(); }

bool Link_IsPractice() { return g_Practice; }
u8 Link_GetStatus() { return g_Status; }
u8 Link_GetSlot() { return g_Slot; }
bool Link_IsHost() { return g_Host; }
bool Link_IsPresent(u8 slot) { return (g_Present >> slot) & 1; }
const c8* Link_GetName(u8 slot) { return g_Names[slot]; }
u8 Link_GetMinutes() { return g_Minutes; }
u8 Link_GetRoomCount() { return g_RoomCount; }
const LinkRoom* Link_GetRoom(u8 index) { return &g_RoomList[index]; }

void Link_ListRooms()
{
	Send(TX_LIST, NULL, 0);
}

void Link_Create(const c8* player, const c8* room, u8 minutes)
{
	u8 data[1 + NAME_SIZE + ROOM_NAME_SIZE];
	data[0] = minutes;
	CopyText((c8*)data + 1, (const u8*)player, NAME_SIZE);
	CopyText((c8*)data + 1 + NAME_SIZE, (const u8*)room, ROOM_NAME_SIZE);
	g_Status = LINK_JOINING;
	Send(TX_CREATE, data, sizeof(data));
	if (g_Practice)
	{
		CopyText(g_Names[0], (const u8*)player, NAME_SIZE);
		CopyText(g_Names[1], (const u8*)"ROBO A", NAME_SIZE);
		CopyText(g_Names[2], (const u8*)"ROBO B", NAME_SIZE);
		g_Slot = 0;
		g_Host = TRUE;
		g_Present = 7;
		g_Minutes = minutes;
		g_Status = LINK_LOBBY;
	}
}

void Link_Join(const c8* player, u8 id)
{
	u8 data[1 + NAME_SIZE];
	data[0] = id;
	CopyText((c8*)data + 1, (const u8*)player, NAME_SIZE);
	g_Status = LINK_JOINING;
	Send(TX_JOIN, data, sizeof(data));
}

void Link_Start()
{
	Send(TX_START, NULL, 0);
	if (g_Practice)
		g_Status = LINK_PLAYING;
}

void Link_Leave()
{
	Send(TX_LEAVE, NULL, 0);
	g_Status = LINK_OFF;
	g_Present = 0;
}

void Link_SendState(const u8* data, u8 size)
{
	Send(TX_STATE, data, size);
}

bool Link_SendMessage(const u8* data, u8 size)
{
	if (g_Practice)
		g_OnMessage(g_Slot, data, size);
	else
		Send(TX_MSG, data, size);
	return TRUE;
}

// Trata um pacote do anel. Um estado fica esperando em g_Packet.
static void Receive()
{
	u8 tail = g_BoxRxTail;
	u8 size = g_BoxRx[tail++];
	u8 type = g_BoxRx[tail++];
	u8 n = 0;
	for (u8 i = size; i; --i)
	{
		u8 b = g_BoxRx[tail++];
		if (n < sizeof(g_Packet) - 1)
			g_Packet[n++] = b;
	}
	g_Packet[n] = 0;
	g_BoxRxTail = tail;

	const u8* p = g_Packet;
	switch (type)
	{
	case RX_ROOMS:			// uma sala por pacote; a posicao 0 recomeca a lista
		if (p[0] == 0)
			g_RoomCount = 0;
		if (n > 1 && g_RoomCount < LINK_MAX_ROOMS)
		{
			LinkRoom* room = &g_RoomList[g_RoomCount++];
			room->id = p[1];
			room->players = p[2];
			room->minutes = p[3];
			CopyText(room->name, p + 4, ROOM_NAME_SIZE);
			CopyText(room->host, p + 4 + ROOM_NAME_SIZE, NAME_SIZE);
		}
		break;
	case RX_JOINED:
		g_Slot = p[0];
		g_Minutes = p[1];
		g_Host = p[2];
		g_Status = LINK_LOBBY;
		break;
	case RX_REFUSED:
		g_Status = p[0] ? LINK_VERSION : LINK_REFUSED;
		break;
	case RX_PLAYERS:
		g_Present = p[0];
		for (u8 i = 0; i < MAX_PLAYERS; ++i)
			CopyText(g_Names[i], p + 1 + i * NAME_SIZE, NAME_SIZE);
		break;
	case RX_STARTED:
		if (g_Status == LINK_LOBBY)
			g_Status = LINK_PLAYING;
		break;
	case RX_CLOSED:
		if (g_Status != LINK_OFF)
			g_Status = LINK_CLOSED;
		break;
	case RX_STATE:
		g_StateSize = n;
		break;
	case RX_MSG:
		g_OnMessage(p[0], p + 1, n - 1);
		break;
	}
}

void Link_Update()
{
	while (g_BoxRxTail != g_BoxRxHead)
	{
		if (g_StateSize && g_Status == LINK_PLAYING)
			return;					// espera ser lido
		g_StateSize = 0;
		Receive();
	}
}

const u8* Link_ReceiveState(u8* from, u8* size)
{
	if (g_Practice)
	{
		// Um estado de cada robo por passo
		if (g_Status != LINK_PLAYING || ++g_BotTurn >= MAX_PLAYERS)
		{
			g_BotTurn = 0;
			return NULL;
		}
		*from = g_BotTurn;
		*size = Bot_Think(g_BotTurn, g_Packet);
		return g_Packet;
	}
	if (g_StateRead)				// o que a chamada anterior entregou
		g_StateSize = 0;
	g_StateRead = FALSE;
	Link_Update();
	if (!g_StateSize)
		return NULL;
	g_StateRead = TRUE;
	*from = g_Packet[0];
	*size = g_StateSize - 1;
	return g_Packet + 1;
}
