#include <Arduino.h>

#include "board_config.h"
#include "core/app_state.h"
#include "core/storage.h"
#include "drivers/display_driver.h"
#include "drivers/button_driver.h"
#include "scenes/scene_manager.h"

#define FPS_REPORT_MS  2000UL

static uint32_t g_last_frame_us = 0;
static uint32_t g_last_fps_ms = 0;
static uint32_t g_frame_count = 0;

static void handle_button_event(ButtonEvent event)
{
  AppState *state = app_state_get();

  if (event == BTN_EVENT_SINGLE_CLICK)
  {
    scene_manager_feed(1);
    Serial.printf("[S2.2] Feed +1 -> total=%lu\n", (unsigned long)state->feed_count);
  }
  else if (event == BTN_EVENT_DOUBLE_CLICK)
  {
    scene_manager_feed(2);
    Serial.printf("[S2.2] Feed +2 -> total=%lu\n", (unsigned long)state->feed_count);
  }
  else if (event == BTN_EVENT_LONG_PRESS)
  {
    scene_manager_next();
    state->scene_index = scene_manager_current_index();
    storage_save_state(state);
    Serial.printf("[S2.2] Scene -> %u (%s) [SAVED TO NVS]\n",
                  (unsigned int)state->scene_index,
                  scene_manager_current_name());
  }
  else if (event == BTN_EVENT_VERY_LONG_PRESS)
  {
    Serial.println("[S2.2] Factory reset NVS -> rebooting...");
    storage_reset_all();
    delay(300);
    ESP.restart();
  }
}

void setup(void)
{
  AppState *state = app_state_get();

  Serial.begin(BOARD_SERIAL_BAUD);
  delay(500);

  Serial.println("\n=== CyberTank S2.2: AppState + NVS + SceneManager ===");

  app_state_init_defaults(state);
  if (storage_init())
    storage_load_state(state);
  else
    Serial.println("[WARN] NVS storage_init() failed, using defaults");

  if (!display_init())
  {
    Serial.println("[ERR] display_init() failed!");
    return;
  }

  state->brightness = TFT_BL_DEFAULT_BRIGHTNESS;
  display_set_mirror(state->mirror_enabled);
  display_set_brightness(state->brightness);
  button_init();
  scene_manager_init(state->scene_index);
  state->scene_index = scene_manager_current_index();

  Serial.printf("[OK] Restored from NVS: scene=%u (%s), mirror=%d, bright=%u\n",
                (unsigned int)state->scene_index,
                scene_manager_current_name(),
                state->mirror_enabled ? 1 : 0,
                (unsigned int)state->brightness);

  g_last_frame_us = micros();
  g_last_fps_ms = millis();
}

void loop(void)
{
  uint32_t now_ms = millis();
  uint32_t now_us;
  uint32_t elapsed_us;
  float dt;
  ButtonEvent event;

  event = button_poll(now_ms);
  if (event != BTN_EVENT_NONE)
    handle_button_event(event);

  now_us = micros();
  elapsed_us = now_us - g_last_frame_us;
  if (elapsed_us < FRAME_INTERVAL_US)
    return;

  g_last_frame_us = now_us;
  dt = (float)elapsed_us / 1000000.0f;
  if (dt > 0.05f)
    dt = 0.05f;

  scene_manager_update(dt);
  scene_manager_render();
  display_flush();
  g_frame_count++;

  if ((now_ms - g_last_fps_ms) >= FPS_REPORT_MS)
  {
    AppState *state = app_state_get();
    state->fps = (float)g_frame_count * 1000.0f / (float)(now_ms - g_last_fps_ms);
    g_frame_count = 0;
    g_last_fps_ms = now_ms;
  }
}
