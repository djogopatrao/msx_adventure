// MSX Adventure - musica e efeitos (Arkos Tracker, AKM)
#include "game.h"
#include "arkos/akm_player.h"

#if (ADV_DOS)
// No DOS, durante o H.TIMI a pagina 0 e o BIOS, e a pagina 1 pode ser a ROM da rede. Por isso
// tudo o que a interrupcao usa (este arquivo, o player e as musicas) fica acima de 8000h.
#pragma codeseg HIMEM
#pragma constseg HIMEM
#include "arkos/akm_player.c"
#endif

volatile u8 g_VBlank;

static bool g_SongLoop;
static u16  g_SongLeft;		// ticks ate o fim da musica (0 = sem fim)
static bool g_Skip60Hz;
static u8   g_SkipCount;

void Sound_Init()
{
	g_VBlank = 0;
	g_Skip60Hz = !g_Is50Hz;
	g_SkipCount = 6;
	g_SongLoop = TRUE;
	g_SongLeft = 0;
	AKM_InitSFX(g_Effects);
	AKM_Play(SONG_SILENCE, g_Music);
}

// As musicas foram feitas para 50 Hz: em 60 Hz, como no msxbas2rom, pula uma a cada seis
// interrupcoes. O player nao avisa quando a musica termina, entao sem repeticao (PLYLOOP 0)
// contamos os ticks.
static void Sound_Update()
{
	if (g_Skip60Hz && (--g_SkipCount == 0))
	{
		g_SkipCount = 6;
		return;
	}
	if (g_SongLeft && (--g_SongLeft == 0))
		AKM_Play(SONG_SILENCE, g_Music);
	AKM_Update();
}

#if (ADV_DOS)

u8 g_NextHook[5];

void Sound_SetNextHook(const u8* hook)
{
	for (u8 i = 0; i < 5; ++i)
		g_NextHook[i] = hook[i];
}

void Sound_OnVBlank()
{
	++g_VBlank;
	Sound_Update();
}

// O BIOS ja guardou os registradores; A tem o S#0, que o proximo gancho espera
void Sound_Hook() __naked
{
__asm
	push	af
	call	_Sound_OnVBlank
	pop		af
	jp		_g_NextHook
__endasm;
}

// So depois de tirar a interrupcao
void Sound_Silence()
{
	AKM_Stop();
}

#else

void Sound_Hook()
{
	++g_VBlank;
	Sound_Update();
}

#endif

void Sound_SetLoop(bool loop)
{
	g_SongLoop = loop;
}

void Sound_PlaySong(u8 song)
{
	DisableInterrupt();
	AKM_Play(song, g_Music);
	g_SongLeft = g_SongLoop ? 0 : g_SongLength[song] + 1;
	EnableInterrupt();
}

void Sound_PlayEffect(u8 sfx, u8 channel)
{
	DisableInterrupt();
	AKM_PlaySFX(sfx, channel, 0);
	EnableInterrupt();
}
