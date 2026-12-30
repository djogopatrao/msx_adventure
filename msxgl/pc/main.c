// MSX Adventure - robos no PC: o relogio, os menus e as mensagens; cada robo e um processo
#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <strings.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include "gen/version.h"
#include "netgame.h"
#include "network/net_party.h"

PcOptions g_Pc = { .minutes = 5, .level = 2, .speed = 1 };
bool g_PcNoWait;
c8 g_MyName[NAME_SIZE];
volatile u8 g_VBlank;
bool g_IsMSX2, g_Is50Hz;
static volatile sig_atomic_t g_Stop;
static double g_Zero;
static u32 g_Last;
static char g_Say[128];			// o que falta "digitar"
extern const u8 g_RawLayouts[][MAP_W * MAP_H];

//-----------------------------------------------------------------------------
// Relogio e acaso

static double Now()
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec + t.tv_nsec / 1e9;
}

static u32 Ticks() { return (u32)((Now() - g_Zero) * 60 * g_Pc.speed); }

u16 Pc_Ticks() { return (u16)Ticks(); }

static void Leave()
{
	Link_Close();				// avisa os outros
	exit(0);
}

void Halt()
{
	if (g_PcNoWait)
	{
		++g_VBlank;
		return;
	}
	if (g_Stop)
		Leave();
	while (Ticks() == g_Last)
	{
		double left = g_Zero + (g_Last + 1) / (60 * g_Pc.speed) - Now();
		if (left > 0)
			usleep((useconds_t)(left * 1e6) + 20);
	}
	u32 now = Ticks();
	g_VBlank += (u8)(now - g_Last);
	g_Last = now;
}

u8 Math_GetRandom8() { return (u8)(rand() >> 8); }
void Math_SetRandomSeed8(u8 seed) { (void)seed; }

//-----------------------------------------------------------------------------
// O que um PC nao tem

bool System_Init() { return TRUE; }
void System_InstallHook() {}
void System_Exit() {}
void Sound_Init() {}
void Sound_SetLoop(bool loop) { (void)loop; }
void Sound_PlaySong(u8 song) { (void)song; }
void Sound_PlayEffect(u8 sfx, u8 channel) { (void)sfx; (void)channel; }
void Video_InitGame() {}
void Video_SetMode(bool title) { (void)title; }
void Video_Flush(u8 part) { (void)part; }
void Video_SetColor(u8 tile, u8 color) { (void)tile; (void)color; }
void Video_FlashColor(u8 color) { (void)color; }
void Sprite_Set(u8 layer, i16 x, i16 y, u8 pattern, u8 color) { (void)layer; (void)x; (void)y; (void)pattern; (void)color; }
void Sprite_Hide(u8 layer) { (void)layer; }
u8 Menu_Main() { return MENU_QUIT; }

void Data_UnpackToRAM(const u8* src, void* dst)
{
	for (int i = 0; i < NUM_LEVELS; ++i)
	{
		if (src == (const u8*)g_RoomData[i])
			memcpy(dst, src, sizeof(g_RoomData[i]));
		if (src == (const u8*)g_ObjectData[i])
			memcpy(dst, src, sizeof(g_ObjectData[i]));
	}
	for (int i = 0; i < 26; ++i)
		if (src == g_Layouts[i])
			memcpy(dst, g_RawLayouts[i], MAP_W * MAP_H);
}

u8 Keyboard_Read(u8 row) { return row == KEY_ROW(KEY_UP) ? Brain_Keys() : 0xFF; }

//-----------------------------------------------------------------------------
// Painel: no terminal

static u8 g_Score[MAX_PLAYERS][SCORE_MAX];

static void Print(const char* text)
{
	if (!g_Pc.verbose)
		return;
	printf("%02d:%02d  %s\n", g_TimeLeft / 60, g_TimeLeft % 60, text);
	fflush(stdout);
}

void Panel_Init() { memset(g_Score, 0, sizeof(g_Score)); }
void Panel_AddText(const c8* text)		// sem as mudancas de cor
{
	char line[100];
	int n = 0;
	for (; *text && n < (int)sizeof(line) - 1; ++text)
		if (*text >= ' ')
			line[n++] = *text;
	line[n] = 0;
	Print(line);
}
void Panel_ShowInput(const c8* text) { (void)text; }

void Panel_AddEvent(u8 event, u8 a, u8 b)
{
	static const char* const dragon[NUM_DRAGONS] = { "YELLOW", "GREEN", "RED" };
	static const char* const medal[MEDAL_COUNT] = { "FREE RIDE", "OUTSOURCED", "MAGNET", "SLAYER" };
	static const char* const text[EV_COUNT] =
	{
		"\1 KILLED BY \2", "\1 EATEN BY \3 DRAGON", "\1 GOT THE TROPHY", "\1 SCORES!", "\1 KILLED \3 DRAGON",
		"\1 LOST ITEM TO \2", "\1 OPENED \2'S GATE", "\3 DRAGON RESPAWNED", "\1 LEFT", "\1 IS BACK", "DRAGONS HUNT TOGETHER",
		"\1 TAKES A FREE RIDE!", "\4 MEDAL FOR \1!",
	};
	char line[100];
	int n = 0;
	for (const char* c = text[event]; *c; ++c)
	{
		char one[2] = { *c, 0 };
		n += snprintf(line + n, sizeof(line) - n, "%s", *c == 1 ? (const char*)Net_GetName(a) : *c == 2 ? (const char*)Net_GetName(b) : *c == 3 ? dragon[b] : *c == 4 ? medal[b] : one);
	}
	Print(line);
	Brain_OnEvent(event, a, b);
}

static void ShowScore()
{
	char line[120];
	int n = 0;
	for (int s = 0; s < MAX_PLAYERS; ++s)
		if (g_Players[s].flags & PF_PRESENT)
			n += snprintf(line + n, sizeof(line) - n, "   %s T%d M%d K%d D%d", (const char*)Net_GetName(s),
				g_Players[s].score[SCORE_TROPHY], g_Players[s].score[SCORE_MEDAL], g_Players[s].score[SCORE_KILL], g_Players[s].score[SCORE_DRAGON]);
	if (n)
		Print(line);
}

void Panel_Update()
{
	bool changed = FALSE;
	for (int s = 0; s < MAX_PLAYERS; ++s)
	{
		changed |= memcmp(g_Score[s], g_Players[s].score, SCORE_MAX) != 0;
		memcpy(g_Score[s], g_Players[s].score, SCORE_MAX);
	}
	if (changed)
		ShowScore();
}

//-----------------------------------------------------------------------------
// Conversa: digitada como num MSX

void Pc_Say(const char* text)
{
	if (!g_Say[0])
		snprintf(g_Say, sizeof(g_Say), "\t%s\r", text);
}

u8 Key_Get()
{
	u8 key = g_Say[0];
	if (key)
		memmove(g_Say, g_Say + 1, strlen(g_Say));
	return key;
}
void Key_Clear() {}

//-----------------------------------------------------------------------------
// Menus

static void Wait(int ticks)
{
	while (ticks-- > 0)
	{
		Halt();
		Link_Update();
	}
}

static void Tell(const char* format, const char* what)
{
	if (g_Pc.verbose)
	{
		printf(format, what);
		fflush(stdout);
	}
}

static int Count()
{
	int n = 0;
	for (int s = 0; s < MAX_PLAYERS; ++s)
		n += NetParty_IsPlaying(s);
	return n;
}

static bool Host()
{
	Link_Create(g_MyName, (const c8*)g_Pc.room, g_Pc.minutes);
	if (Link_GetStatus() != LINK_LOBBY)
		return FALSE;
	if (g_Pc.verbose)
		printf("Room %s is open: %d player(s) needed to start. On the MSX: JOIN ROOM.\n", g_Pc.room, g_Pc.players);
	int seen = 0;
	while (Count() < g_Pc.players)
	{
		Wait(6);
		for (int s = 1; s < MAX_PLAYERS; ++s)
			if (NetParty_IsPlaying(s) && !(seen >> s & 1))
				Tell("%s entered.\n", (const char*)NetParty_GetName(s));
		seen = 0;
		for (int s = 1; s < MAX_PLAYERS; ++s)
			seen |= NetParty_IsPlaying(s) << s;
	}
	Wait(90);
	if (Count() < g_Pc.players)
		return FALSE;
	Link_Start();
	return Link_GetStatus() == LINK_PLAYING;
}

static bool Join()
{
	static double hint;
	if (!hint)
	{
		hint = Now() + 10;
		Tell("Looking for a room%s...\n", "");
	}
	for (int i = 0; i < NetParty_GetRoomCount(); ++i)
	{
		const NetParty_Room* r = NetParty_GetRoom(i);
		// Com outra versao, tenta assim mesmo: quem confere e o dono da sala
		if ((r->Refusal != NETPARTY_REASON_NONE && r->Refusal != NETPARTY_REASON_VERSION) || (g_Pc.room && strcasecmp(g_Pc.room, (const char*)r->Name)))
			continue;
		char name[NETPARTY_ROOM_SIZE];
		strcpy(name, (const char*)r->Name);
		Link_Join(g_MyName, i);
		while (Link_GetStatus() == LINK_JOINING)
			Wait(1);
		if (Link_GetStatus() == LINK_VERSION)
		{
			static bool told;
			if (!told)
				Tell("Room %s has another version of the game. These bots are version " GAME_VERSION ".\n", name);
			told = TRUE;
			continue;
		}
		if (Link_GetStatus() != LINK_LOBBY && Link_GetStatus() != LINK_PLAYING)
			return FALSE;
		hint = 1e18;
		Tell("In room %s. Now start the match on the host.\n", name);
		while (Link_GetStatus() == LINK_LOBBY)
			Wait(1);
		return Link_GetStatus() == LINK_PLAYING;
	}
	if (Now() > hint)
	{
		hint = 1e18;
		if (g_Pc.verbose)
			printf("No room yet. If the MSX already created one, the firewall of this PC may be in the way. Either\n"
				"  - give the address of the MSX: --msx 192.168.x.y\n"
				"  - or open the ports: sudo ufw allow proto udp from <your network>/24 to any port %d:%d\n", g_PcPort, g_PcPort + PC_PORTS - 1);
		fflush(stdout);
	}
	return FALSE;
}

void Menu_ShowConnecting() {}

bool Menu_Network()
{
	static bool played;
	if (played && g_Pc.once)
		return FALSE;
	if (Link_IsPractice())
	{
		fprintf(stderr, "Could not open the UDP ports %d to %d.\n", g_PcPort + 1, g_PcPort + PC_PORTS - 1);
		return FALSE;
	}
	Wait(30);
	while (!(g_Pc.host ? Host() : Join()))
	{
		Link_Leave();
		Wait(30);
	}
	Tell("Match started.%s\n", "");
	Brain_Start();
	return played = TRUE;
}

void Menu_Results()
{
	Print(g_MatchOver ? "TIME IS UP!" : "THE MATCH WAS INTERRUPTED");
	ShowScore();
	Wait(60);
}

//-----------------------------------------------------------------------------
static void OnSignal(int signal) { (void)signal; g_Stop = 1; }

static const char g_Help[] =
	"Bots for the network game of MSX Adventure, version " GAME_VERSION ".\n\n"
	"  advbots [options]            the bots enter the room that an MSX created\n"
	"  advbots --host [options]     the PC creates the room, and the MSX enters it\n\n"
	"  --bots N       1 or 2 (default: 2; with --host: 1, the host itself)\n"
	"  --level N      1 easy, 2 normal, 3 hard (default 2)\n"
	"  --msx ADDRESS  talk straight to this MSX: needed if the firewall blocks the discovery\n"
	"  --room NAME    room to create, or the only one to enter\n"
	"  --minutes N    --host: length of the match (default 5)\n"
	"  --players N    --host: start with this many players (default: the bots and one more)\n"
	"  --names A,B    names of the bots\n"
	"  --once         end after one match\n"
	"  --speed X, --seed N, --debug    for tests\n\nCtrl+C ends.\n";

static const char* Value(int argc, char** argv, int* i)
{
	if (*i + 1 >= argc)
	{
		fprintf(stderr, "%s needs a value.\n", argv[*i]);
		exit(2);
	}
	return argv[++*i];
}

int main(int argc, char** argv)
{
	int bots = 0, seed = (int)time(NULL);
	char names[64] = "ROBBY,MARVIN";
	for (int i = 1; i < argc; ++i)
	{
		const char* a = argv[i];
		if (!strcmp(a, "--host"))			g_Pc.host = 1;
		else if (!strcmp(a, "--once"))		g_Pc.once = 1;
		else if (!strcmp(a, "--debug"))		g_Pc.debug = 1;
		else if (!strcmp(a, "--bots"))		bots = atoi(Value(argc, argv, &i));
		else if (!strcmp(a, "--level"))		g_Pc.level = atoi(Value(argc, argv, &i));
		else if (!strcmp(a, "--room"))		g_Pc.room = Value(argc, argv, &i);
		else if (!strcmp(a, "--minutes"))	g_Pc.minutes = atoi(Value(argc, argv, &i));
		else if (!strcmp(a, "--players"))	g_Pc.players = atoi(Value(argc, argv, &i));
		else if (!strcmp(a, "--names"))		snprintf(names, sizeof(names), "%s", Value(argc, argv, &i));
		else if (!strcmp(a, "--speed"))		g_Pc.speed = atof(Value(argc, argv, &i));
		else if (!strcmp(a, "--seed"))		seed = atoi(Value(argc, argv, &i));
		else if (!strcmp(a, "--msx") && g_Pc.msxs < 4)
		{
			struct in_addr ip;
			g_Pc.msx[g_Pc.msxs++] = Value(argc, argv, &i);
			if (!inet_aton(argv[i], &ip))
			{
				fprintf(stderr, "%s is not an address like 192.168.0.10.\n", argv[i]);
				return 2;
			}
		}
		else
		{
			fputs(g_Help, strcmp(a, "--help") && strcmp(a, "-h") ? stderr : stdout);
			return strcmp(a, "--help") && strcmp(a, "-h") ? 2 : 0;
		}
	}
	if (!bots)
		bots = g_Pc.host ? 1 : 2;
	if (!g_Pc.players)
		g_Pc.players = bots + 1;
	if (bots < 1 || bots > 3 - !g_Pc.host || g_Pc.level < 1 || g_Pc.level > 3 || g_Pc.minutes < 1 || g_Pc.minutes > 60
		|| g_Pc.players < bots || g_Pc.players > MAX_PLAYERS || g_Pc.speed <= 0)
	{
		fputs(g_Help, stderr);
		return 2;
	}
	if (g_Pc.host && !g_Pc.room)
		g_Pc.room = "PC";

	struct sigaction act = { .sa_handler = OnSignal };		// sem SA_RESTART: o wait() abaixo tem de voltar
	sigaction(SIGINT, &act, NULL);
	sigaction(SIGTERM, &act, NULL);
	pid_t children[3] = { 0 };
	char* list = names;
	for (int i = 0; i < bots; ++i)
	{
		const char* name = strsep(&list, ",");
		pid_t pid = fork();
		if (pid)
		{
			children[i] = pid;
			continue;
		}
		prctl(PR_SET_PDEATHSIG, SIGTERM);
		snprintf((char*)g_MyName, NAME_SIZE - 1, "%s%.0d", name && *name ? name : "BOT", name && *name ? 0 : i + 1);
		for (c8* c = g_MyName; *c; ++c)
			*c = toupper(*c);
		g_Pc.verbose = (i == 0);
		if (i && g_Pc.host)
			g_Pc.host = 0;				// os outros entram na sala do primeiro
		srand(seed * 31 + i * 7919);
		g_Zero = Now() - i * .13;
		g_Last = Ticks();
		g_Net.Seed = (u16)rand();
		Net_Main();
		exit(0);
	}
	while (wait(NULL) > 0 || errno == EINTR)
		if (g_Stop)
			for (int i = 0; i < bots; ++i)
				kill(children[i], SIGTERM);
	if (g_Stop)
		puts("Bye.");
	return 0;
}
