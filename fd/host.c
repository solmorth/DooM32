// PC check: collisions, shooting, items, exit, and a few frames as PPM
#include <string.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "game.c"

static uint8_t fb[FB_W * FB_H];
static void shot(const char *dir, const char *name)
{
	char path[256];
	snprintf(path, sizeof path, "%s/%s.ppm", dir, name);
	const uint16_t *pal = game_render(fb);
	FILE *f = fopen(path, "wb");
	fprintf(f, "P6 %d %d 255\n", FB_W, FB_H);
	for (int i = 0; i < FB_W * FB_H; i++) {
		uint16_t c = pal[fb[i]];
		fputc((c >> 11) << 3, f); fputc(((c >> 5) & 63) << 2, f); fputc((c & 31) << 3, f);
	}
	fclose(f);
}

int main(int argc, char **argv)
{
	const char *dir = argc > 1 ? argv[1] : ".";
	for (int y = 0; y < MAP; y++) {                      // every row full width, border closed
		assert(strlen(level[y]) == MAP);
		assert(cell(0, y) && cell(MAP - 1, y) && cell(y, 0) && cell(y, MAP - 1));
	}
	game_init();
	assert(enemies && enemies <= 16 && items <= 8);
	shot(dir, "start");

	for (int i = 0; i < 200; i++) game_tick(GO_BACK);    // wall behind stops us
	assert(!solid(me.p.x, me.p.y) && me.p.x >> 16 == 1);

	game_init();                                          // a zombie two cells ahead dies to the pistol
	enemies = 1;
	enemy[0].p = (vec){ me.p.x + 2 * ONE, me.p.y };
	shot(dir, "enemy");
	game_sound();
	game_tick(FIRE);
	int heard = game_sound();
	assert(heard == SFX_HIT || heard == SFX_KILL);
	assert(game_sound() == SFX_NONE);
	shot(dir, "fire");
	for (int i = 0; i < 60; i++) game_tick(i & 1 ? FIRE : 0);
	assert(enemy[0].state == DYING && me.kills == 1 && me.ammo < 40);
	shot(dir, "dead");

	game_init();                                          // left alone, an imp kills us; fire restarts
	enemies = 1;
	enemy[0] = (struct enemy){ { me.p.x + 3 * ONE, me.p.y }, 1, 45, IDLE, 0 };
	for (int i = 0; i < 2000 && !me.over; i++) game_tick(0);
	assert(me.over);
	shot(dir, "died");
	for (int i = 0; i < 40; i++) game_tick(0);
	game_tick(FIRE);
	assert(!me.over && me.hp == 100);

	enemies = 0;                                          // items and exit
	me.hp = 50;
	me.p = item[0].p;
	int had = me.ammo, type = item[0].type;
	game_tick(0);
	assert(item[0].type < 0 && (type == SPR_CLIP ? me.ammo > had : me.hp > 50));
	me.p = (vec){ 21 * ONE + ONE / 2, 21 * ONE + ONE / 2 };
	me.a = 0;
	for (int i = 0; i < 40; i++) game_tick(GO_FWD);
	assert(me.won);
	shot(dir, "won");

	for (int i = 0; i < 20000; i++) {                     // random play under ASan/UBSan
		game_tick(rand() & 127);
		if (i % 7 == 0) game_render(fb);
	}
	puts("game test OK");
	return 0;
}
