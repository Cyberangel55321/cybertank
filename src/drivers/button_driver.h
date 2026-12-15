#ifndef BUTTON_DRIVER_H
#define BUTTON_DRIVER_H

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

typedef enum
{
  BTN_EVENT_NONE = 0,
  BTN_EVENT_SINGLE_CLICK,
  BTN_EVENT_DOUBLE_CLICK,
  BTN_EVENT_LONG_PRESS,
  BTN_EVENT_VERY_LONG_PRESS
} ButtonEvent;

void button_init(void);
ButtonEvent button_poll(uint32_t now_ms);
const char *button_event_name(ButtonEvent event);

#ifdef __cplusplus
}
#endif

#endif
