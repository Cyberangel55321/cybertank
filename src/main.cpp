#include <Arduino.h>

#include "board_config.h"
#include "core/app_state.h"
#include "core/storage.h"
#include "core/fs_storage.h"
#include "drivers/display_driver.h"
#include "drivers/button_driver.h"
#include "net/wifi_driver.h"
#include "net/time_weather.h"
#include "net/ota_manager.h"
#include "net/web_portal.h"
#include "scenes/scene_manager.h"

#define FPS_REPORT_MS  2000UL
#define CMD_BUF_LEN    128

static uint32_t g_last_frame_us = 0;
static uint32_t g_last_fps_ms = 0;
static uint32_t g_frame_count = 0;
static char g_cmd_buf[CMD_BUF_LEN];
static uint8_t g_cmd_len = 0;

static void print_wifi_status(void)
{
  const WifiInfo *w = wifi_driver_get_info();
  AppState *state = app_state_get();

  Serial.printf("[S4.1] AP=%s (%s, clients=%u) | STA=%s (%s, ip=%s, rssi=%d) | FPS=%.1f\n",
                w->ap_active ? WIFI_AP_SSID : "OFF",
                w->ap_ip,
                (unsigned int)w->ap_clients,
                wifi_driver_status_name(w->sta_status),
                (w->sta_ssid[0] != '\0') ? w->sta_ssid : "-",
                w->sta_ip,
                (int)w->rssi,
                state->fps);
}

static void print_weather_status(void)
{
  ClockSnapshot clk;
  WeatherSnapshot w;
  AppState *state = app_state_get();

  time_weather_get_clock(&clk);
  time_weather_get_weather(&w);
  Serial.printf("[S4.3] Time=%04u-%02u-%02u %02u:%02u:%02u (%s, phase=%s) | City=%s (%.4f,%.4f, loc=%s)\n",
                (unsigned int)clk.year,
                (unsigned int)clk.month,
                (unsigned int)clk.day,
                (unsigned int)clk.hour,
                (unsigned int)clk.minute,
                (unsigned int)clk.second,
                clk.time_valid ? "NTP" : "LOCAL",
                time_weather_day_phase_name(clk.day_phase),
                w.city,
                w.lat,
                w.lon,
                w.location_valid ? "AUTO" : "DEFAULT");
  Serial.printf("[S4.3] Weather=%s (code=%u, ok=%d) | Temp=%.1fC | Hum=%u%% | Wind=%s %u级 (%.1fkm/h) | FPS=%.1f\n",
                time_weather_kind_name(w.kind),
                (unsigned int)w.weather_code,
                w.weather_valid ? 1 : 0,
                w.temp_c,
                (unsigned int)w.humidity,
                time_weather_wind_dir_name(w.wind_dir_index),
                (unsigned int)w.wind_level,
                w.wind_kmh,
                state->fps);
}

static void print_ffat_status(void)
{
  uint32_t tot = 0;
  uint32_t used = 0;
  uint32_t free_kb = 0;
  FsFileEntry list[CTAN_MAX_FILES];
  int count;
  int i;

  fs_storage_get_stats(&tot, &used, &free_kb);
  count = fs_storage_list_ctan(list, CTAN_MAX_FILES);
  Serial.printf("[S5.1] FFat=%s | Total=%luKB Used=%luKB Free=%luKB | CTAN=%d\n",
                fs_storage_is_ready() ? "OK" : "FAIL",
                (unsigned long)tot,
                (unsigned long)used,
                (unsigned long)free_kb,
                count);
  for (i = 0; i < count; i++)
    Serial.printf("  - %s (%lu bytes)\n", list[i].name, (unsigned long)list[i].size_bytes);
}

static void print_ota_status(void)
{
  OtaStatus o;

  ota_manager_get_status_copy(&o);
  Serial.printf("[S6.2] OTA=%s | FW=v%s | Active=%s | Next=%s | Progress=%u%% | Check=%s (remote=%s, upd=%d)\n",
                ota_manager_state_name(o.state),
                FW_VERSION,
                o.active_slot,
                o.target_slot,
                (unsigned int)o.percent,
                ota_manager_check_name(o.check_state),
                (o.remote_version[0] != '\0') ? o.remote_version : "-",
                o.has_update ? 1 : 0);
}

static void handle_serial_command(char *line)
{
  char *arg1;
  char *arg2;

  if (strcmp(line, "wifi") == 0)
  {
    print_wifi_status();
    return;
  }

  if (strcmp(line, "ota") == 0)
  {
    print_ota_status();
    return;
  }

  if (strcmp(line, "ota check") == 0)
  {
    if (ota_manager_check_remote())
      Serial.println("[S6.2] Checking GitHub Pages version.json...");
    else
      Serial.println("[S6.2] Cannot start check (check WiFi/OTA state)");
    return;
  }

  if (strcmp(line, "ffat") == 0)
  {
    print_ffat_status();
    return;
  }

  if (strcmp(line, "weather") == 0)
  {
    print_weather_status();
    return;
  }

  if (strcmp(line, "weather sync") == 0)
  {
    time_weather_request_refresh();
    Serial.println("[S4.3] Triggered async location + weather refresh...");
    return;
  }

  if (strncmp(line, "wifi ", 5) != 0)
    return;

  arg1 = line + 5;
  while (*arg1 == ' ')
    arg1++;

  if (strcmp(arg1, "clear") == 0)
  {
    wifi_driver_forget_sta();
    Serial.println("[S4.1] WiFi STA cleared from NVS");
    print_wifi_status();
    return;
  }

  arg2 = strchr(arg1, ' ');
  if (arg2 != NULL)
  {
    *arg2 = '\0';
    arg2++;
    while (*arg2 == ' ')
      arg2++;
  }

  wifi_driver_connect(arg1, (arg2 != NULL) ? arg2 : "", true);
  Serial.printf("[S4.1] Connecting STA ssid=%s (saved to NVS)...\n", arg1);
}

static void poll_serial_commands(void)
{
  while (Serial.available() > 0)
  {
    char ch = (char)Serial.read();
    if (ch == '\r' || ch == '\n')
    {
      if (g_cmd_len > 0)
      {
        g_cmd_buf[g_cmd_len] = '\0';
        handle_serial_command(g_cmd_buf);
        g_cmd_len = 0;
      }
    }
    else if (g_cmd_len < (CMD_BUF_LEN - 1))
    {
      g_cmd_buf[g_cmd_len++] = ch;
    }
  }
}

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

  Serial.println("\n=== CyberTank S4.2: Wi-Fi + Web Control Portal ===");

  app_state_init_defaults(state);
  if (storage_init())
    storage_load_state(state);
  else
    Serial.println("[WARN] NVS storage_init() failed, using defaults");

  if (!fs_storage_init())
    Serial.println("[WARN] FFat fs_storage_init() failed");
  else
    print_ffat_status();

  if (!display_init())
  {
    Serial.println("[ERR] display_init() failed!");
    return;
  }

  if (state->brightness < 20)
    state->brightness = TFT_BL_DEFAULT_BRIGHTNESS;
  display_set_mirror(state->mirror_enabled);
  display_set_brightness(state->brightness);
  button_init();
  wifi_driver_init();
  ota_manager_init();
  time_weather_init();
  web_portal_init();
  scene_manager_init(state->scene_index);
  state->scene_index = scene_manager_current_index();

  Serial.printf("[OK] Restored from NVS: scene=%u (%s), mirror=%d, bright=%u\n",
                (unsigned int)state->scene_index,
                scene_manager_current_name(),
                state->mirror_enabled ? 1 : 0,
                (unsigned int)state->brightness);
  print_ota_status();
  print_wifi_status();
  Serial.printf("[S4.2] Web UI ready: http://%u.%u.%u.%u or http://%s.local\n",
                WIFI_AP_IP_0, WIFI_AP_IP_1, WIFI_AP_IP_2, WIFI_AP_IP_3,
                WIFI_MDNS_HOST);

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

  poll_serial_commands();
  ota_manager_poll(now_ms);
  web_portal_poll();

  if (ota_manager_is_active())
    return;

  event = button_poll(now_ms);
  if (event != BTN_EVENT_NONE)
    handle_button_event(event);

  if (wifi_driver_poll(now_ms))
    print_wifi_status();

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
