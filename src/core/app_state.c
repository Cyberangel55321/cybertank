#include "core/app_state.h"

#include "board_config.h"

static AppState g_app_state;

void app_state_init_defaults(AppState *state)
{
  state->scene_index = 0;
  state->clock_theme = 0;
  state->clock_mascots = 0x0FU;
  state->mirror_enabled = (TFT_DEFAULT_MIRROR != 0);
  state->brightness = TFT_BL_DEFAULT_BRIGHTNESS;
  state->feed_count = 0;
  state->fps = 0.0f;
  state->custom_name[0] = '\0';
}

AppState *app_state_get(void)
{
  return &g_app_state;
}
