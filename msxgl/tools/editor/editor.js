// MSX Adventure - editor de fases. Le o data.js (make_data.py); a fase salva vai ao jogo pelo build_level.py.
'use strict';
const $ = id => document.getElementById(id), W = 20, H = 24, GX = 124, GY = 140, OX = 60, OY = 40;
const SIDES = ['n', 'e', 's', 'w'], BACK = { n: 's', s: 'n', e: 'w', w: 'e' }, SIDE = { n: 'north', e: 'east', s: 'south', w: 'west' }, STEP = { n: [0, -1], s: [0, 1], e: [1, 0], w: [-1, 0] };
const PAL = ['#000000', '#000000', '#21c842', '#5edc78', '#5455ed', '#7d76fc', '#d4524d', '#42ebf5', '#fc5554', '#ff7978', '#d4c154', '#e6ce80', '#21b03b', '#c95bba', '#cccccc', '#ffffff'];
const CNAME = ['', 'black', 'green', 'light green', 'dark blue', 'light blue', 'dark red', 'cyan', 'red', 'light red', 'dark yellow', 'light yellow', 'dark green', 'magenta', 'grey (same as the floor: hidden walls)', 'white'];
const ONAME = ['Yellow key', 'White key', 'Black key', 'Sword', 'Magnet', 'Trophy', 'Bridge', 'Dragon 1', 'Dragon 2', 'Dragon 3', 'Bat', '', '', '', 'Portal', 'Grey dot', 'Portal 2', 'Portal 3', '', 'Green key', ''];
const ONOTE = { 7: 'guards the trophy, flees the yellow key', 8: 'guards trophy, magnet, bridge, black key', 9: 'guards the trophy, fastest bite', 14: 'only decoration', 15: 'does nothing; in room 4 it opens the side walls', 16: 'only decoration', 17: 'only decoration' };
const LOCK = ['yellow', 'white', 'black', 'green'], KEYS = [0, 1, 2, 19], KINDS = [0, 1, 2, 19, 3, 4, 5, 15], ORDER = [0, 1, 2, 19, 3, 4, 5, 6, 7, 8, 9, 10, 14, 15, 16, 17], NO_ROOM = null;
const bytes = s => Uint8Array.from(atob(s), c => c.charCodeAt(0)), TILES = bytes(GAME.tiles), SPR = bytes(GAME.sprites);
let L, sel = 1, tool = 'plot', obj = null, past = [], future = [], problems = [], shown = null;
const clone = o => JSON.parse(JSON.stringify(o)), room = id => L.rooms.find(r => r.id === id), wall = t => t > 127;
const label = r => r.id === 1 ? '1 start' : r.id === 0 ? '0 goal' : String(r.id);

// ------------------------------------------------------------------ fase
function frame(open = '') {
	const m = Array(W * H).fill(32);
	for (let x = 0; x < W; x++) for (const [y, s] of [[0, 'n'], [1, 'n'], [22, 's'], [23, 's']]) m[y * W + x] = x > 7 && x < 12 && open.includes(s) ? 32 : 128;
	for (let y = 2; y < 22; y++) { m[y * W] = open.includes('w') ? 32 : 128; m[y * W + 19] = open.includes('e') ? 32 : 128; }
	return m;
}
function newRoom(id, pos, open) { return { id, name: '', color: 4, dark: false, castle: null, exits: { n: null, e: null, s: null, w: null }, tiles: frame(open), pos }; }
function blank() {
	const l = { format: 'msx-adventure-level', version: 1, name: 'My level', objects: clone(GAME.levels[0].objects), rooms: [newRoom(0, [1, 0], 's'), newRoom(1, [1, 1])] };
	l.objects.forEach(o => { o.room = null; });
	l.rooms[0].color = l.rooms[1].color = 10;
	Object.assign(l.rooms[1], { castle: { key: 0, inside: 0 }, tiles: GAME.castle.slice() }); l.rooms[0].exits.s = 1;
	return l;
}
// Poe as salas numa grade seguindo as saidas; as que nao cabem ao lado vao para o lugar livre mais perto
function arrange(l) {
	const at = new Map(), pos = new Map(), by = new Map(l.rooms.map(r => [r.id, r])), free = p => !at.has(p.join());
	const put = (id, p) => { for (let d = 0; ; d++) for (let y = -d; y <= d; y++) for (let x = -d; x <= d; x++) if (Math.max(Math.abs(x), Math.abs(y)) === d) { const q = [p[0] + x, p[1] + y]; if (free(q)) { at.set(q.join(), id); pos.set(id, q); return; } } };
	for (const start of [1, ...by.keys()]) {
		if (pos.has(start) || !by.has(start)) continue;
		put(start, pos.size ? [Math.max(...[...pos.values()].map(p => p[0])) + 2, 0] : [0, 0]);
		for (const todo = [start]; todo.length;) {
			const r = by.get(todo.shift()), p = pos.get(r.id), next = SIDES.map(s => [r.exits[s], STEP[s]]);
			if (r.castle) next.unshift([r.castle.inside, STEP.n]);
			for (const [t, d] of next) if (t !== NO_ROOM && by.has(t) && !pos.has(t)) { put(t, [p[0] + d[0], p[1] + d[1]]); todo.push(t); }
		}
	}
	const mx = Math.min(...[...pos.values()].map(p => p[0])), my = Math.min(...[...pos.values()].map(p => p[1]));
	l.rooms.forEach(r => { const p = pos.get(r.id); r.pos = [p[0] - mx, p[1] - my]; });
}
function load(l) {
	if (!l || l.format !== 'msx-adventure-level' || !Array.isArray(l.rooms) || !Array.isArray(l.objects) || ![19, 21].includes(l.objects.length) || !l.rooms.every(r => r.tiles && r.tiles.length === W * H && r.exits)) throw Error('This file is not a level saved by this editor.');
	L = clone(l); while (L.objects.length < 21) L.objects.push(clone(GAME.levels[0].objects[L.objects.length]));      // fase de antes da chave verde
	if (!L.rooms.every(r => r.pos)) arrange(L);
	sel = room(1) ? 1 : L.rooms[0].id; obj = null; shown = null; draw();
}
function mark() { past.push(JSON.stringify(L)); if (past.length > 150) past.shift(); future = []; }     // antes de cada mudanca
function act(f) { mark(); f(); draw(); }
function travel(from, to) { if (!from.length) return; to.push(JSON.stringify(L)); L = JSON.parse(from.pop()); if (!room(sel)) sel = L.rooms[0].id; draw(); }

// ------------------------------------------------------------------ conferencia
const edge = s => Array.from({ length: s === 'n' || s === 's' ? W : H }, (_, i) => s === 'n' ? [i, 0] : s === 's' ? [i, H - 1] : s === 'w' ? [0, i] : [W - 1, i]);
// Como Room_Next (room.c): o alto destas duas salas leva a outro lugar, em qualquer fase
const leads = (r, s, y) => { const t = r.exits[s]; return y < 8 && s === 'e' && r.id === 17 && t === 8 ? 15 : y < 8 && s === 'w' && r.id === 15 && t === 23 ? 17 : t; };
function check() {
	const out = [], add = (level, r, text, cells = [], side = null) => out.push({ level, room: r, text, cells, side });
	const host = new Map(L.rooms.filter(r => r.castle).map(r => [r.castle.inside, r.id]));
	for (const r of L.rooms) for (const s of SIDES) {
		if (r.castle && s === 'n') continue;                                       // o portao, nao uma passagem
		const cells = edge(s), open = cells.filter(([x, y]) => !wall(r.tiles[y * W + x])), t = r.exits[s];
		if (s === 's' && host.has(r.id) && t === host.get(r.id)) { if (!open.length) add('error', r.id, `Room ${r.id}: closed to the south, so nobody can leave the castle.`, cells, s); continue; }
		if (!open.length) { if (t !== NO_ROOM) add('warn', r.id, `Room ${r.id}: the ${SIDE[s]} side leads to room ${t}, but it is all wall.`, cells, s); continue; }
		if (t === NO_ROOM) { add('error', r.id, `Room ${r.id}: open to the ${SIDE[s]}, but it leads nowhere.`, open, s); continue; }
		const bad = open.filter(([x, y]) => { const q = room(leads(r, s, y)); if (!q) return true; const [u, v] = s === 'n' ? [x, H - 1] : s === 's' ? [x, 0] : s === 'w' ? [W - 1, y] : [0, y]; return wall(q.tiles[v * W + u]); });
		if (bad.length) add('error', r.id, `Room ${r.id} ${SIDE[s]} to room ${t}: ${bad.length === open.length ? 'the whole opening meets' : bad.length + ' of ' + open.length + ' open blocks meet'} a wall.`, bad, s);
		const back = new Set(open.map(([, y]) => leads(r, s, y)));
		for (const id of back) { const q = room(id); if (q && id !== r.id && !(q.castle && s === 's') && !edge(BACK[s]).some(([, y]) => leads(q, BACK[s], y) === r.id)) add('warn', r.id, `Room ${r.id} ${SIDE[s]} to room ${id} is one way: going back leads ${q.exits[BACK[s]] === NO_ROOM ? 'nowhere' : 'to room ' + q.exits[BACK[s]]}.`, [], s); }
	}
	if (!room(1)) add('error', null, 'Room 1 is missing: play starts there.');
	else if (wall(room(1).tiles[20 * W + 9])) add('error', 1, 'Room 1: the player starts inside a wall.', [[9, 20], [9, 21]]);
	if (!room(0)) add('error', null, 'Room 0 is missing: the trophy wins there.');
	// O que se alcanca a pe a partir da sala 1, pelos lados abertos e pelos portoes
	const seen = new Set(), todo = [1];
	while (todo.length) { const r = room(todo.pop()); if (!r || seen.has(r.id)) continue; seen.add(r.id); if (r.castle) todo.push(r.castle.inside); for (const s of SIDES) if (!(r.castle && s === 'n')) for (const [x, y] of edge(s)) if (!wall(r.tiles[y * W + x])) todo.push(leads(r, s, y)); }
	const far = L.rooms.filter(r => !seen.has(r.id)).map(r => r.id);
	if (far.length) add('warn', far[0], `No way in from the start: room${far.length > 1 ? 's' : ''} ${far.join(', ')}.`);
	if (L.objects[5].room === NO_ROOM) add('error', null, 'The trophy is not placed.');
	if (L.objects[5].room === 0) add('error', 0, 'The trophy starts in the goal room, so the game ends at once.');
	for (const r of L.rooms) if (r.castle) {
		if (!room(r.castle.inside)) add('error', r.id, `Castle ${r.id}: its gate leads to a room that does not exist.`);
		else if (room(r.castle.inside).exits.s !== r.id) add('error', r.castle.inside, `Room ${r.castle.inside}: its south side must lead to castle ${r.id}.`, [], 's');
		if (L.objects[KEYS[r.castle.key]].room === NO_ROOM) add('error', r.id, `Castle ${r.id}: the ${LOCK[r.castle.key]} key is not placed, so it cannot be opened.`);
	}
	L.objects.forEach((o, i) => {
		const r = o.room !== NO_ROOM && room(o.room); if (!r || i === 6 || (i > 10 && i !== 15 && i !== 19)) return;       // a ponte pode cobrir paredes
		let free = 0; for (let y = o.y >> 3; y <= (o.y + o.h - 1) >> 3; y++) for (let x = o.x >> 3; x <= (o.x + o.w - 1) >> 3; x++) free += x < W && y < H && !wall(r.tiles[y * W + x]);
		if (!free) add('warn', r.id, `${nameOf(i)} in room ${r.id} is inside a wall.`);
	});
	return out;
}

// ------------------------------------------------------------------ desenho
const nameOf = i => L.objects[i].custom ? L.objects[i].custom.name : ONAME[i];
const rgb = c => [1, 3, 5].map(i => parseInt(c.slice(i, i + 2), 16));
const off = document.createElement('canvas'); off.width = 160; off.height = 192; const offx = off.getContext('2d', { willReadFrequently: true });
function sprite(px, n, x0, y0, color, rows) {
	const c = rgb(color ? PAL[color] : PAL[10]);
	for (let y = 0; y < 16; y++) for (let x = 0; x < 16; x++) {
		const on = rows ? rows[y][x] === '#' : SPR[n * 32 + (x > 7 ? 16 : 0) + y] & 0x80 >> (x & 7), X = x0 + x, Y = y0 + y;
		if (on && X >= 0 && X < px.width && Y >= 0 && Y < px.height) px.data.set([...c, 255], (Y * px.width + X) * 4);
	}
}
function showObject(px, i, x, y) {                  // como Object_Show
	const o = L.objects[i]; let n = o.sprite, h = i >= 14 ? 0 : o.h;
	if (o.custom) return sprite(px, 0, x, y, o.color, o.custom.rows);
	for (let k = 0, q = y; ; k++, h -= 16, q += 16) { sprite(px, n + k, x, q, o.color); if (i === 6) sprite(px, n + 3 + k, x + 32, q, o.color); if (h <= 16) break; }
}
function paint(r) {
	const px = offx.createImageData(160, 192), bg = rgb(PAL[14]);
	for (let ty = 0; ty < H; ty++) for (let tx = 0; tx < W; tx++) {
		const t = r.tiles[ty * W + tx], fg = rgb(t >= 128 && t < 136 ? PAL[r.color] : PAL[1]);
		for (let y = 0; y < 8; y++) for (let x = 0; x < 8; x++) {
			let c = TILES[t * 8 + y] & 0x80 >> x ? fg : bg;
			if (r.dark && wall(t)) c = (x + y & 3) < 2 ? c : bg;                 // so se ve de perto
			px.data.set([...c, 255], ((ty * 8 + y) * 160 + tx * 8 + x) * 4);
		}
	}
	if (r.castle) for (const q of [0, 16]) sprite(px, 4, 76, 111 + q, 1);
	L.objects.forEach((o, i) => { if (o.room === r.id && ONAME[i]) showObject(px, i, o.x, o.y); });
	offx.putImageData(px, 0, 0); return off;
}
function swatches(box, now, pick, extra) {
	box.replaceChildren(...PAL.slice(1).map((c, i) => { const b = document.createElement('button'); b.className = 'sw'; b.style.background = c; b.title = CNAME[i + 1]; b.setAttribute('aria-label', CNAME[i + 1]); b.setAttribute('aria-pressed', now === i + 1); b.onclick = () => pick(i + 1); return b; }), ...extra || []);
}
function options(el, list, value) { el.replaceChildren(...list.map(([v, t]) => new Option(t, v))); el.value = value === null ? '' : String(value); }
function drawStage() {
	const r = room(sel), c = $('cv').getContext('2d'); c.imageSmoothingEnabled = false; c.drawImage(paint(r), 0, 0, 640, 768);
	c.strokeStyle = '#0000001c'; c.beginPath(); for (let x = 0; x <= W; x++) { c.moveTo(x * 32, 0); c.lineTo(x * 32, 768); } for (let y = 0; y <= H; y++) { c.moveTo(0, y * 32); c.lineTo(640, y * 32); } c.stroke();
	for (const p of problems) if (p.room === sel) { c.fillStyle = p.level === 'error' ? '#ff2d2699' : '#f0c04066'; c.strokeStyle = '#fff'; for (const [x, y] of p.cells) { c.fillRect(x * 32, y * 32, 32, 32); if (p === shown) c.strokeRect(x * 32 + 1.5, y * 32 + 1.5, 29, 29); } }
	if (obj !== null && L.objects[obj].room === sel) { const o = L.objects[obj]; c.strokeStyle = '#111'; c.lineWidth = 3; c.setLineDash([8, 5]); c.strokeRect(o.x * 4 - 3, o.y * 4 - 3, (obj === 6 ? 40 : o.w) * 4 + 6, o.h * 4 + 6); c.setLineDash([]); c.lineWidth = 1; }
}
function icon(i) {
	const c = document.createElement('canvas'), o = L.objects[i]; c.width = i === 6 ? 48 : 20; c.height = Math.max(18, i < 14 ? o.h + 2 : 18); const x = c.getContext('2d'), px = x.createImageData(c.width, c.height); showObject(px, i, i === 6 ? 2 : Math.max(0, 10 - (o.w >> 1)), 1); x.putImageData(px, 0, 0); return c;
}
function draw() {
	problems = check(); if (shown) shown = problems.find(p => p.text === shown.text) || null;
	const r = room(sel), errors = problems.filter(p => p.level === 'error');
	$('name').value = L.name; $('undo').disabled = !past.length; $('redo').disabled = !future.length;
	$('count').textContent = `${L.rooms.length} of 32 rooms`;
	$('title').textContent = `Room ${r.id}` + (r.id === 1 ? ' (play starts here)' : r.id === 0 ? ' (bring the trophy here to win)' : '') + (r.castle ? `: castle, ${LOCK[r.castle.key]} key` : '');
	$('plot').setAttribute('aria-pressed', tool === 'plot' && obj === null); $('erase').setAttribute('aria-pressed', tool === 'erase' && obj === null);
	for (const b of ['plot', 'erase', 'frame']) $(b).disabled = !!r.castle; $('del').disabled = r.id < 2; $('castle').textContent = r.castle ? 'Castle…' : 'Make castle…';
	$('hint').textContent = obj !== null ? `Click in the room to place: ${nameOf(obj)}. Esc goes back to walls; Delete takes the item out.` : r.castle ? "A castle's walls are fixed by the game. You can change its colour and exits." : 'Drag to plot or unplot walls. The right button always unplots.';
	swatches($('colors'), r.color, c => act(() => { r.color = c; }), [(() => { const b = document.createElement('button'); b.className = 'sw dark'; b.textContent = 'Invisible maze'; b.title = 'Players see only the walls around them'; b.setAttribute('aria-pressed', r.dark); b.onclick = () => act(() => { r.dark = !r.dark; }); return b; })()]);
	const list = [['', 'nowhere'], ...L.rooms.map(q => [q.id, 'room ' + label(q)]).sort((a, b) => a[0] - b[0])];
	$('exits').replaceChildren(...['n', 's', 'w', 'e'].flatMap(s => { const l = document.createElement('label'), e = document.createElement('select'); l.textContent = SIDE[s][0].toUpperCase() + SIDE[s].slice(1); l.htmlFor = e.id = 'exit-' + s; options(e, list, r.exits[s]); e.disabled = !!r.castle && s === 'n'; e.onchange = () => act(() => setExit(r, s, e.value === '' ? NO_ROOM : +e.value, $('both').checked)); return [l, e]; }));
	$('objs').replaceChildren(...ORDER.flatMap(i => { if ((i > 13 && i !== 15 && i !== 19 && L.objects[i].room === NO_ROOM)) return []; const o = L.objects[i], d = document.createElement('div'), t = document.createElement('div'), s = document.createElement('small'), b = document.createElement('button'); d.className = 'obj' + (i === obj ? ' sel' : ''); d.dataset.id = i; d.tabIndex = 0; t.textContent = nameOf(i); s.textContent = (o.room === NO_ROOM ? 'not placed' : 'room ' + o.room) + (ONOTE[i] ? '; ' + ONOTE[i] : ''); t.append(s); b.textContent = '×'; b.title = 'Take out'; b.setAttribute('aria-label', 'Take out ' + nameOf(i)); b.disabled = o.room === NO_ROOM; b.onclick = e => { e.stopPropagation(); act(() => { o.room = NO_ROOM; }); }; d.onclick = () => { obj = obj === i ? null : i; if (obj !== null && o.room !== NO_ROOM) sel = o.room; draw(); }; d.onkeydown = e => { if (e.key === 'Enter') d.onclick(); }; d.append(icon(i), t, b); return [d]; }));
	const o = obj === null ? null : L.objects[obj]; $('ocolors').hidden = !o; if (o) swatches($('ocolors'), o.color, c => act(() => { o.color = c; })); $('edititem').disabled = !o || !KINDS.includes(obj); $('orig').disabled = !o || !o.custom;
	const items = problems.map(p => { const li = document.createElement('li'); li.className = p.level; li.textContent = p.text; li.tabIndex = 0; li.onclick = () => { shown = p; if (p.room !== null && room(p.room)) { sel = p.room; obj = null; } draw(); reveal(); }; li.onkeydown = e => { if (e.key === 'Enter') li.onclick(); }; return li; });
	if (!errors.length) { const li = document.createElement('li'); li.className = 'good'; li.textContent = 'Every exit matches the room it leads to.'; items.unshift(li); } $('checks').replaceChildren(...items);
	drawBoard(); drawStage(); try { localStorage.setItem('adventure-level', JSON.stringify(L)); } catch (e) { }
}

// ------------------------------------------------------------------ mapa
const joined = (a, s, b) => a.exits[s] === b.id && b.exits[BACK[s]] === a.id, xy = r => [OX + r.pos[0] * GX, OY + r.pos[1] * GY];
const gate = (r, q) => r.castle && r.castle.inside === q.id;          // o castelo (embaixo) e o seu interior
function setExit(r, s, to, both) {
	const old = r.exits[s] !== NO_ROOM && room(r.exits[s]), next = to !== NO_ROOM && room(to);
	if (both && old && old.exits[BACK[s]] === r.id) old.exits[BACK[s]] = NO_ROOM;
	if (both && next && !(next.castle && BACK[s] === 'n')) { const lost = next.exits[BACK[s]], q = lost !== NO_ROOM && room(lost); if (q && q !== r && q.exits[s] === next.id) q.exits[s] = NO_ROOM; next.exits[BACK[s]] = r.id; }
	r.exits[s] = to;
}
const portAt = (r, s) => { const [x, y] = xy(r); return s === 'n' ? [x + 40, y] : s === 's' ? [x + 40, y + 96] : s === 'w' ? [x, y + 48] : [x + 80, y + 48]; };
function curve(a, s, b, t) { const k = 34, [x, y] = a, [u, v] = b; return `M${x} ${y}C${x + STEP[s][0] * k} ${y + STEP[s][1] * k} ${u + STEP[t][0] * k} ${v + STEP[t][1] * k} ${u} ${v}`; }
function drawBoard() {
	const w = OX * 2 + (Math.max(...L.rooms.map(r => r.pos[0])) + 2) * GX, h = OY * 2 + (Math.max(...L.rooms.map(r => r.pos[1])) + 2) * GY, b = $('board'), at = new Map(L.rooms.map(r => [r.pos.join(), r])), els = [];
	b.style.width = w + 'px'; b.style.height = h + 'px'; let lines = '';
	const bad = new Set(problems.filter(p => p.level === 'error').map(p => p.room)), badSide = new Set(problems.filter(p => p.level === 'error').map(p => p.room + (p.side || '')));
	for (const r of L.rooms) for (const s of SIDES) {
		const t = r.exits[s], q = t !== NO_ROOM && room(t); if (!q) continue;
		const near = r.pos[0] + STEP[s][0] === q.pos[0] && r.pos[1] + STEP[s][1] === q.pos[1], two = q.exits[BACK[s]] === r.id || (q.castle && gate(q, r)); if (two && !near && (r.id > q.id || (r === q && (s === 's' || s === 'e')))) continue;
		const err = badSide.has(r.id + s) || badSide.has(q.id + BACK[s]), show = !near || !two; if (!show) continue; const on = r.id === sel || q.id === sel;
		lines += `<path d="${curve(portAt(r, s), s, portAt(q, BACK[s]), BACK[s])}" fill="none" stroke="${err ? '#ff6b66' : '#8f96a8'}" stroke-width="${on ? 3 : 1.5}" opacity="${on ? 1 : .45}"${two ? '' : ' stroke-dasharray="5 4"'}/>`;
	}
	for (const r of L.rooms) {
		const c = document.createElement('div'), v = document.createElement('canvas'), n = document.createElement('b'), [x, y] = xy(r); v.width = 160; v.height = 192; v.getContext('2d').drawImage(paint(r), 0, 0);
		c.className = 'card' + (r.id === sel ? ' sel' : '') + (bad.has(r.id) ? ' bad' : ''); c.dataset.id = r.id; c.style.left = x + 'px'; c.style.top = y + 'px'; n.textContent = label(r); c.append(v, n);
		for (const s of SIDES) if (!(r.castle && s === 'n')) { const p = document.createElement('button'); p.className = 'port ' + s; p.dataset.side = s; p.tabIndex = -1; p.title = `Drag to another room to join the ${SIDE[s]} side to it`; c.append(p); }
		els.push(c);
		for (const s of ['e', 's']) {
			const q = at.get([r.pos[0] + STEP[s][0], r.pos[1] + STEP[s][1]].join()); if (!q) continue;
			const g = s === 's' && gate(q, r), on = joined(r, s, q) || (g && r.exits.s === q.id), j = document.createElement('button'), err = on && (badSide.has(r.id + s) || badSide.has(q.id + BACK[s])); if (s === 's' && q.castle && !g) continue;
			j.className = 'join ' + (err ? 'err' : on ? 'on' : 'off'); j.textContent = err ? '!' : on ? '=' : '+'; j.dataset.join = r.id + s + q.id; j.style.left = x + (s === 'e' ? 91 : 29) + 'px'; j.style.top = y + (s === 'e' ? 37 : 107) + 'px';
			j.title = g ? 'Castle gate' : on ? `Rooms ${r.id} and ${q.id} are joined${err ? ', but their openings do not match' : ''}. Click to separate.` : `Join rooms ${r.id} and ${q.id}`; j.disabled = g; j.onclick = () => act(() => setExit(r, s, on ? NO_ROOM : q.id, true)); els.push(j);
		}
	}
	b.innerHTML = `<svg width="${w}" height="${h}">${lines}<path id="rubber" fill="none" stroke="#f0c040" stroke-width="3"/></svg>`; b.append(...els);
}
function reveal() { const c = document.querySelector('.card.sel'); if (c) c.scrollIntoView({ block: 'nearest', inline: 'nearest' }); }
const cellAt = e => { const b = $('board').getBoundingClientRect(); return [Math.floor((e.clientX - b.left - OX + 22) / GX), Math.floor((e.clientY - b.top - OY + 22) / GY)]; };
function addRoom(pos) { let id = 2; while (room(id)) id++; if (id > 31) { alert('The game has room for 32 rooms, and all are used.'); return null; } const r = newRoom(id, pos); L.rooms.push(r); return r; }
$('world').addEventListener('pointerdown', e => {
	const card = e.target.closest('.card'); if (e.button || e.target.closest('.join')) return; if (!card) { const w = $('world'), s = [w.scrollLeft + e.clientX, w.scrollTop + e.clientY]; drag(e, m => { w.scrollLeft = s[0] - m.clientX; w.scrollTop = s[1] - m.clientY; }); return; }
	e.preventDefault(); const r = room(+card.dataset.id), s = e.target.dataset.side;
	if (s) {
		$('board').classList.add('linking'); const from = portAt(r, s);
		drag(e, m => { const b = $('board').getBoundingClientRect(); $('rubber').setAttribute('d', curve(from, s, [m.clientX - b.left, m.clientY - b.top], BACK[s])); }, u => { $('board').classList.remove('linking'); const t = document.elementFromPoint(u.clientX, u.clientY), q = t && t.closest('.card'); if (q) act(() => { sel = r.id; setExit(r, s, +q.dataset.id, true); }); else draw(); });
		return;
	}
	const x = e.clientX, y = e.clientY, l = parseFloat(card.style.left), t = parseFloat(card.style.top); let moved = false; sel = r.id;
	drag(e, m => { if (Math.hypot(m.clientX - x, m.clientY - y) > 4) moved = true; if (moved) { card.style.left = l + m.clientX - x + 'px'; card.style.top = t + m.clientY - y + 'px'; card.style.zIndex = 5; } }, u => {
		const p = cellAt(u); if (!moved || p[0] < 0 || p[1] < 0) { draw(); return; } act(() => { const q = L.rooms.find(o => o !== r && o.pos.join() === p.join()); if (q) q.pos = r.pos; r.pos = p; });
	});
});
$('world').addEventListener('dblclick', e => { if (e.target.closest('.card,.join')) return; const p = cellAt(e); if (p[0] < 0 || p[1] < 0 || L.rooms.some(r => r.pos.join() === p.join())) return; act(() => { const r = addRoom(p); if (r) { sel = r.id; obj = null; } }); });
function drag(e, move, up) { const m = v => move(v), u = v => { removeEventListener('pointermove', m); removeEventListener('pointerup', u); removeEventListener('pointercancel', u); if (up) up(v); }; addEventListener('pointermove', m); addEventListener('pointerup', u); addEventListener('pointercancel', u); }

// ------------------------------------------------------------------ sala
const spot = e => { const b = $('cv').getBoundingClientRect(); return [(e.clientX - b.left) / b.width * 160, (e.clientY - b.top) / b.height * 192]; };
const clampTo = (o, x, y) => { o.x = Math.max(0, Math.min(160 - o.w, Math.round(x / 4) * 4)); o.y = Math.max(0, Math.min(184, Math.round(y / 4) * 4)); };
$('cv').addEventListener('contextmenu', e => e.preventDefault());
$('cv').addEventListener('pointerdown', e => {
	e.preventDefault(); const r = room(sel), [x, y] = spot(e);
	const hit = e.button ? -1 : L.objects.findIndex((o, i) => o.room === sel && ONAME[i] && x >= o.x - 2 && x < o.x + (i === 6 ? 40 : o.w) + 2 && y >= o.y - 2 && y < o.y + o.h + 2);
	if (hit >= 0 && (obj === null || hit === obj)) { obj = hit; const o = L.objects[obj], dx = x - o.x, dy = y - o.y; let first = true; draw(); drag(e, m => { if (first) { mark(); first = false; } const [u, v] = spot(m); clampTo(o, u - dx, v - dy); drawStage(); }, () => draw()); return; }
	if (obj !== null && !e.button) { act(() => { const o = L.objects[obj]; o.room = sel; clampTo(o, x - o.w / 2, y - o.h / 2); }); return; }
	if (r.castle) return; const t = tool === 'erase' || e.button === 2 ? 32 : 128; let last = [x, y]; mark();
	const line = (u, v) => { const n = Math.max(1, Math.ceil(Math.max(Math.abs(u - last[0]), Math.abs(v - last[1])) / 4)); for (let i = 0; i <= n; i++) { const a = Math.floor((last[0] + (u - last[0]) * i / n) / 8), b = Math.floor((last[1] + (v - last[1]) * i / n) / 8); if (a >= 0 && a < W && b >= 0 && b < H) r.tiles[b * W + a] = t; } last = [u, v]; problems = check(); drawStage(); };
	line(x, y); drag(e, m => line(...spot(m)), () => draw());
});
$('plot').onclick = () => { tool = 'plot'; obj = null; draw(); }; $('erase').onclick = () => { tool = 'erase'; obj = null; draw(); };
$('frame').onclick = () => act(() => { const r = room(sel); r.tiles = frame(SIDES.filter(s => r.exits[s] !== NO_ROOM).join('')); });
$('del').onclick = () => act(() => { const id = sel; L.rooms = L.rooms.filter(r => r.id !== id); for (const r of L.rooms) { for (const s of SIDES) if (r.exits[s] === id) r.exits[s] = NO_ROOM; if (r.castle && r.castle.inside === id) { r.castle = null; r.tiles = frame(SIDES.filter(s => r.exits[s] !== NO_ROOM).join('')); } } L.objects.forEach(o => { if (o.room === id) o.room = NO_ROOM; }); sel = room(1) ? 1 : L.rooms[0].id; });

// ------------------------------------------------------------------ castelo
$('castle').onclick = () => {
	const r = room(sel), used = L.rooms.filter(q => q.castle && q !== r).map(q => q.castle.key), keys = [0, 1, 2, 3].filter(k => !used.includes(k)); if (!keys.length) { alert('There are four locks, and all are used.'); return; }
	options($('ckey'), keys.map(k => [k, nameOf(KEYS[k]).toLowerCase()]), r.castle ? r.castle.key : keys[0]);
	options($('cin'), [['new', 'a new room'], ...L.rooms.filter(q => q !== r && !q.castle && !L.rooms.some(c => c !== r && c.castle && c.castle.inside === q.id)).map(q => [q.id, 'room ' + label(q)])], r.castle ? r.castle.inside : 'new');
	$('crem').hidden = !r.castle; $('cok').textContent = r.castle ? 'Change castle' : 'Place castle'; $('dcastle').returnValue = ''; $('dcastle').showModal();
};
$('dcastle').onclose = () => { const r = room(sel), v = $('dcastle').returnValue; if (v === 'remove') act(() => { r.castle = null; r.tiles = frame(SIDES.filter(s => r.exits[s] !== NO_ROOM).join('')); }); if (v === 'ok') act(() => placeCastle(r, +$('ckey').value, $('cin').value)); };
function placeCastle(r, key, inside) {
	let q = inside === 'new' ? null : room(+inside);
	if (!q) { const used = p => p[1] < 0 || L.rooms.some(o => o.pos.join() === p.join()), p = [r.pos[0], r.pos[1] - 1]; while (used(p)) p[0]++; if (p[0] !== r.pos[0]) while (used(p)) p[0]++; q = addRoom(p); if (!q) return; q.color = r.color; }
	if (r.exits.n !== NO_ROOM) setExit(r, 'n', NO_ROOM, true); setExit(q, 's', NO_ROOM, true); r.castle = { key, inside: q.id }; r.tiles = GAME.castle.slice(); q.exits.s = r.id; q.tiles = q.tiles.map((t, i) => i >= 440 && i % W > 7 && i % W < 12 ? 32 : t);
}

// ------------------------------------------------------------------ itens
let art = [], editing = null;
function box() { let w = 0, h = 0; art.forEach((l, y) => l.forEach((v, x) => { if (v) { w = Math.max(w, x + 1); h = y + 1; } })); return [w, h]; }
function drawArt() { const c = $('pix').getContext('2d'), k = 14; c.fillStyle = PAL[14]; c.fillRect(0, 0, 224, 224); c.fillStyle = PAL[editing !== null && L.objects[editing].color || 1]; art.forEach((l, y) => l.forEach((v, x) => { if (v) c.fillRect(x * k, y * k, k, k); })); c.strokeStyle = '#0002'; for (let i = 0; i <= 16; i++) { c.strokeRect(i * k, 0, 0, 224); c.strokeRect(0, i * k, 224, 0); } const [w, h] = box(); c.strokeStyle = '#d00'; c.setLineDash([5, 4]); c.strokeRect(1, 1, w * k - 2, h * k - 2); c.setLineDash([]); }
const look = i => { const o = L.objects[i]; return Array.from({ length: 16 }, (_, y) => Array.from({ length: 16 }, (_, x) => o.custom ? o.custom.rows[y][x] === '#' : !!(SPR[o.sprite * 32 + (x > 7 ? 16 : 0) + y] & 0x80 >> (x & 7)))); };
function itemDialog(i) {
	editing = i; const names = { 0: 'opens the yellow lock', 1: 'opens the white lock', 2: 'opens the black lock', 19: 'opens the green lock', 3: 'the sword: kills dragons', 4: 'the magnet: pulls items', 5: 'the trophy: wins the game', 15: 'nothing: it can only be carried' };
	options($('ibase'), KINDS.map(k => [k, names[k]]), i === null ? 15 : i); $('ibase').disabled = i !== null; $('ihead').textContent = i === null ? 'New item' : 'Redraw item'; $('iname').value = i === null ? '' : nameOf(i); art = i === null ? Array.from({ length: 16 }, () => Array(16).fill(false)) : look(i); drawArt(); $('ditem').returnValue = ''; $('ditem').showModal();
}
$('newitem').onclick = () => itemDialog(null); $('edititem').onclick = () => itemDialog(obj); $('iclear').onclick = () => { art = art.map(l => l.map(() => false)); drawArt(); };
$('pix').addEventListener('pointerdown', e => { e.preventDefault(); const at = v => { const b = $('pix').getBoundingClientRect(); return [Math.floor((v.clientX - b.left) / b.width * 16), Math.floor((v.clientY - b.top) / b.height * 16)]; }, [x, y] = at(e), on = !art[y][x], put = v => { const [a, b] = at(v); if (a >= 0 && a < 16 && b >= 0 && b < 16) { art[b][a] = on; drawArt(); } }; put(e); drag(e, put); });
$('ditem').onclose = () => {
	if ($('ditem').returnValue !== 'ok') return; const [w, h] = box(); if (!w) { alert('The item has no drawing yet.'); return; }
	act(() => { const i = +$('ibase').value, o = L.objects[i]; o.custom = { name: $('iname').value.trim() || 'New item', rows: art.map(l => l.map(v => v ? '#' : '.').join('')) }; o.w = w; o.h = h; if (o.color === 14) o.color = 13; obj = i; });
};
$('orig').onclick = () => act(() => { const o = L.objects[obj], d = GAME.levels[1].objects[obj]; delete o.custom; o.w = d.w; o.h = d.h; });

// ------------------------------------------------------------------ arquivo e teclado
GAME.levels.forEach((l, i) => $('tpl').append(new Option(l.name, i))); $('tpl').append(new Option('Empty level', 'blank'));
$('tpl').onchange = () => { const v = $('tpl').value; $('tpl').value = ''; if (v === '') return; mark(); load(v === 'blank' ? blank() : GAME.levels[+v]); };
$('name').onchange = () => act(() => { L.name = $('name').value.trim() || 'My level'; });
$('save').onclick = () => { const a = document.createElement('a'); a.href = URL.createObjectURL(new Blob([JSON.stringify(L)], { type: 'application/json' })); a.download = (L.name.toLowerCase().replace(/[^a-z0-9]+/g, '-').replace(/^-|-$/g, '') || 'level') + '.json'; a.click(); setTimeout(() => URL.revokeObjectURL(a.href), 1000); };
$('open').onclick = () => $('file').click(); $('file').onchange = async () => { const f = $('file').files[0]; $('file').value = ''; if (!f) return; try { const l = JSON.parse(await f.text()); if (L) mark(); load(l); } catch (e) { alert('Could not open ' + f.name + '. ' + e.message); } };
$('undo').onclick = () => travel(past, future); $('redo').onclick = () => travel(future, past);
addEventListener('keydown', e => {
	if (/INPUT|SELECT/.test(e.target.tagName) || document.querySelector('dialog[open]')) return; const k = e.key.toLowerCase();
	if ((e.ctrlKey || e.metaKey) && k === 'z') { e.preventDefault(); e.shiftKey ? travel(future, past) : travel(past, future); } else if ((e.ctrlKey || e.metaKey) && k === 'y') { e.preventDefault(); travel(future, past); }
	else if (k === 'escape') { obj = null; draw(); } else if (k === 'delete' && obj !== null && L.objects[obj].room !== NO_ROOM) act(() => { L.objects[obj].room = NO_ROOM; });
});
(() => { try { load(JSON.parse(localStorage.getItem('adventure-level'))); } catch (e) { load(blank()); } })();
