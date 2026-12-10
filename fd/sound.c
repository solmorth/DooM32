// PC-speaker style effects from the FD6818's tone generator. No transmission: PA selects stay low and the chip is
// never put in a TX state. Register tables and bus protocol from RadioFoundry (MIT).
#include "hw.h"
#include "sound.h"

#define FD_CLK 0x07
#define FD_DATA 0x08
#define FD_CS 0x18
#define SPK_SOURCE 0x2F          // 1 = FD6818 audio to the speaker
#define AMP_EN 0x35

static const struct { uint8_t reg; uint16_t val; } tables[] = {
	{ 0x00, 0x8000 }, { 0x00, 0x0000 }, { 0x37, 0x1D0F }, { 0x13, 0x03BE }, { 0x12, 0x037B }, { 0x11, 0x027B },
	{ 0x10, 0x007A }, { 0x14, 0x0019 }, { 0x49, 0x2A38 }, { 0x7B, 0x8420 }, { 0x48, 0x33EF }, { 0x1F, 0x5454 },
	{ 0x25, 0xC1BA }, { 0x77, 0x88EF }, { 0x3E, 0xA037 }, { 0x13, 0x037E }, { 0x7D, 0xE35E }, { 0x33, 0xFE00 },
	{ 0x34, 0x0009 }, { 0x33, 0xFC00 }, { 0x34, 0x0019 }, { 0x10, 0x007A }, { 0x11, 0x027B }, { 0x12, 0x037B },
	{ 0x13, 0x03BE }, { 0x14, 0x0019 }, { 0x1F, 0x5454 }, { 0x30, 0xBFF1 }, { 0x37, 0x1D1F }, { 0x3E, 0xA037 }, { 0x47, 0x0100 }, { 0x48, 0xBBBF },
	{ 0x49, 0x2A38 }, { 0x4E, 0x4708 }, { 0x4F, 0x302F }, { 0x52, 0x028F }, { 0x7B, 0x8420 },
	{ 0x09, 0x006F }, { 0x09, 0x106B }, { 0x09, 0x2067 }, { 0x09, 0x3062 }, { 0x09, 0x4050 }, { 0x09, 0x5047 },
	{ 0x09, 0x603A }, { 0x09, 0x702C }, { 0x09, 0x8041 }, { 0x09, 0x9037 }, { 0x09, 0xA025 }, { 0x09, 0xB017 },
	{ 0x09, 0xC0E4 }, { 0x09, 0xD0CB }, { 0x09, 0xE0B5 }, { 0x09, 0xF09F },
	{ 0x47, 0x0000 }, { 0x13, 0x037E }, { 0x47, 0x6042 }, { 0x7E, 0x302E }, { 0x2B, 0xC000 }, { 0x43, 0x3028 },
	{ 0x78, 0x6968 }, { 0x30, 0x0000 }, { 0x38, 0xBA00 }, { 0x39, 0x00DB }, { 0x32, 0x0244 }, { 0x07, 0x0470 },
	{ 0x07, 0x21CE }, { 0x51, 0x0000 }, { 0x3F, 0x0000 }, { 0x37, 0x1F0F }, { 0x30, 0x0000 }, { 0x30, 0xBFF1 },
	{ 0x47, 0x6042 }, { 0x48, 0xBBBF },
};

static void bits(uint32_t v, int n)
{
	while (n--) {
		hw_pin_out(FD_CLK, 0);
		hw_pin_out(FD_DATA, (v >> n) & 1);
		hw_delay_us(1);
		hw_pin_out(FD_CLK, 1);
		hw_delay_us(1);
	}
}

static void wr(uint8_t reg, uint16_t val)
{
	hw_pin_out(FD_CS, 0);
	bits((uint32_t)(reg & 0x7F) << 16 | val, 24);
	hw_pin_out(FD_CLK, 0);
	hw_pin_out(FD_CS, 1);
}

static uint16_t rd(uint8_t reg)
{
	uint16_t v = 0;
	hw_pin_out(FD_CS, 0);
	bits(reg | 0x80u, 8);
	hw_pin_out(FD_CLK, 0);
	hw_pin_in(FD_DATA);
	hw_delay_us(2);
	for (int i = 0; i < 16; i++) {
		hw_pin_out(FD_CLK, 0);
		hw_delay_us(1);
		hw_pin_out(FD_CLK, 1);
		v = (uint16_t)(v << 1 | hw_pin_read(FD_DATA));
		hw_delay_us(1);
	}
	hw_pin_out(FD_CLK, 0);
	hw_pin_out(FD_CS, 1);
	return v;
}

// AF output word (0x47) and chip state (0x30) that might put the tone on the speaker: '0' tries the next one
static const struct { uint16_t af, state; } variants[] = {
	{ 0x0340, 0x0302 }, { 0x6342, 0x0302 }, { 0x7840, 0x0302 },     // audio DAC and tone DSP only
	{ 0x0340, 0xBFF1 }, { 0x7840, 0xBFF1 }, { 0x0140, 0xBFF1 },     // receiver on (6 also plays its noise)
};
#define VARIANTS (int)(sizeof variants / sizeof variants[0])
static int variant;

static const uint16_t shot[] = { 900, 450, 220, 140, 90, 0 };
static const uint16_t hit[] = { 600, 300, 500, 250, 0 };
static const uint16_t kill[] = { 500, 420, 340, 260, 200, 150, 110, 80, 0 };
static const uint16_t hurt[] = { 220, 150, 220, 150, 0 };
static const uint16_t item[] = { 800, 1200, 1600, 0 };
static const uint16_t win[] = { 523, 523, 659, 659, 784, 784, 1047, 1047, 1047, 1047, 0 };
static const uint16_t die[] = { 400, 350, 300, 260, 220, 190, 160, 130, 110, 90, 80, 80, 0 };
static const uint16_t *const effects[] = { 0, item, shot, hit, kill, hurt, win, die };   // order of SFX_*

static const uint16_t *seq;
static uint32_t began, step = ~0u;
static int playing;                // SFX_* now sounding, higher interrupts lower

static void quiet(void)
{
	hw_pin_out(AMP_EN, 0);
	wr(0x70, 0);
	playing = SFX_NONE;
	seq = 0;
}

void sound_play(int sfx)
{
	if (sfx == SFX_NONE || sfx < playing) return;
	playing = sfx;
	seq = effects[sfx];
	began = hw_millis();
	step = ~0u;
}

void sound_update(void)
{
	if (!seq) return;
	uint32_t at = (hw_millis() - began) / 30;
	if (at == step) return;
	uint32_t i = step == ~0u ? 0 : step;
	while (i < at && seq[i]) i++;          // never run past the end
	step = at;
	if (!seq[i]) { quiet(); return; }
	wr(0x71, (uint16_t)(seq[i] * 338311u >> 15));
	wr(0x70, 0x8000 | 0x30 << 8);
	hw_pin_out(AMP_EN, 1);
}

static void select_variant(void)
{
	wr(0x30, 0);
	wr(0x30, variants[variant].state);
	wr(0x47, variants[variant].af);
}

int sound_next_variant(void)
{
	quiet();
	variant = (variant + 1) % VARIANTS;
	select_variant();
	return variant + 1;
}

void sound_init(void)
{
	hw_flash_pins_as_gpio();       // FD6818 chip select shares that mux; the flash itself stays deselected
	hw_pin_out(FD_CS, 1);
	hw_pin_out(FD_CLK, 0);
	wr(tables[0].reg, tables[0].val);      // soft reset
	hw_delay_us(10000);
	for (unsigned i = 1; i < sizeof tables / sizeof tables[0]; i++) wr(tables[i].reg, tables[i].val);
	select_variant();
	char s[] = "fd6818 reg30 0000\r\n";
	uint16_t v = rd(0x30);
	for (int i = 0; i < 4; i++) s[13 + i] = "0123456789abcdef"[(v >> (12 - 4 * i)) & 15];
	hw_puts(s);
	hw_pin_out(SPK_SOURCE, 1);
	quiet();
}
