#include "game.h"
#include "assets.h"
#include "sound.h"

#define VIEW_H  104             // rows above the status bar
#define MID     (VIEW_H / 2)
#define FOC     121             // pixels: one cell seen from one cell away
#define PLANE   43329           // (FB_W / 2) / FOC in Q16
#define UNIT    80              // sprite pixels per cell
#define ONE     65536
#define N       1024            // angle steps per turn
#define MAP     24
#define KEYCOL  255

static const char level[MAP][MAP + 1] = {
	"111111111111111111111111",
	"1......1.......2......a1",
	"1.P....1.......2...i...1",
	"1......1...z...2.......1",
	"1..................z...1",
	"1......1.......2.......1",
	"111..1111..m...222..2221",
	"1......1.......3.......1",
	"1..a...1...33..3...i...1",
	"1......1...33..........1",
	"1..z...........3.......1",
	"1......1.......3..m....1",
	"11111111111..1133333..33",
	"4..........z.....4.....4",
	"4...44...........4.....4",
	"4...44.......i...4.....4",
	"4................4..z..4",
	"4......a.........4.....4",
	"4444..4444444..4444..444",
	"4......4.......4.......4",
	"4..m...4...i...4...z...4",
	"4..z.......z.......a...5",
	"4......4.......4...i...4",
	"444444444444444444444444",
};

typedef struct { int32_t x, y; } vec;
enum { IDLE, WALK, ATTACK, PAIN, DYING };
static struct enemy { vec p; int type, hp, state, t; } enemy[16];
static struct item { vec p; int type; } item[8];       // type = sprite number, -1 = taken
static int enemies, items;
static struct { vec p; uint32_t a; int hp, ammo, cool, hurt, over, won, wait, kills, bob; } me;
static int32_t sine[N];
static uint32_t seed = 2463534242u, ticks;

static int noise;
static void sfx(int s) { if (s > noise) noise = s; }
int game_sound(void) { int s = noise; noise = SFX_NONE; return s; }
static int rnd(int n) { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed % (unsigned)n; }
static int32_t sin_a(uint32_t a) { return sine[a & (N - 1)]; }
static int32_t cos_a(uint32_t a) { return sine[(a + N / 4) & (N - 1)]; }
static int32_t mul(int32_t a, int32_t b) { return (int32_t)(((int64_t)a * b) >> 16); }
static int32_t iabs(int32_t v) { return v < 0 ? -v : v; }

static int cell(int x, int y)
{
	if ((unsigned)x >= MAP || (unsigned)y >= MAP) return 1;
	char c = level[y][x];
	return c >= '1' && c <= '5' ? c - '0' : 0;
}
static int solid(int32_t x, int32_t y) { return cell(x >> 16, y >> 16); }

// returns the wall type that stopped the move, 0 if none
static int slide(vec *p, int32_t dx, int32_t dy)
{
	const int32_t r = ONE / 4;
	int wx = solid(p->x + dx + (dx > 0 ? r : -r), p->y);
	if (!wx) p->x += dx;
	int wy = solid(p->x, p->y + dy + (dy > 0 ? r : -r));
	if (!wy) p->y += dy;
	return wx == 5 || wy == 5 ? 5 : wx | wy;
}

static int32_t dist(vec a, vec b)      // octagonal approximation, a few percent
{
	int32_t x = iabs(a.x - b.x), y = iabs(a.y - b.y);
	return x > y ? x + y / 2 - x / 16 : y + x / 2 - y / 16;
}

static int sees(vec a, vec b)
{
	int n = dist(a, b) / (ONE / 8) + 1;
	for (int i = 1; i < n; i++)
		if (solid(a.x + (b.x - a.x) / n * i, a.y + (b.y - a.y) / n * i)) return 0;
	return 1;
}

void game_init(void)
{
	// sine by recurrence, as in a Goertzel oscillator: no libm, no float
	int64_t prev = 0, cur = 6588356, k = 2 * 1073721611LL;
	for (int i = 1; i < N; i++) {
		sine[i] = (int32_t)(cur >> 14);
		int64_t next = ((k * cur) >> 30) - prev;
		prev = cur;
		cur = next;
	}
	enemies = items = 0;
	for (int y = 0; y < MAP; y++)
		for (int x = 0; x < MAP; x++) {
			char c = level[y][x];
			vec p = { x * ONE + ONE / 2, y * ONE + ONE / 2 };
			if (c == 'P') me.p = p;
			if (c == 'z' || c == 'i') enemy[enemies++] = (struct enemy){ p, c == 'i', c == 'i' ? 45 : 20, IDLE, 0 };
			if (c == 'm' || c == 'a') item[items++] = (struct item){ p, c == 'm' ? SPR_MEDKIT : SPR_CLIP };
		}
	me.a = 0;
	me.hp = 100;
	me.ammo = 40;
	me.cool = me.hurt = me.over = me.won = me.wait = me.kills = me.bob = 0;
}

static void hurt(int dmg)
{
	me.hp -= dmg;
	me.hurt = 6;
	sfx(SFX_HURT);
	if (me.hp <= 0) { me.hp = 0; me.over = 1; me.wait = 30; sfx(SFX_DIE); }
}

// camera space of a point: depth along the view, side positive to the right
static void camera(vec p, int32_t *depth, int32_t *side)
{
	int32_t dx = p.x - me.p.x, dy = p.y - me.p.y, c = cos_a(me.a), s = sin_a(me.a);
	*depth = mul(dx, c) + mul(dy, s);
	*side = mul(dy, c) - mul(dx, s);
}

static void shoot(void)
{
	if (!me.ammo) return;
	me.ammo--;
	me.cool = 12;
	sfx(SFX_SHOT);
	struct enemy *hit = 0;
	int32_t best = 0x7FFFFFFF;
	for (int i = 0; i < enemies; i++) {
		struct enemy *e = &enemy[i];
		if (e->state == DYING) continue;
		if (e->state == IDLE && dist(e->p, me.p) < 8 * ONE) e->state = WALK;   // the bang wakes them
		int32_t d, s;
		camera(e->p, &d, &s);
		if (d > 0 && d < best && iabs(s) < ONE / 4 + d / 32 && sees(me.p, e->p)) { best = d; hit = e; }
	}
	if (!hit) return;
	hit->hp -= 10 + rnd(8);
	hit->state = hit->hp > 0 ? PAIN : DYING;
	hit->t = 0;
	if (hit->hp <= 0) me.kills++;
	sfx(hit->hp > 0 ? SFX_HIT : SFX_KILL);
}

static void think(struct enemy *e)
{
	e->t++;
	if (e->state == DYING) return;
	int32_t d = dist(e->p, me.p);
	switch (e->state) {
	case IDLE:
		if (d < 9 * ONE && sees(e->p, me.p)) { e->state = WALK; e->t = 0; }
		break;
	case PAIN:
		if (e->t > 8) { e->state = WALK; e->t = 0; }
		break;
	case ATTACK:
		if (e->t == 10 && sees(e->p, me.p)) {
			if (e->type) { if (d < ONE + ONE / 4) hurt(8 + rnd(10)); }          // imp claws
			else if (rnd(8) > (d >> 16)) hurt(3 + rnd(8));                      // zombie shoots
		}
		if (e->t > 18) { e->state = WALK; e->t = 0; }
		break;
	case WALK: {
		int reach = e->type ? d < ONE : d < 7 * ONE && e->t > 25 && !rnd(20) && sees(e->p, me.p);
		if (reach && e->t > 6) { e->state = ATTACK; e->t = 0; break; }
		if (d > ONE * 3 / 4) {
			int32_t v = e->type ? ONE / 18 : ONE / 40;
			slide(&e->p, iabs(me.p.x - e->p.x) < v ? 0 : me.p.x > e->p.x ? v : -v,
			             iabs(me.p.y - e->p.y) < v ? 0 : me.p.y > e->p.y ? v : -v);
		}
		break;
	}
	}
}

void game_tick(unsigned go)
{
	static unsigned prev;
	unsigned pressed = go & ~prev;
	prev = go;
	ticks++;
	if (me.over || me.won) {
		if (me.wait) me.wait--;
		else if (pressed & FIRE) game_init();
		return;
	}
	if (go & TURN_L) me.a -= 12;
	if (go & TURN_R) me.a += 12;
	int32_t fx = cos_a(me.a) / 10, fy = sin_a(me.a) / 10;
	int hit = 0;
	if (go & GO_FWD)  hit |= slide(&me.p, fx, fy) == 5;
	if (go & GO_BACK) hit |= slide(&me.p, -fx, -fy) == 5;
	if (go & STEP_L)  hit |= slide(&me.p, fy, -fx) == 5;
	if (go & STEP_R)  hit |= slide(&me.p, -fy, fx) == 5;
	if (hit) { me.won = 1; me.wait = 30; sfx(SFX_WIN); }
	if (go & (GO_FWD | GO_BACK | STEP_L | STEP_R)) me.bob += 40;
	if (me.cool) me.cool--;
	if (me.hurt) me.hurt--;
	if ((go & FIRE) && !me.cool) shoot();
	for (int i = 0; i < enemies; i++) think(&enemy[i]);
	for (int i = 0; i < items; i++) {
		if (item[i].type < 0 || dist(item[i].p, me.p) > ONE / 2) continue;
		if (item[i].type == SPR_CLIP) me.ammo += 10;
		else if (me.hp < 100) me.hp = me.hp > 75 ? 100 : me.hp + 25;
		else continue;
		item[i].type = -1;
		sfx(SFX_ITEM);
	}
}

// ---- drawing ----

static int32_t zbuf[FB_W];
static int light(int32_t d, int extra) { int l = (d >> 16) * 3 + extra; return l > 31 ? 31 : l; }

static void column(uint8_t *fb, int x)
{
	int32_t cam = (2 * x + 1 - FB_W) * PLANE / FB_W;
	int32_t dx = cos_a(me.a), dy = sin_a(me.a);
	int32_t rx = dx - mul(dy, cam), ry = dy + mul(dx, cam);
	// DDA: dd = distance along the ray between two grid lines of one axis
	uint32_t ddx = rx ? 0xFFFFFFFFu / (uint32_t)iabs(rx) : 0x7FFFFFFF;
	uint32_t ddy = ry ? 0xFFFFFFFFu / (uint32_t)iabs(ry) : 0x7FFFFFFF;
	uint64_t sx = ((uint64_t)(rx < 0 ? me.p.x & 0xFFFF : ONE - (me.p.x & 0xFFFF)) * ddx) >> 16;
	uint64_t sy = ((uint64_t)(ry < 0 ? me.p.y & 0xFFFF : ONE - (me.p.y & 0xFFFF)) * ddy) >> 16;
	int mx = me.p.x >> 16, my = me.p.y >> 16, side, wall;
	int32_t d;
	do {
		if (sx < sy) { d = (int32_t)sx; sx += ddx; mx += rx < 0 ? -1 : 1; side = 0; }
		else         { d = (int32_t)sy; sy += ddy; my += ry < 0 ? -1 : 1; side = 1; }
		wall = cell(mx, my);
	} while (!wall);
	if (d < ONE / 16) d = ONE / 16;
	zbuf[x] = d;

	int h = (FOC << 16) / d, top = MID - h / 2;
	int u = ((side ? me.p.x + mul(d, rx) : me.p.y + mul(d, ry)) >> 10) & 63;
	if (side ? ry > 0 : rx < 0) u = 63 - u;      // so signs read the right way round
	const uint8_t *tex = walls[wall - 1] + u, *shade = colormap + 256 * light(d, side * 4);
	uint32_t v = 0, step = (64u << 16) / (uint32_t)(h ? h : 1);
	if (top < 0) v = (uint32_t)-top * step;
	uint8_t *p = fb + x;
	for (int y = 0; y < VIEW_H; y++, p += FB_W) {
		if (y >= top && y < top + h) {
			*p = shade[tex[((v >> 16) & 63) * 64]];
			v += step;
		} else {
			int r = y < MID ? MID - y : y - MID + 1;
			int l = (FOC / 2) * 3 / r;
			*p = colormap[256 * (l > 31 ? 31 : l) + (y < MID ? 101 : 70)];
		}
	}
}

// patch n, source step in Q16 sprite pixels per screen pixel, clipped by the view and optionally by walls
static void blit(uint8_t *fb, int n, int left, int top, uint32_t step, int32_t depth, int clip_h, const uint8_t *shade)
{
	int w = (int)(((uint32_t)sprites[n].w << 16) / step), h = (int)(((uint32_t)sprites[n].h << 16) / step);
	for (int x = left < 0 ? -left : 0; x < w && left + x < FB_W; x++) {
		if (depth && depth >= zbuf[left + x]) continue;
		const uint8_t *src = sprites[n].px + ((x * step) >> 16);
		for (int y = top < 0 ? -top : 0; y < h && top + y < clip_h; y++) {
			uint8_t c = src[((y * step) >> 16) * sprites[n].w];
			if (c != KEYCOL) fb[(top + y) * FB_W + left + x] = shade ? shade[c] : c;
		}
	}
}

static void thing(uint8_t *fb, int n, vec p)
{
	int32_t d, s;
	camera(p, &d, &s);
	if (d < ONE / 4) return;
	uint32_t step = (uint32_t)d * UNIT / FOC;
	int sx = FB_W / 2 + (int)((int64_t)s * FOC / d);
	int floor = MID + (FOC << 15) / d;
	blit(fb, n, sx - (int)(((int32_t)sprites[n].lo << 16) / (int32_t)step),
	     floor - (int)(((int32_t)sprites[n].to << 16) / (int32_t)step), step, d, VIEW_H, colormap + 256 * light(d, 0));
}

static int enemy_frame(const struct enemy *e)
{
	int base = e->type ? SPR_IMP : SPR_ZOMBIE;
	switch (e->state) {
	case ATTACK: return base + 4;
	case PAIN:   return base + 5;
	case DYING:  return base + 6 + (e->t > 12 ? 2 : e->t / 6 > 1 ? 1 : e->t / 6);
	case WALK:   return base + ((e->t >> 3) & 3);
	default:     return base;
	}
}

static void number(uint8_t *fb, int right, int v)
{
	do {
		int n = SPR_DIGIT + v % 10;
		right -= sprites[n].w;
		blit(fb, n, right, VIEW_H, ONE, 0, FB_H, 0);
		v /= 10;
	} while (v);
}

static void text(uint8_t *fb, int y, const char *s)
{
	int w = 0;
	for (const char *c = s; *c; c++) w += *c == ' ' ? 4 : sprites[SPR_FONT + *c - 33].w;
	for (int x = (FB_W - w) / 2; *s; s++) {
		if (*s == ' ') { x += 4; continue; }
		int n = SPR_FONT + *s - 33;
		blit(fb, n, x, y, ONE, 0, FB_H, 0);
		x += sprites[n].w;
	}
}

void game_label(uint8_t *fb, int sound)
{
	char s[] = "SOUND 0";
	s[6] += sound;
	text(fb, 8, s);
}

const uint16_t *game_render(uint8_t *fb)
{
	for (int x = 0; x < FB_W; x++) column(fb, x);

	// things, far to near
	struct { int32_t d; vec p; int n; } list[24];
	int count = 0;
	for (int i = 0; i < enemies + items; i++) {
		vec p = i < enemies ? enemy[i].p : item[i - enemies].p;
		int n = i < enemies ? enemy_frame(&enemy[i]) : item[i - enemies].type;
		if (n < 0) continue;
		int32_t d, s;
		camera(p, &d, &s);
		int j = count++;
		for (; j && list[j - 1].d < d; j--) list[j] = list[j - 1];
		list[j].d = d;
		list[j].p = p;
		list[j].n = n;
	}
	for (int i = 0; i < count; i++) thing(fb, list[i].n, list[i].p);

	// weapon: Doom's own offsets are for 320x200, we draw at half that
	int gun = SPR_GUN + (me.cool > 6), bob = (sin_a(me.bob) * 3) >> 16;
	int gx = -sprites[gun].lo / 2 - 2 + bob, gy = VIEW_H - sprites[gun].h / 2 + 4 + (bob < 0 ? -bob : bob);
	if (me.cool > 8) {
		const int f = SPR_GUN + 2;
		blit(fb, f, -sprites[f].lo / 2 - 2 + bob, gy + (sprites[gun].to - sprites[f].to) / 2, 2 * ONE, 0, VIEW_H, 0);
	}
	blit(fb, gun, gx, gy, 2 * ONE, 0, VIEW_H, 0);

	for (int i = VIEW_H * FB_W; i < FB_H * FB_W; i++) fb[i] = 0;
	blit(fb, SPR_MEDKIT, 2, VIEW_H, ONE * 5 / 4, 0, FB_H, 0);
	number(fb, 72, me.hp);
	blit(fb, SPR_CLIP, 100, VIEW_H, ONE, 0, FB_H, 0);
	number(fb, 156, me.ammo);

	if (me.over) text(fb, 40, "YOU DIED");
	if (me.won) text(fb, 40, "LEVEL COMPLETE!");
	if ((me.over || me.won) && !me.wait) text(fb, 56, "PRESS FIRE");
	return me.hurt || me.over ? pal1 : pal0;
}
