// DM-32UV hardware layer for RAM programs (register values from RadioFoundry)
#include <stdint.h>
#include <stdbool.h>
#include "st7789.h"
#include "hw.h"

#define REG(a)      (*(volatile uint32_t *)(a))
#define SYS(o)      REG(0x11000000u + (o))
#define IO_DIPLEX2  SYS(0x3C)
#define LCD(o)      REG(0x12000000u + (o))
#define UART(o)     REG(0x14030000u + (o))
static uint32_t apb_mhz = 24;    // boot ROM leaves the chip on the 24 MHz crystal

#define UART_FMT_RD(b, o)    REG((b) + (o))
#define UART_FMT_WR(b, o, v) (REG((b) + (o)) = (v))
#include "uart_format.h"

static const uint32_t bank_base[3] = { 0x14020000u, 0x14100000u, 0x14110000u };
static void rmw(uint32_t pin, uint32_t off, bool on)
{
	volatile uint32_t *r = (volatile uint32_t *)(bank_base[pin >> 5] + off);
	uint32_t bit = 1u << (pin & 31);
	*r = on ? (*r | bit) : (*r & ~bit);
}
static void pin_write(uint32_t pin, bool v) { rmw(pin, 0x00, v); }
static void pin_out(uint32_t pin, bool v) { pin_write(pin, v); rmw(pin, 0x04, true); }
static void pin_in(uint32_t pin) { rmw(pin, 0x04, false); }
static bool pin_read(uint32_t pin) { return (REG(bank_base[pin >> 5] + 0x50) >> (pin & 31)) & 1; }

// timer 2: free running, counts down at APB
static void delay_us(uint32_t us)
{
	uint32_t t0 = REG(0x14000018u);
	while (t0 - REG(0x14000018u) < us * apb_mhz) { }
}
static void delay_ms(uint32_t ms) { while (ms--) delay_us(1000); }

static void gap(void) { for (volatile int i = 0; i < 4; i++) { } }
static void bus_begin(void) { IO_DIPLEX2 &= 0xFFF80107u; }
static void bus_end(void) { gap(); }
static void bus_cmd(uint8_t c) { LCD(0) = c; gap(); }
static void bus_data(const uint8_t *d, uint32_t n) { while (n--) { LCD(4) = *d++; gap(); } }
static void bus_pixels(const uint16_t *p, uint32_t n)
{
	while (n--) { LCD(4) = *p >> 8; gap(); LCD(4) = *p++ & 0xFF; gap(); }
}
static void bus_reset(bool level) { pin_write(0x42, level); }

static const st7789_bus_t bus = { bus_begin, bus_end, bus_cmd, bus_data, bus_pixels, bus_reset, delay_ms };
static const st7789_t lcd = { &bus, 240, 320, 0xC0, true, 1 };

static void put(const char *s)
{
	while (*s) {
		while (!(UART(0x7C) & 2u)) { }
		UART(0) = (uint8_t)*s++;
	}
}


#ifndef CPU_MHZ
#define CPU_MHZ 112          // 168 hangs on this radio; 84, 24 via make run MHZ=...
#endif
// CPU_MHZ from the PLL (RadioFoundry clock.c, the on-oscillator path). We run from SRAM, so no XIP set-up
static void clock_init(void)
{
	if (CPU_MHZ == 24) return;                          // stay on the crystal
	if ((SYS(0x04) & 0x0Cu) != 0x0Cu) return;          // not on the oscillator: leave it alone
	while (!(UART(0x14) & 0x40u)) { }                  // UART empty before its clock changes
	SYS(0x00) = 0x180;
	SYS(0x10) = (SYS(0x10) & 0xFF000000u) | (1u << 18) | (28u << 6) | ((336u / CPU_MHZ) << 3) | 2u;   // 672 MHz VCO / post1 / 2
	SYS(0x28) = (7u << 16) | 6u;
	SYS(0x24) = (SYS(0x24) & ~0xFu) | 0x2u;            // APB = AHB / 2
	SYS(0x04) |= 3u;
	for (uint32_t n = 0; !(SYS(0x04) & (1u << 31)); n++)
		if (n > 2000000u) return;                       // no lock: stay at 24 MHz
	SYS(0x04) &= ~(1u << 2);
	SYS(0x04) &= ~(1u << 3);
	for (uint32_t n = 0; !(SYS(0x04) & (1u << 30)) && n < 2000000u; n++) { }
	apb_mhz = CPU_MHZ / 2;
	hrc_uart_format(0x14030000u, (CPU_MHZ / 2 * 1000000u + 921600u) / 1843200u);   // 115200
}

static void put_hex(uint32_t v)
{
	char s[9];
	for (int i = 0; i < 8; i++) s[i] = "0123456789abcdef"[(v >> (28 - 4 * i)) & 15];
	s[8] = 0;
	put(s);
}

static void io_init(void)
{
	pin_out(0x11, true);            // power latch first, so the radio stays on
	SYS(0x2C) = 0xFFFFFFFFu;        // peripheral clock gates
	SYS(0x34) = 0xFFFDFD80u;        // IO_DIPLEX0
	IO_DIPLEX2 = 0x0FC80100u;
	SYS(0x40) = 0xFEFBFFEFu;        // pulls (the keypad columns need them)
	SYS(0x44) = 0x00FFFFFFu;
	SYS(0x48) = 0x0FFFFF70u | 0x0C000000u;
	static const uint8_t low[] = { 0x23, 0x37, 0x24, 0x22, 0x35 };  // PAs, LNAs, speaker amp off
	for (unsigned i = 0; i < sizeof low; i++) pin_out(low[i], false);
	pin_out(0x46, true);            // LCD RD
	pin_out(0x42, true);            // LCD reset
	for (int c = 0; c < 4; c++) pin_in(0x31 + c);
	pin_in(0x10); pin_in(0x2B); pin_in(0x26); pin_in(0x27);

	REG(0x14000014u) = 0xFFFFFFFFu; // timer 2 load
	REG(0x1400001Cu) = 7;           // enable, periodic, masked
}

// bits 0-19 matrix (row * 4 + col), 20 SK1, 21 SK2, 22 PTT, 23 encoder A, 24 encoder B
static uint32_t read_keys(void)
{
	uint32_t keys = 0, idle = 0;
	uint32_t saved = IO_DIPLEX2;
	IO_DIPLEX2 = saved | (0x7Fu << 9);     // LCD DB0-DB6 back to GPIO: they are the keypad rows
	for (int r = 0; r < 5; r++) pin_out(0x47 + r, true);
	delay_us(5);
	for (int c = 0; c < 4; c++) idle |= (uint32_t)!pin_read(0x31 + c) << c;
	for (int r = 0; r < 5; r++) {
		pin_write(0x47 + r, false);
		delay_us(5);
		for (int c = 0; c < 4; c++)
			if (!pin_read(0x31 + c) && !(idle & (1u << c))) keys |= 1u << (r * 4 + c);
		pin_write(0x47 + r, true);
	}
	IO_DIPLEX2 = saved;
	keys |= ((idle >> 2) & 3u) << 20;      // SK1 / SK2 pull columns 3 / 4 with no row driven
	keys |= (uint32_t)!pin_read(0x2B) << 22;
	keys |= (uint32_t)pin_read(0x27) << 23;
	keys |= (uint32_t)pin_read(0x26) << 24;
	return keys;
}

void *memset(void *d, int c, __SIZE_TYPE__ n) { uint8_t *p = d; while (n--) *p++ = c; return d; }
void *memcpy(void *d, const void *v, __SIZE_TYPE__ n) { uint8_t *p = d; const uint8_t *q = v; while (n--) *p++ = *q++; return d; }

void hw_puts(const char *s) { put(s); }
void hw_pin_out(uint32_t pin, int level) { pin_out(pin, level); }
void hw_pin_in(uint32_t pin) { pin_in(pin); }
int hw_pin_read(uint32_t pin) { return pin_read(pin); }
void hw_delay_us(uint32_t us) { delay_us(us); }
void hw_flash_pins_as_gpio(void)
{
	pin_out(0x12, true);                          // data flash chip select high
	SYS(0x38) = 0xFFFFFE07u | 0x38000000u;        // IO_DIPLEX1 as RadioFoundry sets it
}
__attribute__((weak)) void hw_idle(void) { }

void hw_fault(uint32_t pc, uint32_t psr, uint32_t lr, uint32_t sp)     // called from the vector table in start.S
{
	for (int n = 0; n < 3; n++) {          // the first copy tends to arrive garbled
		delay_ms(200);
		put("\r\nFAULT vector "); put_hex((psr >> 16) & 0xFF);
		put(" pc "); put_hex(pc);
		put(" lr "); put_hex(lr);
		put(" sp "); put_hex(sp);
		put("\r\n");
	}
}

void hw_init(void)
{
	io_init();
	put("DM32DOOM start\r\n");
	// the watchdog (RadioFoundry turns it off first thing): report what the boot ROM left, then off
	put("wdt "); put_hex(REG(0x14010010u)); put("\r\n");
	REG(0x14010000u) = 0x5ADA7200u;
	REG(0x14010010u) = 0;
	REG(0x14010000u) = 0;
	clock_init();
	put("cpu MHz 0x"); put_hex(CPU_MHZ); put("\r\n");
	LCD(0x10) = 0x303u;
	LCD(0x28) |= 1u;
	for (uint32_t n = 100000; n && !(LCD(0x28) & 2u); n--) { }
	st7789_init(&lcd);
	{ uint8_t m = 0xA0; bus_begin(); bus_cmd(0x36); bus_data(&m, 1); bus_end(); }
	SYS(0x34) |= 1u << 17;                 // PTA15 from PWM0 to GPIO
	pin_out(0x0F, true);                   // backlight
}

uint32_t hw_millis(void)                   // timer 2 wraps every 51 s at 84 MHz, so accumulate
{
	static uint32_t last, rest, ms;
	uint32_t now = ~REG(0x14000018u), per_ms = apb_mhz * 1000u;
	rest += now - last;
	last = now;
	ms += rest / per_ms;
	rest %= per_ms;
	return ms;
}

// radio turned counter-clockwise (antenna to the left) by default; '*' for the other way
static int flipped;
static void landscape(void)
{
	uint8_t m = flipped ? 0x60 : 0xA0;
	bus_begin();
	bus_cmd(0x36); bus_data(&m, 1);
	bus_end();
}
int hw_flipped(void) { return flipped; }

static int fast = 1;   // LCD writes without the settle loop (user: smoother, picture fine); '#' toggles it back

uint32_t hw_keys(void)
{
	static uint32_t prev;
	uint32_t k = read_keys();
	if (k & ~prev & K_HASH) fast = !fast;
	if (k & ~prev & K_STAR) { flipped = !flipped; landscape(); }
	prev = k;
	if (pin_read(0x10)) pin_write(0x11, false);      // knob turned off: release the latch
	return k;
}

static void report(uint32_t t0)    // fps and LCD time on the UART every 20 frames
{
	static uint32_t frames, lcd_ms, t_report;
	lcd_ms += hw_millis() - t0;
	if (++frames == 20) {
		uint32_t now = hw_millis(), period = (now - t_report) / 20;
		char m[] = "fps 00 frame 000 ms lcd 000 ms fast 0\r\n";
		uint32_t v[3] = { period ? 1000 / period : 0, period, lcd_ms / 20 };
		m[4] += v[0] / 10 % 10; m[5] += v[0] % 10;
		m[13] += v[1] / 100 % 10; m[14] += v[1] / 10 % 10; m[15] += v[1] % 10;
		m[24] += v[2] / 100 % 10; m[25] += v[2] / 10 % 10; m[26] += v[2] % 10;
		m[35] += fast;
		put(m);
		frames = lcd_ms = 0;
		t_report = now;
	}
}

void hw_present8(const uint8_t *fb, const uint16_t *pal)
{
	static uint16_t row[320];
	uint32_t t0 = hw_millis();
	uint8_t xs[4] = { 0, 0, 319 >> 8, 319 & 0xFF }, ys[4] = { 0, 0, 0, 239 };
	bus_begin();
	bus_cmd(0x2A); bus_data(xs, 4);
	bus_cmd(0x2B); bus_data(ys, 4);
	bus_cmd(0x2C);
	for (int y = 0; y < 120; y++, fb += 160) {
		if (!(y & 7)) hw_idle();
		for (int x = 0; x < 160; x++) row[2 * x] = row[2 * x + 1] = pal[fb[x]];
		for (int twice = 0; twice < 2; twice++)
			if (fast)
				for (int x = 0; x < 320; x++) { LCD(4) = row[x] >> 8; LCD(4) = row[x] & 0xFF; }
			else
				bus_pixels(row, 320);
	}
	bus_end();
	report(t0);
}
