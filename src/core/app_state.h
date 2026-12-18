#ifndef APP_STATE_H
#define APP_STATE_H

#include <stdint.h>
#include <stdbool.h>
#include "board_config.h"

#ifdef __cplusplus
extern "C"
{
#endif

typedef struct
{
  uint8_t scene_index;
  uint8_t clock_theme;
  uint8_t clock_mascots;
  bool mirror_enabled;
  uint8_t brightness;
  uint32_t feed_count;
  float fps;
  char custom_name[CTAN_NAME_MAX_LEN];
} AppState;

void app_state_init_defaults(AppState *state);
AppState *app_state_get(void);

#ifdef __cplusplus
}
#endif

#endif
