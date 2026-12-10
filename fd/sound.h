#include <stdint.h>
enum { SFX_NONE, SFX_ITEM, SFX_SHOT, SFX_HIT, SFX_KILL, SFX_HURT, SFX_WIN, SFX_DIE };
void sound_init(void);
void sound_play(int sfx);
void sound_update(void);          // call often: effects step every 30 ms
int sound_next_variant(void);     // 1-based number of the audio routing now in use
