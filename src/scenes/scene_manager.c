#include "scenes/scene_manager.h"

#include <stdio.h>
#include "board_config.h"
#include "core/app_state.h"
#include "drivers/display_driver.h"
#include "scenes/scene_3d_tree.h"
#include "scenes/scene_fish_tank.h"
#include "scenes/scene_clock.h"
#include "scenes/scene_custom.h"

static const SceneDesc k_scenes[] =
{
  {"3D TREE",  scene_3d_tree_enter,   scene_3d_tree_update,   scene_3d_tree_render,   scene_3d_tree_feed},
  {"3D FISH",  scene_fish_tank_enter, scene_fish_tank_update, scene_fish_tank_render, scene_fish_tank_feed},
  {"CLOCK",    scene_clock_enter,     scene_clock_update,     scene_clock_render,     scene_clock_feed},
  {"CUSTOM",   scene_custom_enter,    scene_custom_update,    scene_custom_render,    scene_custom_feed},
};

#define SCENE_COUNT  ((uint8_t)(sizeof(k_scenes) / sizeof(k_scenes[0])))

static uint8_t g_current_index = 0;

void scene_manager_init(uint8_t initial_index)
{
  if (initial_index >= SCENE_COUNT)
    initial_index = 0;

  g_current_index = initial_index;
  if (k_scenes[g_current_index].on_enter != NULL)
    k_scenes[g_current_index].on_enter();
}

uint8_t scene_manager_count(void)
{
  return SCENE_COUNT;
}

uint8_t scene_manager_current_index(void)
{
  return g_current_index;
}

const char *scene_manager_current_name(void)
{
  return k_scenes[g_current_index].name;
}

void scene_manager_select(uint8_t index)
{
  if (index >= SCENE_COUNT)
    index = 0;

  g_current_index = index;
  if (k_scenes[g_current_index].on_enter != NULL)
    k_scenes[g_current_index].on_enter();
}

void scene_manager_next(void)
{
  uint8_t next_index = (uint8_t)((g_current_index + 1) % SCENE_COUNT);
  scene_manager_select(next_index);
}

void scene_manager_feed(uint8_t amount)
{
  if (k_scenes[g_current_index].on_feed != NULL)
    k_scenes[g_current_index].on_feed(amount);
}

void scene_manager_update(float dt)
{
  if (k_scenes[g_current_index].on_update != NULL)
    k_scenes[g_current_index].on_update(dt);
}

void scene_manager_render(void)
{
  if (k_scenes[g_current_index].on_render != NULL)
    k_scenes[g_current_index].on_render();

#if SHOW_FPS_OVERLAY
  {
    AppState *state = app_state_get();
    char fps_text[16];
    int x = PRISM_SAFE_MARGIN_PX + 2;
    int y = PRISM_SAFE_MARGIN_PX + 2;
    snprintf(fps_text, sizeof(fps_text), "%2.0f FPS", state->fps);
    display_fill_rect(x, y, 40, 11, COLOR_BLACK);
    display_draw_small_text(x + 2, y + 2, fps_text, COLOR_YELLOW);
  }
#endif
}
