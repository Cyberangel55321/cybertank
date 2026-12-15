#include "scenes/scene_manager.h"

#include <stdio.h>
#include "board_config.h"
#include "core/app_state.h"
#include "drivers/display_driver.h"
#include "scenes/scene_3d_tree.h"
#include "scenes/scene_fish_tank.h"

static float g_demo_phase = 0.0f;

static void stub_enter(void)
{
  g_demo_phase = 0.0f;
}

static void stub_update(float dt)
{
  g_demo_phase += dt * 120.0f;
  if (g_demo_phase > 180.0f)
    g_demo_phase -= 180.0f;
}

static void stub_feed(uint8_t amount)
{
  AppState *state = app_state_get();
  state->feed_count += amount;
}

static void render_stub_card(const char *title, uint16_t accent_color)
{
  AppState *state = app_state_get();
  char info[32];
  int bar_x = PRISM_SAFE_MARGIN_PX + 10 + (int)g_demo_phase;

  if (bar_x > SCREEN_WIDTH - PRISM_SAFE_MARGIN_PX - 26)
    bar_x = SCREEN_WIDTH - PRISM_SAFE_MARGIN_PX - 26;

  snprintf(info, sizeof(info), "FEED:%lu FPS:%.0f",
           (unsigned long)state->feed_count, state->fps);

  display_clear(COLOR_BLACK);
  display_draw_safe_area(accent_color);
  display_fill_rect(bar_x, SCREEN_HEIGHT - PRISM_SAFE_MARGIN_PX - 22, 16, 8, accent_color);
  display_draw_centered_text(title, info, accent_color, COLOR_BLACK);
}

static void render_scene_clock_stub(void)
{
  render_stub_card("2: CLOCK", COLOR_YELLOW);
}

static const SceneDesc k_scenes[] =
{
  {"3D TREE",  scene_3d_tree_enter,   scene_3d_tree_update,   scene_3d_tree_render,   scene_3d_tree_feed},
  {"3D FISH",  scene_fish_tank_enter, scene_fish_tank_update, scene_fish_tank_render, scene_fish_tank_feed},
  {"CLOCK",    stub_enter,            stub_update,            render_scene_clock_stub, stub_feed},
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
