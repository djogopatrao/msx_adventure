// MSX Adventure - partida em rede: painel da direita (tempo, placar, acontecimentos e conversa)
#include "netgame.h"

#include "gen/smallfont.h"

// As letras do painel tem 4x7 pontos: duas em cada tile. Cada lugar do painel tem um tile so seu,
// e escrever e desenhar o tile. As salas da fase da rede nao usam os tiles das letras nem os do logotipo.
#define PANEL_X			21
#define PANEL_COLS		11			// tiles
#define PANEL_CHARS		(PANEL_COLS * 2)
#define HEAD_Y			2
#define PLAYER_Y		3
#define SCORE_CHAR		8			// na linha do jogador, depois do nome
#define LOG_Y			8
#define LOG_ROWS		13
#define INPUT_Y			22

#define NT(x, y)		(VDP_G1_ADDR_NT + (y) * 32 + (x))
#define TILE_LINE		17

static u8 g_RowTile[MAP_H];			// primeiro tile de cada linha
static u16 g_ShownTime;
#define SHOWN_SIZE		(SCORE_MAX + 1)	// placar e segundos ate renascer
static u8 g_Shown[MAX_PLAYERS * SHOWN_SIZE];

//-----------------------------------------------------------------------------
static void PutNumber(c8* text, u8 value)
{
	value %= 100;
	text[0] = '0' + value / 10;
	text[1] = '0' + value % 10;
}

void Text_SetLogoColors()
{
	u8 tile = 0;
	do
	{
		if (tile < TILE_WALL || tile >= 160 || tile == 144)
			Video_SetColor(tile, COLORS(COLOR_BLACK));
		tile += 8;
	}
	while (tile);
}

void Text_SetColors()
{
	Text_SetLogoColors();
	Video_SetColor(TILE_MARK(0), COLORS(COLOR_DARK_YELLOW));
	Video_SetColor(TILE_MARK(1), COLORS(COLOR_WHITE));
}

void Text_LoadMarks()
{
	static const u8 mark[8] = { 0x00, 0x7C, 0x7C, 0x7C, 0x7C, 0x7C, 0x00, 0x00 };
	for (u8 s = 0; s < MAX_PLAYERS; ++s)
		VDP_WriteVRAM_16K(mark, VDP_G1_ADDR_PT + (u16)TILE_MARK(s) * 8, 8);
}

//-----------------------------------------------------------------------------
// Letras pequenas

// O proximo tile livre: fora a linha, o vazio, as paredes, o quadro das conquistas e as marcas
static u8 NextTile(u8 tile)
{
	++tile;
	if (tile == TILE_LINE || tile == TILE_EMPTY)
		++tile;
	else if (tile == TILE_WALL)
		tile = 144;
	else if (tile == 152)
		tile = 160;
	else if (tile == TILE_LOGO)
		tile = TILE_LOGO + 17;
	return tile;
}

// Escreve em count tiles seguidos; o que falta do texto fica em branco. As duas letras de um tile
// tem a mesma cor: a do nome, porque ao lado de um nome so ha espaco ou pontuacao.
static void Draw(u8 tile, const c8* text, u8 count)
{
	u8 line[8];
	line[7] = 0;
	u8 color = COLOR_BLACK;
	do
	{
		u16 glyph[2];
		u8 ink = COLOR_BLACK;
		for (u8 i = 0; i < 2; ++i)
		{
			u8 c = *text;
			while (c && c < ' ')
			{
				color = c;
				c = *++text;
			}
			if (c)
				++text;
			else
				c = ' ';
			if (c != ' ' && color != COLOR_BLACK)
				ink = color;
			if (c >= 96)
				c -= 32;			// so ha maiusculas
			glyph[i] = g_SmallFont[c - ' '];
		}
		u16 a = glyph[0], b = glyph[1];
		u8* row = line;
		for (u8 i = 0; i < 5; ++i)
		{
			u8 v = (((u8)a & 7) << 5) | (((u8)b & 7) << 1);
			*row++ = v;
			if (i & 1)
				*row++ = v;
			a >>= 3;
			b >>= 3;
		}
		VDP_WriteVRAM_16K(line, VDP_G1_ADDR_PT + (u16)tile * 8, 8);
		Video_SetTileColor(tile, COLORS(ink));
		tile = NextTile(tile);
	}
	while (--count);
}

// Os menus usam as mesmas letras. Cada lugar ganha um tile na primeira vez em que algo e escrito nele.
static u8 g_LastTile;

void Text_Start()
{
	g_LastTile = 0;
	VDP_FillVRAM_16K(TILE_EMPTY, VDP_G1_ADDR_NT, 32 * 24);
}

void Text_Fill(u8 x, u8 y, const c8* text, u8 width)
{
	u16 nt = NT(x, y);
	do
	{
		u8 tile = VDP_Peek_16K(nt);
		if (tile == TILE_EMPTY)
		{
			g_LastTile = tile = NextTile(g_LastTile);
			VDP_Poke_16K(tile, nt);
		}
		Draw(tile, text, 1);
		if (*text && *++text)
			++text;
		++nt;
	}
	while (--width);
}

void Text_Print(u8 x, u8 y, const c8* text)
{
	u8 len = 1;
	while (text[len])
		++len;
	Text_Fill(x, y, text, (len + 1) >> 1);
}

void Text_PrintNumber(u8 x, u8 y, u8 value)
{
	c8 text[3];
	PutNumber(text, value);
	text[2] = 0;
	Text_Print(x, y, text);
}

// Poe na linha y, de x ate a borda, os tiles a partir de tile
static u8 PlaceRow(u8 x, u8 y, u8 tile)
{
	u16 nt = NT(x, y);
	g_RowTile[y] = tile;
	for (; x < 32; ++x)
	{
		VDP_Poke_16K(tile, nt++);
		tile = NextTile(tile);
	}
	return tile;
}

//-----------------------------------------------------------------------------
// Acrescenta um texto, quebrado entre as palavras
void Panel_AddText(const c8* text)
{
	u8 color = COLOR_BLACK;
	while (*text)
	{
		c8 row[PANEL_CHARS + 10];	// com as mudancas de cor
		u8 len = 1, width = 0, cut = 0, cutColor = color;
		row[0] = color;
		const c8* p = text;
		while (*p && (width < PANEL_CHARS || *p < ' '))
		{
			c8 c = *p++;
			row[len++] = c;
			if (c < ' ')
				color = c;
			else
				++width;
			if (*p == ' ' || *p == 0)
			{
				cut = len;
				text = p;
				cutColor = color;
			}
		}
		if (cut == 0)				// palavra maior que a linha
		{
			cut = len;
			text = p;
			cutColor = color;
		}
		row[cut] = 0;
		color = cutColor;
		while (*text == ' ')
			++text;
		// Os tiles da linha de cima passam para a de baixo
		u8 tile = g_RowTile[LOG_Y];
		Draw(tile, row, PANEL_COLS);
		for (u8 y = LOG_Y; y < LOG_Y + LOG_ROWS - 1; ++y)
			PlaceRow(PANEL_X, y, g_RowTile[y + 1]);
		PlaceRow(PANEL_X, LOG_Y + LOG_ROWS - 1, tile);
	}
}

// 1 = jogador a, 2 = jogador b, 3 = dragao b, 4 = medalha b
static const c8* const g_EventText[EV_COUNT] =
{
	"\1 KILLED BY \2",
	"\1 EATEN BY \3",
	"\1 GOT THE TROPHY",
	"\1 SCORES!",
	"\1 KILLED \3",
	"\1 LOST ITEM TO \2",
	"\1 OPENED \2'S GATE",
	"\3 RESPAWNED",
	"\1 LEFT",
	"\1 IS BACK",
	"DRAGONS HUNT TOGETHER",
	"\1 TAKES A FREE RIDE!",
	"\4 MEDAL FOR \1!",
};
// Os dragoes e, depois deles, as medalhas
static const c8* const g_ThingName[NUM_DRAGONS + MEDAL_COUNT] = { "YELLOW DRAGON", "GREEN DRAGON", "RED DRAGON", "FREE RIDE", "OUTSOURCED", "MAGNET", "SLAYER" };
static const u8 g_ThingColor[NUM_DRAGONS + MEDAL_COUNT] = { COLOR_DARK_YELLOW, COLOR_DARK_GREEN, COLOR_MEDIUM_RED, COLOR_MEDIUM_RED, COLOR_MEDIUM_RED, COLOR_MEDIUM_RED, COLOR_MEDIUM_RED };

void Panel_AddEvent(u8 event, u8 a, u8 b)
{
	c8 text[48];
	u8 n = 0;
	const c8* src = g_EventText[event];
	c8 c;
	while ((c = *src++) != 0)
	{
		const c8* name;
		if (c == 3 || c == 4)
		{
			u8 i = (c == 4) ? NUM_DRAGONS + b : b;
			name = g_ThingName[i];
			text[n++] = g_ThingColor[i];
		}
		else if (c < 3)
		{
			u8 s = (c == 1) ? a : b;
			name = Net_GetName(s);
			text[n++] = g_PlayerColor[s];
		}
		else
		{
			text[n++] = c;
			continue;
		}
		while (*name)
			text[n++] = *name++;
		text[n++] = COLOR_BLACK;
	}
	text[n] = 0;
	Panel_AddText(text);
}

// Linha de digitacao; CHAT_MAX cabe nas duas linhas. NULL apaga
void Panel_ShowInput(const c8* text)
{
	c8 line[PANEL_CHARS * 2 + 1];
	u8 n = 0;
	if (text)
	{
		while (*text)
			line[n++] = *text++;
		line[n++] = '_';
	}
	line[n] = 0;
	Draw(g_RowTile[INPUT_Y], line, PANEL_COLS * 2);
}

// Contagens sobre o jogo, em sprites
#define COUNT_LAYER		13			// 13, 21, 22 e 24 nao se usam na rede
#define BACK_LAYER		21
#define COUNT_LAYER2	24			// o 1 do 10, e os segundos ate renascer
#define COUNT_X			74			// no meio da sala, abaixo da parede
#define COUNT_Y			24
#define BACK_Y			64

//-----------------------------------------------------------------------------
void Panel_Init()
{
	Text_SetColors();
	u8 tile = 1;
	for (u8 y = 0; y < MAP_H; ++y)
	{
		VDP_FillVRAM_16K(TILE_EMPTY, NT(MAP_W, y), PANEL_W);
		u8 x = PANEL_X;
		if (y == 0)
			x = PANEL_X + 6;		// a direita, 5 tiles
		else if (y == HEAD_Y)
			x = PANEL_X + 5;
		else if (y >= PLAYER_Y && y < PLAYER_Y + MAX_PLAYERS)
			++x;
		else if (y < LOG_Y || y == LOG_Y + LOG_ROWS)
			continue;
		u8 first = tile;
		tile = PlaceRow(x, y, tile);
		Draw(first, "", 32 - x);
	}
	Draw(g_RowTile[HEAD_Y], "  TR M KI DR", 6);
	VDP_FillVRAM_16K(TILE_LINE, NT(PANEL_X, LOG_Y - 1), PANEL_COLS);
	VDP_FillVRAM_16K(TILE_LINE, NT(PANEL_X, INPUT_Y - 1), PANEL_COLS);
	g_ShownTime = 0xFFFF;
	Mem_Set(0xFF, g_Shown, sizeof(g_Shown));
}

void Panel_Update()
{
	if (g_TimeLeft != g_ShownTime)
	{
		c8 time[11];
		Mem_Copy("TIME 00:00", time, 11);
		g_ShownTime = g_TimeLeft;
		PutNumber(time + 5, (u8)(g_TimeLeft / 60));
		PutNumber(time + 8, (u8)(g_TimeLeft % 60));
		Draw(g_RowTile[0], time, 5);
	}
	// A cada passo: trocar de sala esconde algumas destas camadas
	u8 slot = Link_GetSlot();
	const Player* me = &g_Players[slot];
	u8 color = g_PlayerColor[slot], y = SPRITE_HIDE_Y, y2 = SPRITE_HIDE_Y;
	if (!(me->flags & PF_ALIVE) && me->wait)
	{
		y = BACK_Y;
		y2 = BACK_Y + 18;
	}
	Sprite_Set(BACK_LAYER, COUNT_X - 8, y, SPR_RESPAWN, color);
	Sprite_Set(BACK_LAYER + 1, COUNT_X + 8, y, SPR_RESPAWN + 1, color);
	Sprite_Set(COUNT_LAYER2, COUNT_X, y2, SPR_DIGIT + me->wait, color);
	if (g_TimeLeft <= COUNTDOWN)
	{
		Sprite_Set(COUNT_LAYER, COUNT_X, COUNT_Y, SPR_DIGIT + (u8)g_TimeLeft % 10, COLOR_MEDIUM_RED);
		if (g_TimeLeft == 10)
			Sprite_Set(COUNT_LAYER2, COUNT_X - 16, COUNT_Y, SPR_DIGIT + 1, COLOR_MEDIUM_RED);
	}
	const Player* p = g_Players;
	u8* shown = g_Shown;
	for (u8 s = 0; s < MAX_PLAYERS; ++s, ++p)
	{
		u8 now[SHOWN_SIZE];
		Mem_Copy(p->score, now, SHOWN_SIZE);		// e wait, que vem logo depois
		bool present = p->flags & PF_PRESENT;
		if (!present)
			now[SCORE_MAX] = 0xFE;
		bool changed = FALSE;
		for (u8 i = 0; i < SHOWN_SIZE; ++i, ++shown)
			if (*shown != now[i])
			{
				*shown = now[i];
				changed = TRUE;
			}
		if (!changed)
			continue;

		c8 text[PANEL_CHARS];
		Mem_Set(' ', text, PANEL_CHARS - 2);
		text[PANEL_CHARS - 2] = 0;
		const c8* name = present ? Net_GetName(s) : "---";
		c8* out = text;
		while (*name)
			*out++ = *name++;
		if (present)
		{
			out = text + SCORE_CHAR + 2;
			if (now[SCORE_MAX])
			{
				Mem_Copy("BACK IN ", out, 8);
				out[8] = '0' + now[SCORE_MAX];
			}
			else
				for (u8 i = 0; i < SCORE_MAX; ++i)
				{
					if (i == SCORE_MEDAL)		// sao so quatro: um algarismo
					{
						*out = '0' + now[i];
						out += 2;
						continue;
					}
					PutNumber(out, now[i]);
					out += 3;
				}
		}
		VDP_Poke_16K(present ? TILE_MARK(s) : TILE_EMPTY, NT(PANEL_X, PLAYER_Y + s));
		Draw(g_RowTile[PLAYER_Y + s], text, PANEL_COLS - 1);
	}
}
