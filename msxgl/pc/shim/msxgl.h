// No PC, no lugar do msxgl.h: o que o jogo usa do MSX. Video e som nao fazem nada.
#pragma once
#include "core.h"

#define Mem_Copy(src, dst, n)	memmove(dst, src, n)
#define Mem_Set(c, dst, n)		memset(dst, c, n)
u8   Math_GetRandom8();
void Math_SetRandomSeed8(u8 seed);

void Halt();					// espera a proxima "interrupcao"
#define DisableInterrupt()
#define EnableInterrupt()

#define COLOR_BLACK				1
#define COLOR_DARK_YELLOW		10
#define COLOR_LIGHT_YELLOW		11
#define COLOR_WHITE				15

#define VDP_G1_ADDR_NT			0x1800
#define VDP_MODE_GRAPHIC2		2
#define VDP_SPRITE_SIZE_16		2
#define VDP_EnableDisplay(on)
#define VDP_SetMode(mode)
#define VDP_SetColor(color)
#define VDP_SetSpriteFlag(flag)
#define VDP_Poke_16K(value, addr)
#define VDP_FillVRAM_16K(value, addr, size)
#define VDP_WriteVRAM_16K(src, addr, size)	((void)(src))

// As teclas sao as decisoes do robo
#define KEY_ROW(key)			((key) & 0x0F)
#define KEY_IDX(key)			((key) >> 4)
#define KEY_SHIFT				0x06
#define KEY_F1					0x56
#define KEY_ESC					0x27
#define KEY_SPACE				0x08
#define KEY_LEFT				0x48
#define KEY_UP					0x58
#define KEY_DOWN				0x68
#define KEY_RIGHT				0x78
u8 Keyboard_Read(u8 row);

#define JOY_PORT_1				0
#define JOY_INPUT_DIR_UP		0x01
#define JOY_INPUT_DIR_DOWN		0x02
#define JOY_INPUT_DIR_LEFT		0x04
#define JOY_INPUT_DIR_RIGHT		0x08
#define JOY_INPUT_TRIGGER_A		0x10
#define JOY_INPUT_TRIGGER_B		0x20
#define IS_JOY_PRESSED(s, i)	(((s) & (i)) == 0)
#define Joystick_Read(port)		((u8)0xFF)

#define g_JIFFY					Pc_Ticks()
