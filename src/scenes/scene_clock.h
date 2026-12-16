#ifndef SCENE_CLOCK_H
#define SCENE_CLOCK_H

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define CLOCK_THEME_COUNT  6
#define CLOCK_MASCOT_COUNT 4

void scene_clock_enter(void);
void scene_clock_update(float dt);
void scene_clock_render(void);
void scene_clock_feed(uint8_t amount);
void scene_clock_set_theme(uint8_t theme_id);
uint8_t scene_clock_get_theme(void);
void scene_clock_set_mascots(uint8_t mask);
uint8_t scene_clock_get_mascots(void);

#ifdef __cplusplus
}
#endif

#endif
