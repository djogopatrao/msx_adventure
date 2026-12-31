// MSX Adventure - objetos: colisao, exibicao, troca de sala, dragoes, morcego e ima
#include "game.h"
#include "math.h"

#define PRIO_FLEE		256		// foge do objeto em vez de perseguir
#define PRIO_PLAYER		512
#define PRIO_NONE		1024

#define DOOR_LAYER		12
#define DOOR_LAYER2		23

static i16 g_DragonPrio[3];		// PO: objeto (+ PRIO_FLEE), PRIO_PLAYER ou PRIO_NONE

static i8 Sign(i16 v)
{
	if (v > 0)
		return 1;
	return (v < 0) ? -1 : 0;
}

//-----------------------------------------------------------------------------
// Colisao entre as caixas de a (NONE = jogador) e b (BASIC 6000)
bool Object_Collide(i8 a, u8 b)
{
	const Object* o2 = &g_Objects[b];
	i16 x1, y1;
	u8 w1, h1;
	if (a == NONE)
	{
		if (o2->room != (i8)g_PlayerRoom)
			return FALSE;
		x1 = g_PlayerX;
		y1 = g_PlayerY;
		w1 = 4;
		h1 = 8;
	}
	else
	{
		const Object* o1 = &g_Objects[a];
		if (o1->room != o2->room)
			return FALSE;
		x1 = o1->x;
		y1 = o1->y;
		w1 = o1->w;
		h1 = o1->h;
	}

	// Sem sinal, uma so comparacao vale pelas duas pontas do intervalo
	u16 d = y1 + h1 - o2->y;
	if (d > (u16)(h1 + o2->h))
		return FALSE;
	d = x1 + w1 - 1 - o2->x;
	if (d < (u16)(w1 + o2->w))
		return TRUE;
	// A ponte tem um segundo lado, a direita
	return (b == OBJ_BRIDGE) && (d >= 31) && (d < (u16)(w1 + 40));
}

//-----------------------------------------------------------------------------
// Poe os sprites do objeto em (x, y); y = SPRITE_HIDE_Y esconde (BASIC 7800)
void Object_Show(u8 id, i16 x, i16 y)
{
	const Object* obj = &g_Objects[id];
	u8 color = obj->color, sprite = obj->sprite, h = obj->h;
	u8 step = (y == SPRITE_HIDE_Y) ? 0 : 16;		// escondido, todas as partes ficam nesse y
	u8 layer = id + 1, next = 9;

#if (ADV_LEVEL)
	if (id >= OBJ_PORTAL && id != OBJ_DOOR_GREEN)	// a chave verde fica na camada 24
#else
	if (id >= OBJ_PORTAL)
#endif
	{
		layer = (id <= OBJ_DOT) ? 13 : 5 + id;
		h = 0;
	}
	else if (IS_DOOR(id))
	{
		layer = DOOR_LAYER;
		next = DOOR_LAYER2 - DOOR_LAYER;
	}

	// Um sprite a cada 16 linhas; na porta o desenho se repete
	while (TRUE)
	{
		Sprite_Set(layer, x, y, sprite, color);
		if (h <= 16)
			break;
		h -= 16;
		layer += next;
		y += step;
		if (next == 9)
			++sprite;
	}

	// Lado direito da ponte, de baixo para cima
	if (id != OBJ_BRIDGE)
		return;
	x += 32;
	sprite += 3;
	for (layer = 31; layer >= 29; --layer)
	{
		Sprite_Set(layer, x, y, sprite, color);
		--sprite;
		y -= step;
	}
}

// Mostra o objeto se ele estiver na sala do jogador; senao, esconde
void Object_ShowInRoom(u8 id)
{
	const Object* obj = &g_Objects[id];
	Object_Show(id, obj->x, (obj->room == (i8)g_PlayerRoom) ? obj->y : SPRITE_HIDE_Y);
}

// Mostra os objetos da sala e esconde os outros (BASIC 7600)
void Object_ShowAll()
{
	bool hasDoor = FALSE;
	g_Attracted = NONE;
#if (ADV_LEVEL)
	for (u8 i = 0; i <= OBJ_DOOR_GREEN; ++i)
	{
		if (i == OBJ_PORTAL3 + 1)
			i = OBJ_KEY_GREEN;			// o 18 nao aparece
#else
	for (u8 i = 0; i <= OBJ_PORTAL3; ++i)
	{
#endif
		bool here = (g_Objects[i].room == (i8)g_PlayerRoom);
		if (IS_DOOR(i))
		{
			// As tres portas dividem as mesmas camadas
			if (!here)
				continue;
			hasDoor = TRUE;
		}
		else if (here && i <= OBJ_BRIDGE && i != OBJ_MAGNET && (i8)i != g_Held)
			g_Attracted = i;
#if (ADV_LEVEL)
		else if (here && i == OBJ_KEY_GREEN && (i8)i != g_Held)
			g_Attracted = i;
#endif
		Object_ShowInRoom(i);
	}
	if (!hasDoor)
		Object_Show(OBJ_DOOR, 0, SPRITE_HIDE_Y);
}

//-----------------------------------------------------------------------------
// Passa o objeto para a sala vizinha se ele saiu da tela (BASIC 7400)
void Object_ChangeRoom(u8 id)
{
	Object* obj = &g_Objects[id];
	i8 oldRoom = obj->room;
	if (oldRoom < 0)
		return;
	const Room* room = &g_Rooms[oldRoom];
	i16 oldX = obj->x, oldY = obj->y;
	i8 newRoom = NONE;

	if (oldX >= 160)
	{
		obj->x = oldX - 160;
		newRoom = room->east;
	}
	else if (oldX < 0)
	{
		obj->x = 158 + oldX;
		newRoom = room->west;
	}
	else if (oldY < 0)
	{
		obj->y = 184 + oldY;
		newRoom = room->north;
	}
	else if (oldY > 184)
	{
		newRoom = room->south;
		const Room* next = &g_Rooms[newRoom];
		// Saindo de um castelo, aparece na frente da porta
		if (next->layout == LAYOUT_CASTLE && (u8)g_Objects[ROOM_DOOR(next)].attr == (u8)oldRoom)
			obj->y = oldY - 66;
		else
			obj->y = oldY - 184;
	}
	else if (room->layout == LAYOUT_CASTLE && (i8)id != g_Held)
	{
		// Entra no castelo pela porta aberta (o jogador cuida do que carrega)
		i16 door = g_Objects[ROOM_DOOR(room)].attr;
		if ((door & DOOR_OPEN)
			&& oldX + obj->w >= 76 && oldX <= 86
			&& oldY + obj->h >= 111 && oldY <= 117)
		{
			obj->room = (u8)door;
			obj->y = 184;
		}
	}

	if (newRoom != NONE)
	{
		newRoom = Room_Next((u8)newRoom, (u8)oldRoom, (u8)obj->y);
		// O objeto carregado acompanha o jogador
		if ((i8)id == g_Held && oldRoom != (i8)g_PlayerRoom)
			newRoom = g_PlayerRoom;
		obj->room = newRoom;
		g_UpdatePriority = TRUE;
	}

	if (obj->room != oldRoom && oldRoom == (i8)g_PlayerRoom)
		Object_Show(id, oldX, SPRITE_HIDE_Y);
	if (id == OBJ_DOT && g_PlayerRoom == 4)
		Room_SetThinWallColor();
}

//-----------------------------------------------------------------------------
// Prioridades: so mudam quando alguem troca de sala

// O que cada dragao persegue ou evita (BASIC 2500)
void Object_UpdateDragonPriority()
{
	for (u8 d = 0; d < 3; ++d)
	{
		i8 room = g_Objects[OBJ_DRAGON + d].room;
		i16 prio = PRIO_NONE;
		for (u8 j = 0; j < NUM_PREFS; ++j)
		{
			i16 pref = g_DragonPref[d][j];
			if (pref == NONE)
			{
				if (room == (i8)g_PlayerRoom)
				{
					prio = PRIO_PLAYER;
					break;
				}
			}
			else if (room == g_Objects[(u8)pref].room)
			{
				prio = pref;
				break;
			}
		}
		g_DragonPrio[d] = prio;
	}
}

// O que o ima atrai: algo na mesma sala que ninguem esteja carregando (BASIC 2600)
void Object_UpdateMagnetPriority()
{
	g_Attracted = NONE;
	for (u8 j = 0; j < NUM_MAGNET; ++j)
	{
		i8 id = g_MagnetPref[j];
		if (g_Objects[id].room == g_Objects[OBJ_MAGNET].room && id != g_Held && id != g_BatHeld)
		{
			g_Attracted = id;
			return;
		}
	}
}

//-----------------------------------------------------------------------------
// Dragoes

static void BlockX()
{
	g_PlayerX -= CURSOR_SPEED * g_DirX;
	g_DirX = 0;
}

static void BlockY()
{
	g_PlayerY -= CURSOR_SPEED * g_DirY;
	g_DirY = 0;
}

// O jogador encostou no dragao (BASIC 6100)
void Object_TouchDragon(u8 id)
{
	Object* obj = &g_Objects[id];
	i16 x = obj->x, y = obj->y;
	i16 px = g_PlayerX, py = g_PlayerY;
	bool body = FALSE;

	if (obj->attr == DRAGON_FULL)
	{
		BlockX();
		BlockY();
	}
	else if (obj->attr == DRAGON_CHASE)
	{
		// Comeca a morder. O desenho fica onde estava ate a boca fechar.
		obj->attr = (id == OBJ_DRAGON_RED) ? 15 : 25;
		obj->sprite = SPR_DRAGON_BITE;
		obj->x = px - 2;
		obj->y = py - 2;
		Sound_PlayEffect(SFX_BITE, 0);
	}
	else if (obj->attr == DRAGON_DEAD)
	{
		if (py > y)
			body = TRUE;
		// Bico levantado
		else if ((g_DirX == 1 && px >= x + 2) || (g_DirX == -1 && px > x + 2 && px <= x + 7))
			BlockX();
		else
			return;
	}
	else // mordendo
	{
		if (py > y + 16)
			body = TRUE;
		// Boca aberta: barra na horizontal, a nao ser que so o movimento vertical esbarre
		else if (!(g_DirX == 1 && px >= x + 3) && !(g_DirX == -1 && px > x + 3 && px <= x + 7)
			&& px < x + 4 && (g_DirY == -1 || (g_DirY == 1 && py >= y + 5)))
			BlockY();
		else
			BlockX();
	}

	if (body)
	{
		if ((g_DirX == 1 && px + 4 >= x) || (g_DirX == -1 && px < x + obj->w))
			BlockX();
		else if ((g_DirY == 1 && py + 4 >= y) || (g_DirY == -1 && py < y + obj->h))
			BlockY();
		else
			return;
	}
	Object_Show(id, x, y);
}

// A boca fechou: engoliu o jogador? (BASIC 6200)
static void CloseMouth(u8 id)
{
	Object* obj = &g_Objects[id];
	i16 x = obj->x, y = obj->y;
	obj->sprite = SPR_DRAGON;
	if (obj->room == (i8)g_PlayerRoom
		&& g_PlayerX >= x - 1 && g_PlayerX <= x + 4
		&& g_PlayerY >= y && g_PlayerY <= y + 5)
	{
		g_PlayerX = x + 3;
		g_PlayerY = y + 21;
		obj->attr = DRAGON_FULL;
		Object_Show(id, x, y);
		Sound_PlayEffect(SFX_SWALLOW, 0);
	}
}

static void ChooseDragonMove(Object* obj, u8 index)
{
	i16 prio = g_DragonPrio[index];
	if (prio == PRIO_NONE)
		return;				// segue na mesma direcao
	i8 speed = (index == OBJ_DRAGON_RED - OBJ_DRAGON) ? DRAGON_SPEED * 2 : DRAGON_SPEED;
	i16 tx, ty;
	if (prio == PRIO_PLAYER)
	{
		tx = g_PlayerX;
		ty = g_PlayerY;
	}
	else
	{
		const Object* target = &g_Objects[(u8)prio];
		if (prio & PRIO_FLEE)
			speed = -speed;
		tx = target->x;
		ty = target->y;
	}
	obj->vx = Sign(tx - obj->x) * speed;
	obj->vy = Sign(ty - obj->y) * speed;
}

// BASIC 1700
void Object_MoveDragons()
{
	for (u8 id = OBJ_DRAGON; id <= OBJ_DRAGON_RED; ++id)
	{
		Object* obj = &g_Objects[id];
		if (obj->attr > 0)
		{
			if (--obj->attr == 0)
				CloseMouth(id);
			continue;
		}
		if (obj->attr != DRAGON_CHASE)
			continue;

		if (g_BatHeld != (i8)id)
		{
			ChooseDragonMove(obj, id - OBJ_DRAGON);
			obj->x += obj->vx;
			obj->y += obj->vy;
		}
		Object_ChangeRoom(id);

		if (Object_Collide(OBJ_SWORD, id))
		{
			++g_DragonsKilled;
			obj->attr = DRAGON_DEAD;
			obj->sprite = SPR_DRAGON_DEAD;
			Sound_PlayEffect(SFX_KILL, 0);
			if (g_Objects[OBJ_DRAGON].attr == DRAGON_DEAD
				&& g_Objects[OBJ_DRAGON + 1].attr == DRAGON_DEAD
				&& g_Objects[OBJ_DRAGON + 2].attr == DRAGON_DEAD)
				Award_Give(AWARD_SLAYER);
		}
		Object_ShowInRoom(id);
	}
}

//-----------------------------------------------------------------------------
// Morcego (BASIC 5000)

// Escolhe um objeto da sala para perseguir: chaves, espada, ima, taca, ponte ou dragoes
// Devolve quantos achou.
static u8 ChooseBatTarget(Object* bat)
{
	u8 found[OBJ_BAT + ADV_LEVEL];
	u8 count = 0;
	for (u8 i = 0; i < OBJ_BAT; ++i)
		if (g_Objects[i].room == bat->room && (i8)i != g_BatHeld)
			found[count++] = i;
#if (ADV_LEVEL)
	if (g_Objects[OBJ_KEY_GREEN].room == bat->room && g_BatHeld != OBJ_KEY_GREEN)
		found[count++] = OBJ_KEY_GREEN;
#endif
	bat->attr = count ? found[Math_GetRandom8() % count] : BAT_SEARCH;
	return count;
}

// Para onde o morcego vai; vale tambem na rede. Devolve quantos alvos achou, se procurou
u8 Object_SteerBat()
{
	Object* bat = &g_Objects[OBJ_BAT];
	u8 lastIndex = OBJ_SWORD;

	if (bat->attr < BAT_SEARCH)
		++bat->attr;			// ainda voando com o que pegou
	else
	{
		if (bat->attr < 0 || g_Objects[(u8)bat->attr].room != bat->room)
			lastIndex = ChooseBatTarget(bat);
		if (bat->attr >= 0)
		{
			const Object* target = &g_Objects[(u8)bat->attr];
			bat->vx = Sign(target->x - bat->x) * BAT_SPEED;
			bat->vy = Sign(target->y - bat->y) * BAT_SPEED;
		}
	}
	return lastIndex;
}

void Object_MoveBat()
{
	Object* bat = &g_Objects[OBJ_BAT];
	bool held = (g_Held == OBJ_BAT);
	u8 lastIndex = Object_SteerBat();

	if (!held)
	{
		bat->x += bat->vx;
		bat->y += bat->vy;
		Object_ChangeRoom(OBJ_BAT);
	}

	// O que ele carrega vai junto
	if (g_BatHeld != NONE)
	{
		Object* obj = &g_Objects[g_BatHeld];
		if (held)
		{
			obj->x += g_DirX * CURSOR_SPEED;
			obj->y += g_DirY * CURSOR_SPEED;
			// No original o GOSUB 7400 da linha 5076 roda aqui com o I1 que sobrou: a espada
			// (laco dos dragoes) ou, se o morcego procurou um alvo, quantos ele achou.
			Object_ChangeRoom(lastIndex);
		}
		else
		{
			obj->x = bat->x + bat->w + 4;
			obj->y = bat->y;
			obj->room = bat->room;
			Object_ChangeRoom(OBJ_BAT);		// de novo: saindo pela quina, falta o outro eixo
		}
		// Dragao de barriga cheia: leva o jogador
		if (IS_DRAGON(g_BatHeld) && obj->attr == DRAGON_FULL)
		{
			Award_Give(AWARD_RIDE);
			g_PlayerX = obj->x + 3;
			g_PlayerY = obj->y + 21;
			DrawCursor();
			if ((i8)g_PlayerRoom != bat->room)
			{
				g_PlayerRoom = bat->room;
				Room_Show();
			}
		}
	}

	// Bate as asas: um quadro tem dois sprites e o outro, um
	if (g_Frame % 20 < 10)
	{
		bat->sprite = SPR_BAT_UP;
		bat->h = 20;
	}
	else
	{
		bat->sprite = SPR_BAT_DOWN;
		bat->h = 16;
		Sprite_Hide(20);
	}
	Object_ShowInRoom(OBJ_BAT);
	if (g_BatHeld != NONE)
		Object_ShowInRoom(g_BatHeld);

	// Alcancou o que perseguia?
	if (bat->attr < 0)
		return;
	u8 id = (u8)bat->attr;
	if (!Object_Collide(OBJ_BAT, id))
		return;
	if (g_Held == (i8)id)
		g_Held = NONE;			// tira da mao do jogador
	if (g_BatHeld != NONE)
		Object_ChangeRoom(g_BatHeld);
	g_BatHeld = id;
	bat->attr = BAT_FLY_TIME;
	g_Objects[id].x = bat->x + bat->w + 4;
	g_Objects[id].y = bat->y;
	Object_UpdateMagnetPriority();
}

//-----------------------------------------------------------------------------
// Ima (BASIC 7700)
void Object_MoveMagnet()
{
	if (g_Attracted == NONE)
		return;
	const Object* magnet = &g_Objects[OBJ_MAGNET];
	if (g_Objects[g_Attracted].room != magnet->room)
	{
		Object_UpdateMagnetPriority();
		if (g_Attracted == NONE)
			return;
	}
	Object* obj = &g_Objects[g_Attracted];
	obj->x -= Sign((obj->x - magnet->x) / 2) * MAGNET_SPEED;
	obj->y -= Sign((obj->y - 16 - magnet->y) / 2) * MAGNET_SPEED;
	Object_ChangeRoom(g_Attracted);
	if (obj->room == (i8)g_PlayerRoom)
		Object_Show(g_Attracted, obj->x, obj->y);
}
