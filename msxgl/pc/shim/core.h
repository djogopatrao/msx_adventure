// No PC, no lugar do core.h do MSXgl: os tipos, sem o SDCC
#pragma once
#include <stddef.h>
#include <string.h>

typedef unsigned char bool;
#define TRUE 1
#define FALSE 0
typedef signed char i8;
typedef unsigned char u8;
typedef short i16;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned char c8;

u16 Pc_Ticks();					// 60 por segundo
#define NET_TICKS()		Pc_Ticks()

#define inline static inline	// no SDCC, cada arquivo tem a sua copia
