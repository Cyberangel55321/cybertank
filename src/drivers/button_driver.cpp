#include "drivers/button_driver.h"

#include <Arduino.h>
#include "board_config.h"

typedef struct
{
  bool raw_pressed;
  bool stable_pressed;
  bool very_long_fired;
  uint8_t click_count;
  uint32_t last_raw_change_ms;
  uint32_t press_start_ms;
  uint32_t last_release_ms;
} ButtonState;

static ButtonState g_btn;

static bool read_boot_pin_pressed(void)
{
  int level = digitalRead(PIN_BTN_BOOT);
  if (BTN_BOOT_ACTIVE_LOW)
    return (level == LOW);
  return (level == HIGH);
}

void button_init(void)
{
  if (BTN_BOOT_ACTIVE_LOW)
    pinMode(PIN_BTN_BOOT, INPUT_PULLUP);
  else
    pinMode(PIN_BTN_BOOT, INPUT_PULLDOWN);

  g_btn.raw_pressed = read_boot_pin_pressed();
  g_btn.stable_pressed = g_btn.raw_pressed;
  g_btn.very_long_fired = false;
  g_btn.click_count = 0;
  g_btn.last_raw_change_ms = millis();
  g_btn.press_start_ms = g_btn.last_raw_change_ms;
  g_btn.last_release_ms = g_btn.last_raw_change_ms;
}

ButtonEvent button_poll(uint32_t now_ms)
{
  bool raw = read_boot_pin_pressed();

  if (raw != g_btn.raw_pressed)
  {
    g_btn.raw_pressed = raw;
    g_btn.last_raw_change_ms = now_ms;
  }

  if ((now_ms - g_btn.last_raw_change_ms) >= BTN_DEBOUNCE_MS)
  {
    if (g_btn.stable_pressed != g_btn.raw_pressed)
    {
      g_btn.stable_pressed = g_btn.raw_pressed;

      if (g_btn.stable_pressed)
      {
        g_btn.press_start_ms = now_ms;
        g_btn.very_long_fired = false;
      }
      else
      {
        uint32_t held_ms = now_ms - g_btn.press_start_ms;

        if (g_btn.very_long_fired)
        {
          g_btn.very_long_fired = false;
          return BTN_EVENT_NONE;
        }

        if (held_ms >= BTN_LONG_PRESS_MS)
        {
          g_btn.click_count = 0;
          return BTN_EVENT_LONG_PRESS;
        }

        g_btn.click_count++;
        g_btn.last_release_ms = now_ms;
        if (g_btn.click_count >= 2)
        {
          g_btn.click_count = 0;
          return BTN_EVENT_DOUBLE_CLICK;
        }
      }
    }
  }

  if (g_btn.stable_pressed && !g_btn.very_long_fired)
  {
    if ((now_ms - g_btn.press_start_ms) >= BTN_VERY_LONG_PRESS_MS)
    {
      g_btn.very_long_fired = true;
      g_btn.click_count = 0;
      return BTN_EVENT_VERY_LONG_PRESS;
    }
  }

  if (!g_btn.stable_pressed && g_btn.click_count == 1)
  {
    if ((now_ms - g_btn.last_release_ms) >= BTN_DOUBLE_CLICK_MS)
    {
      g_btn.click_count = 0;
      return BTN_EVENT_SINGLE_CLICK;
    }
  }

  return BTN_EVENT_NONE;
}

const char *button_event_name(ButtonEvent event)
{
  switch (event)
  {
    case BTN_EVENT_SINGLE_CLICK:
      return "SINGLE CLICK";
    case BTN_EVENT_DOUBLE_CLICK:
      return "DOUBLE CLICK";
    case BTN_EVENT_LONG_PRESS:
      return "LONG PRESS 1S";
    case BTN_EVENT_VERY_LONG_PRESS:
      return "VERY LONG 5S";
    default:
      return "NONE";
  }
}
