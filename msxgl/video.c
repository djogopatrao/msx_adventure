// MSX Adventure - VDP: telas 1 (MSX1) e 4 (MSX2), cores e copia em RAM da tabela de sprites
//
// A tela 4 usa os mesmos enderecos da tela 1 para o mapa, os tiles e os padroes dos sprites. A
// tabela de cores tem uma cor por linha de cada tile, mas o jogo continua com uma cor para cada
// 8 tiles, como na tela 1. As mascaras de R#3 e R#4 fazem os tres tercos da tela usarem a mesma
// tabela. Ganha-se o modo 2 dos sprites: 8 por linha em vez de 4.
#include "game.h"

#define SC4_SAT			0x1E00
#define SC4_SPRITE_CT	0x1C00		// 16 bytes por sprite, sempre 512 antes da SAT
#define SC4_CT			0x2000
#define SC4_COLORS		64			// 8 tiles de 8 linhas
#define SC4_R3_NORMAL	0x9F		// 2 KB em 2000h, espelhados nos tres tercos
#define SC4_R3_FLASH	0x80		// so 64 bytes, espelhados em todos os tiles

typedef struct { u8 y, x, pattern, color; } SpriteAttr;

static SpriteAttr g_Sprite[32];
static SpriteAttr g_Between[32];	// a caminho da posicao nova
static struct { u8 y, x, early; } g_Last[32];	// posicao no fim do passo anterior
static u8 g_SpriteColor[32];		// tela 4: cor que esta na VRAM (0xFF = nenhuma)
static bool g_ColorsChanged;			// alguma cor difere da que esta na VRAM
static u8 g_TileColor[32];			// tela 4: cor de cada grupo de 8 tiles
static bool g_Flashing;

static void WriteTileColors()
{
	u16 addr = SC4_CT;
	for (u8 i = 0; i < 32; ++i)
	{
		VDP_FillVRAM_16K(g_TileColor[i], addr, SC4_COLORS);
		addr += SC4_COLORS;
	}
}

static void SetScreen4()
{
	VDP_RegWrite(14, 0);			// VRAM: primeiros 16 KB
	VDP_RegWriteBak(0, (g_VDP_REGSAV[0] & 0xF1) | 0x04);
	VDP_RegWrite(3, SC4_R3_NORMAL);
	VDP_RegWrite(10, 0);
	VDP_RegWrite(4, 0);				// tiles em 0000h, espelhados nos tres tercos
	VDP_RegWrite(5, 0x3F);			// SAT em 1E00h
	VDP_RegWrite(11, 0);
}

// As rotinas do MSXgl para a tela 2 e para sprites nao caberiam no .COM
void Video_SetMode(bool title)
{
	VDP_EnableDisplay(FALSE);
	VDP_SetMode(VDP_MODE_GRAPHIC1);
	VDP_EnableDisplay(FALSE);
	VDP_RegWriteBakMask(1, 0xFC, 0x02);		// sprites de 16x16
	VDP_RegWrite(5, VDP_G1_ADDR_SAT >> 7);
	VDP_RegWrite(6, VDP_G1_ADDR_SPT >> 11);
	if (title)
	{
		VDP_RegWriteBak(0, 0x02);
		VDP_RegWrite(3, 0xFF);
		VDP_RegWrite(4, 0x03);
	}
}

void Video_InitGame()
{
	Video_SetMode(FALSE);
	VDP_SetColor(COLOR_BG);
	VDP_FillVRAM_16K(TILE_EMPTY, VDP_G1_ADDR_NT, 32 * 24);
	Data_UnpackToVRAM(g_Tiles, VDP_G1_ADDR_PT);
	Data_UnpackToVRAM(g_Sprites, VDP_G1_ADDR_SPT);
	g_Flashing = FALSE;
	g_ColorsChanged = TRUE;
	for (u8 i = 0; i < 32; ++i)
	{
		g_Sprite[i].x = g_Sprite[i].pattern = g_Sprite[i].color = 0;
		Sprite_Hide(i);
		g_Last[i].y = SPRITE_HIDE_Y;
		g_SpriteColor[i] = 0xFF;
		g_TileColor[i] = COLORS(COLOR_WHITE);
	}
	if (g_IsMSX2)
	{
		SetScreen4();
		WriteTileColors();
	}
	else
		VDP_FillVRAM_16K(COLORS(COLOR_WHITE), VDP_G1_ADDR_CT, 32);
}

// Um movimento maior que este e uma troca de lugar, sem caminho
#define MAX_MOVE		12
#define MAX_Y			192			// abaixo ficam os sprites escondidos e os valores especiais de Y

static u8 Between(u8 from, u8 to, u8 part)
{
	static const u8 third[MAX_MOVE + 1] = { 0, 0, 1, 1, 1, 2, 2, 2, 3, 3, 3, 4, 4 };
	bool back = (to < from);
	u8 d = back ? from - to : to - from;
	u8 left = third[d];				// o que falta no segundo terco
	if (part == 1)
		left = d - left;
	return back ? to + left : to - left;
}

static bool IsFar(u8 a, u8 b)
{
	u8 d = a - b;
	return d > MAX_MOVE && d < (u8)-MAX_MOVE;
}

static void MoveBetween(u8 part)
{
	const SpriteAttr* to = g_Sprite;
	SpriteAttr* spr = g_Between;
	Mem_Copy(g_Sprite, g_Between, sizeof(g_Sprite));
	for (u8 i = 0; i < 32; ++i, ++to, ++spr)
	{
		u8 y = g_Last[i].y, x = g_Last[i].x;
		if (to->y == y && to->x == x)
			continue;
		if (to->y >= MAX_Y || y >= MAX_Y || g_Last[i].early != (to->color & 0x80) || IsFar(to->y, y) || IsFar(to->x, x))
			continue;
		spr->y = Between(y, to->y, part);
		spr->x = Between(x, to->x, part);
	}
}

// Copia os sprites para a VRAM e religa a tela (Room_Show a desliga)
void Video_Flush(u8 part)
{
	const u8* table = (const u8*)g_Sprite;
	if (part < TICK_VBLANKS)
	{
		MoveBetween(part);
		table = (const u8*)g_Between;
	}
	else
		for (u8 i = 0; i < 32; ++i)
		{
			g_Last[i].y = g_Sprite[i].y;
			g_Last[i].x = g_Sprite[i].x;
			g_Last[i].early = g_Sprite[i].color & 0x80;
		}
	if (g_IsMSX2)
	{
		VDP_WriteVRAM_16K(table, SC4_SAT, sizeof(g_Sprite));
		u16 addr = SC4_SPRITE_CT;
		for (u8 i = 0; i < 32 && g_ColorsChanged; ++i)
		{
			u8 color = g_Sprite[i].color;
			if (color != g_SpriteColor[i])
			{
				g_SpriteColor[i] = color;
				VDP_FillVRAM_16K(color, addr, 16);
			}
			addr += 16;
		}
		g_ColorsChanged = FALSE;
	}
	else
		VDP_WriteVRAM_16K(table, VDP_G1_ADDR_SAT, sizeof(g_Sprite));
	VDP_EnableDisplay(TRUE);
}

void Sprite_Set(u8 layer, i16 x, i16 y, u8 pattern, u8 color)
{
	SpriteAttr* spr = &g_Sprite[layer];
	if (x < 0)
	{
		x += 32;
		color |= 0x80;		// early clock: o mesmo bit nos dois modos de sprite
	}
	spr->y = (u8)y;
	// Este valor esconderia tambem todas as camadas seguintes
	if (spr->y == (g_IsMSX2 ? 216 : 208))
		++spr->y;
	spr->x = (u8)x;
	spr->pattern = pattern << 2;
	spr->color = color;
	if (color != g_SpriteColor[layer])
		g_ColorsChanged = TRUE;
}

void Sprite_Hide(u8 layer)
{
	g_Sprite[layer].y = SPRITE_HIDE_Y;
}

void Video_SetColor(u8 tile, u8 color)
{
	u8 group = COLOR_TILES(tile);
	if (!g_IsMSX2)
	{
		VDP_Poke_16K(color, VDP_G1_ADDR_CT + group);
		return;
	}
	if (g_TileColor[group] == color && !g_Flashing)
		return;						// e nao apaga as cores de Video_SetTileColor
	g_TileColor[group] = color;
	if (g_Flashing)
	{
		g_Flashing = FALSE;
		WriteTileColors();
		VDP_RegWrite(3, SC4_R3_NORMAL);
	}
	else
		VDP_FillVRAM_16K(color, SC4_CT + ((u16)group << 6), SC4_COLORS);
}

void Video_SetTileColor(u8 tile, u8 color)
{
	if (g_IsMSX2)
		VDP_FillVRAM_16K(color, SC4_CT + (u16)tile * 8, 8);
}

void Video_FlashColor(u8 color)
{
	if (!g_IsMSX2)
	{
		VDP_FillVRAM_16K(color, VDP_G1_ADDR_CT, 32);
		return;
	}
	for (u8 i = 0; i < 32; ++i)
		g_TileColor[i] = color;
	VDP_FillVRAM_16K(color, SC4_CT, SC4_COLORS);
	g_Flashing = TRUE;
	VDP_RegWrite(3, SC4_R3_FLASH);
}
