#ifndef SCENE_MANAGER_H
#define SCENE_MANAGER_H

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

typedef struct
{
  const char *name;
  void (*on_enter)(void);
  void (*on_update)(float dt);
  void (*on_render)(void);
  void (*on_feed)(uint8_t amount);
} SceneDesc;

void scene_manager_init(uint8_t initial_index);
uint8_t scene_manager_count(void);
uint8_t scene_manager_current_index(void);
const char *scene_manager_current_name(void);

void scene_manager_select(uint8_t index);
void scene_manager_next(void);
void scene_manager_feed(uint8_t amount);
void scene_manager_update(float dt);
void scene_manager_render(void);

#ifdef __cplusplus
}
#endif

#endif
