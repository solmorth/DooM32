// Freedoom-asset raycaster, no hardware access: runs on the radio (main.c) and on the PC (host.c)
#include <stdint.h>
#define FB_W 160
#define FB_H 120
enum { GO_FWD = 1, GO_BACK = 2, TURN_L = 4, TURN_R = 8, STEP_L = 16, STEP_R = 32, FIRE = 64 };
void game_init(void);
int game_sound(void);                           // SFX_* since the last call, the most important one
void game_tick(unsigned go);                    // 30 per second
void game_label(uint8_t *fb, int sound);       // "SOUND n" over the picture
const uint16_t *game_render(uint8_t *fb);       // fills fb with palette indices, returns the RGB565 palette
