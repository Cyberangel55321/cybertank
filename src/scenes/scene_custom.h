#ifndef SCENE_CUSTOM_H
#define SCENE_CUSTOM_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

void scene_custom_enter(void);
void scene_custom_update(float dt);
void scene_custom_render(void);
void scene_custom_feed(uint8_t amount);
bool scene_custom_select_file(const char *name);
void scene_custom_reload(void);
void scene_custom_release_buffer(void);
const char *scene_custom_current_file(void);

#ifdef __cplusplus
}
#endif

#endif
