#include "game.h"
#include "hw.h"
#include "sound.h"

void hw_idle(void) { sound_update(); }

// Held sideways (antenna to the left): portrait right/left keys point up/down, portrait up/down point left/right.
// '*' turns picture and keys the other way up.
static unsigned controls(void)
{
	uint32_t k = hw_keys();
	int f = hw_flipped();
	uint32_t r = K_6 | K_RIGHT, l = K_4 | K_LEFT, u = K_2 | K_UP, d = K_8 | K_DOWN;
	unsigned go = 0;
	if (k & (f ? l : r)) go |= GO_FWD;
	if (k & (f ? r : l)) go |= GO_BACK;
	if (k & (f ? d : u)) go |= TURN_L;
	if (k & (f ? u : d)) go |= TURN_R;
	if (k & (f ? K_9 : K_1)) go |= STEP_L;
	if (k & (f ? K_3 : K_7)) go |= STEP_R;
	if (k & (K_5 | K_GREEN | K_SK1)) go |= FIRE;
	return go;
}

// bit n set: 4 KB block n of the program differs from what load.py sent (table at 0x10080)
static uint32_t damaged(int blocks_to_skip_at_end)
{
	extern const uint8_t __image_end[];
	const uint32_t base = 0x10000, end = (uint32_t)__image_end, *want = (const uint32_t *)(base + 0x80);
	uint32_t bad = 0;
	for (int n = 0; base + 4096 * (n + blocks_to_skip_at_end) < end; n++) {
		uint32_t sum = 0, a = base + (n ? 4096 * n : 256), stop = base + 4096 * (n + 1);
		for (; a < stop && a < end; a += 4) sum += *(const volatile uint32_t *)a;
		if (sum != want[n]) bad |= 1u << n;
	}
	return bad;
}

static void say(const char *what, uint32_t v)
{
	char s[] = " 00000000\r\n";
	for (int i = 0; i < 8; i++) s[1 + i] = "0123456789abcdef"[(v >> (28 - 4 * i)) & 15];
	hw_puts(what);
	hw_puts(s);
}

int main(void)
{
	static uint8_t fb[FB_W * FB_H];
	uint32_t at_start = damaged(0);      // before anything writes to .data
	hw_init();
	say("damaged on load", at_start);
	hw_puts("init ok\r\n");
	sound_init();
	sound_play(SFX_ITEM);            // heard once the cable is out only if you are quick; keys give more
	game_init();
	hw_puts("game ok\r\n");
	const uint16_t *pal = game_render(fb);
	hw_puts("render ok\r\n");
	hw_present8(fb, pal);
	hw_puts("present ok\r\n");
	uint32_t next = hw_millis();
	int shown = 0;                   // frames left to show the variant number
	uint32_t old = 0;
	for (int frame = 0;; frame++) {
		uint32_t bad = damaged(1);         // the last block holds .data, which changes
		if (bad != (at_start & bad)) { say("overwritten while running", bad); at_start |= bad; }
		if (frame < 3) say("frame", frame);
		unsigned go = controls();
		static uint32_t seen;
		uint32_t k = hw_keys();
		if (k != seen) say("keys", seen = k);
		if (frame < 3) hw_puts("keys ok\r\n");
		for (int n = 0; (int32_t)(hw_millis() - next) >= 0; n++, next += 33) {
			if (n == 5) { next = hw_millis(); break; }
			game_tick(go);
			sound_play(game_sound());
		}
		if (frame < 3) hw_puts("tick ok\r\n");
		uint32_t now = hw_keys();
		static int variant = 1;
		if (now & ~old & K_0) { variant = sound_next_variant(); sound_play(SFX_ITEM); shown = 30; }
		old = now;
		sound_update();
		pal = game_render(fb);
		if (shown) { shown--; game_label(fb, variant); }
		if (frame < 3) hw_puts("render ok\r\n");
		hw_present8(fb, pal);
		if (frame < 3) hw_puts("present ok\r\n");
	}
}
