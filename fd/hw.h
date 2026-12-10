// DM-32UV hardware for RAM programs
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
// bits of keys(): matrix row * 4 + column, then SK1, SK2, PTT
#define K_BIT(n)  (1u << (n))
#define K_1 K_BIT(3)
#define K_2 K_BIT(2)
#define K_3 K_BIT(1)
#define K_7 K_BIT(11)
#define K_9 K_BIT(9)
#define K_0 K_BIT(14)
#define K_4 K_BIT(7)
#define K_5 K_BIT(6)
#define K_6 K_BIT(5)
#define K_8 K_BIT(10)
#define K_STAR   K_BIT(15)
#define K_HASH   K_BIT(13)
#define K_GREEN  K_BIT(0)
#define K_LEFT   K_BIT(4)
#define K_RIGHT  K_BIT(8)
#define K_UP     K_BIT(16)
#define K_DOWN   K_BIT(17)
#define K_SK1    K_BIT(20)

void hw_init(void);
void hw_pin_out(uint32_t pin, int level);
void hw_pin_in(uint32_t pin);
int hw_pin_read(uint32_t pin);
void hw_delay_us(uint32_t us);
void hw_flash_pins_as_gpio(void);
void hw_idle(void);          // called during a long LCD write
void hw_puts(const char *s);   // UART
uint32_t hw_keys(void);
int hw_flipped(void);          // '*' turns the landscape picture the other way up
uint32_t hw_millis(void);
void hw_present8(const uint8_t *fb160x120, const uint16_t *pal565);   // palette indices, doubled to 320x240
#ifdef __cplusplus
}
#endif
