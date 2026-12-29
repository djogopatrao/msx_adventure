// MSX Adventure - o que muda entre o cartucho e o MSX-DOS: leitura do BIOS, interrupcao e saida
#include "game.h"
#include "bios.h"
#include "bios_var.h"

bool g_IsMSX2;
bool g_Is50Hz;

#if (ADV_DOS)

static u8 g_OldHook[5];			// H.TIMI de antes (o DOS desliga o motor do drive por ele)
static u8 g_OldClick;
static u8 g_OldMode;

// No DOS a pagina 0 e RAM: le o BIOS pelo RDSLT
static u8 ReadBIOS(u8 slot, u16 addr) __naked
{
	slot;	// A
	addr;	// DE
__asm
	ex		de, hl
	push	ix
	push	iy
	call	0x000C
	ei
	pop		iy
	pop		ix
	ret
__endasm;
}

// CALSLT para uma rotina do BIOS, com A; devolve o A dela
static u8 CallBIOS(u8 a, u16 addr) __naked
{
	a;		// A
	addr;	// DE
__asm
	push	ix
	push	iy
	push	de
	pop		ix
	ld		iy, (0xFCC0)		// IYh = slot do BIOS (EXPTBL)
	call	0x001C
	ei
	pop		iy
	pop		ix
	ret
__endasm;
}

static void Print(const c8* text) __naked
{
	text;	// HL
__asm
	push	ix
	push	iy
	ex		de, hl
	ld		c, #9
	call	5
	pop		iy
	pop		ix
	ret
__endasm;
}

#define BIOS_BYTE(a)	ReadBIOS(g_EXPTBL[0], a)

#else

#define BIOS_BYTE(a)	Peek(a)

static u8 CallBIOS(u8 a, u16 addr) __naked
{
	a;		// A
	addr;	// DE
__asm
	push	ix
	ld		hl, #00001$
	push	hl
	push	de
	ret
00001$:
	pop		ix
	ei
	ret
__endasm;
}

#endif

//-----------------------------------------------------------------------------
// Turbo: CHGCPU no turbo R (e em placas que imitam a rotina dele), 8,06 MHz no SM-X e parentes, ou a
// porta dos Panasonic MSX2+

#define CHGCPU			0x0180
#define GETCPU			0x0183
#define CPU_LED			0x80
#define CPU_R800_ROM	1			// o modo DRAM usaria memoria que o DOS pode ter em uso
#define ID_PANASONIC	8
#define ID_OCM			212			// 1chipMSX, SM-X: tem tambem a porta do Panasonic
#define OCM_NORMAL		3			// comandos: 3,58 MHz; 4 a 10: velocidades 1 a 7, e as liga
#define OCM_FASTEST		10			// 8,06 MHz

__sfr __at 0x40 g_SwitchedID;		// le o complemento
__sfr __at 0x41 g_SwitchedTurbo;	// bit 0: 0 = ligado; bit 2: 0 = existe
__sfr __at 0x42 g_SwitchedDIP;		// OCM, bit 0: 1 = velocidade 1 a 7 ligada
__sfr __at 0x47 g_SwitchedLevel;	// OCM, bits 0-2: qual delas

enum { TURBO_NONE = 0, TURBO_BIOS, TURBO_PORT, TURBO_OCM };
static u8 g_Turbo;					// o que foi ligado aqui, para desligar na saida
static u8 g_OldLevel;				// OCM: velocidade escolhida antes
static bool g_WasPanasonic;			// OCM: estava em 5,37 MHz

static void TurboOn()
{
	g_Turbo = TURBO_NONE;
	if (!g_IsMSX2)					// o VDP do MSX1 perderia dados
		return;
	if (BIOS_BYTE(CHGCPU) == 0xC3)
	{
		u8 cpu = (BIOS_BYTE(GETCPU) == 0xC3) ? CallBIOS(0, GETCPU) : 0;
		if (cpu == 0)			// senao ja esta ligado
		{
			CallBIOS(CPU_LED | CPU_R800_ROM, CHGCPU);
			g_Turbo = TURBO_BIOS;
		}
		return;
	}
	u8 id = ~g_SwitchedID;
	g_SwitchedID = ID_PANASONIC;
	u8 state = ((u8)~g_SwitchedID == ID_PANASONIC) ? g_SwitchedTurbo & 0x05 : 0xFF;
	g_SwitchedID = ID_OCM;
	bool fast = FALSE;
	if ((u8)~g_SwitchedID == ID_OCM)
	{
		fast = g_SwitchedDIP & 1;	// escolhida pelo usuario: fica
		if (!fast)
		{
			g_OldLevel = g_SwitchedLevel & 7;
			g_WasPanasonic = (state == 0);
			g_SwitchedTurbo = OCM_FASTEST;
			fast = g_SwitchedDIP & 1;
			if (fast)
				g_Turbo = TURBO_OCM;
		}
	}
	if (!fast && state == 0x01)
	{
		g_SwitchedID = ID_PANASONIC;
		g_SwitchedTurbo = 0;
		g_Turbo = TURBO_PORT;
	}
	g_SwitchedID = id;
}

#if (ADV_DOS)
static void TurboOff()
{
	if (g_Turbo == TURBO_BIOS)
		CallBIOS(CPU_LED, CHGCPU);
	else if (g_Turbo != TURBO_NONE)
	{
		u8 id = ~g_SwitchedID;
		bool slow = TRUE;
		if (g_Turbo == TURBO_OCM)
		{
			g_SwitchedID = ID_OCM;
			if (g_OldLevel)
				g_SwitchedTurbo = OCM_NORMAL + g_OldLevel;
			g_SwitchedTurbo = OCM_NORMAL;
			slow = !g_WasPanasonic;
		}
		g_SwitchedID = ID_PANASONIC;
		g_SwitchedTurbo = slow;
		g_SwitchedID = id;
	}
}
#endif

// Devolve FALSE se nao da para rodar
bool System_Init()
{
	g_IsMSX2 = (BIOS_BYTE(0x002D) != 0);
	g_Is50Hz = (BIOS_BYTE(0x002B) & 0x80) != 0;
#if (ADV_DOS)
	if (Peek16(0x0006) < ADV_TPA_MIN)
	{
		Print("Not enough memory: remove resident programs.\r\n$");
		return FALSE;
	}
	g_OldClick = g_CLIKSW;
	g_OldMode = Peek(M_SCRMOD) ? 1 : 0;
#endif
	BIOS_SetKeyClick(FALSE);
	TurboOn();
	return TRUE;
}

void System_InstallHook()
{
	u8* hook = (u8*)H_TIMI;
	DisableInterrupt();
#if (ADV_DOS)
	for (u8 i = 0; i < 5; ++i)
		g_OldHook[i] = hook[i];
	Sound_SetNextHook(g_OldHook);
#endif
	hook[0] = 0xC3;
	*(u16*)(hook + 1) = (u16)Sound_Hook;
	EnableInterrupt();
}

#if (ADV_DOS)
// Deixa a maquina como o DOS a entregou
void System_Exit()
{
	u8* hook = (u8*)H_TIMI;
	DisableInterrupt();
	for (u8 i = 0; i < 5; ++i)
		hook[i] = g_OldHook[i];
	EnableInterrupt();
	Sound_Silence();
	TurboOff();
	g_CLIKSW = g_OldClick;
	CallBIOS(g_OldMode, 0x005F);	// CHGMOD: a tela de texto de antes, com a mesma largura
	CallBIOS(0, 0x0156);		// KILBUF: joga fora o que foi teclado no jogo
}
#endif
