#include "time_weather.h"

#include <Arduino.h>
#include <HTTPClient.h>
#include <WiFiClient.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <sys/time.h>
#include <time.h>

#include "wifi_driver.h"
#include "net/ota_manager.h"
#include "core/storage.h"

#define HTTP_BODY_BUF_SIZE  1024

static WeatherSnapshot g_weather;
static portMUX_TYPE g_weather_mux = portMUX_INITIALIZER_UNLOCKED;
static volatile bool g_force_refresh = false;
static char g_pending_city_query[WEATHER_CITY_MAX_LEN];
static bool g_ntp_started = false;
static TaskHandle_t g_worker_task = NULL;

static DayPhase calc_day_phase(uint8_t hour)
{
  if (hour <= 4)
    return DAY_PHASE_MIDNIGHT;
  if (hour <= 6)
    return DAY_PHASE_DAWN;
  if (hour <= 16)
    return DAY_PHASE_DAY;
  if (hour <= 19)
    return DAY_PHASE_DUSK;
  return DAY_PHASE_NIGHT;
}

static WeatherKind map_wmo_code(uint8_t code)
{
  if (code == 0)
    return WEATHER_CLEAR;
  if (code <= 2)
    return WEATHER_PARTLY_CLOUDY;
  if (code == 3)
    return WEATHER_OVERCAST;
  if (code == 45 || code == 48)
    return WEATHER_FOG;
  if (code >= 51 && code <= 57)
    return WEATHER_DRIZZLE;
  if ((code >= 61 && code <= 67) || (code >= 80 && code <= 82))
    return WEATHER_RAIN;
  if ((code >= 71 && code <= 77) || code == 85 || code == 86)
    return WEATHER_SNOW;
  if (code >= 95)
    return WEATHER_STORM;
  return WEATHER_PARTLY_CLOUDY;
}

static uint8_t map_wind_level(float kmh)
{
  static const float k_limits[12] =
  {
    1.0f, 5.5f, 11.9f, 19.7f, 28.7f, 38.8f,
    49.9f, 61.8f, 74.6f, 88.1f, 102.4f, 117.4f
  };
  uint8_t i;

  for (i = 0; i < 12; i++)
  {
    if (kmh < k_limits[i])
      return i;
  }
  return 12;
}

static uint8_t map_wind_dir_index(uint16_t deg)
{
  uint16_t shifted = (uint16_t)((deg + 22U) % 360U);
  return (uint8_t)(shifted / 45U);
}

static bool json_find_number(const char *json, const char *key, float *out_val)
{
  char pat[48];
  const char *p;
  char *endptr;
  float v;

  if (json == NULL || key == NULL || out_val == NULL)
    return false;

  snprintf(pat, sizeof(pat), "\"%s\":", key);
  p = strstr(json, pat);
  if (p == NULL)
    return false;

  p += strlen(pat);
  while (*p == ' ' || *p == '\t')
    p++;

  v = strtof(p, &endptr);
  if (endptr == p)
    return false;

  *out_val = v;
  return true;
}

static bool json_find_string(const char *json, const char *key, char *out_buf, size_t out_size)
{
  char pat[48];
  const char *p;
  size_t i = 0;

  if (json == NULL || key == NULL || out_buf == NULL || out_size < 2)
    return false;

  snprintf(pat, sizeof(pat), "\"%s\":\"", key);
  p = strstr(json, pat);
  if (p == NULL)
    return false;

  p += strlen(pat);
  while (*p != '\0' && *p != '"' && i < (out_size - 1))
  {
    if (*p == '\\' && p[1] != '\0')
      p++;
    out_buf[i++] = *p++;
  }
  out_buf[i] = '\0';
  return i > 0;
}

static bool http_get_text(const char *url, char *out_buf, size_t out_size)
{
  WiFiClient client;
  HTTPClient http;
  int code;
  int total = 0;
  WiFiClient *stream;
  uint32_t start_ms;

  http.setTimeout(WEATHER_HTTP_TIMEOUT_MS);
  http.setReuse(false);
  if (!http.begin(client, url))
    return false;

  code = http.GET();
  if (code != HTTP_CODE_OK)
  {
    http.end();
    return false;
  }

  stream = http.getStreamPtr();
  start_ms = millis();
  while (http.connected() && (millis() - start_ms) < (uint32_t)WEATHER_HTTP_TIMEOUT_MS)
  {
    int avail = stream->available();
    if (avail > 0)
    {
      int space = (int)out_size - 1 - total;
      if (space <= 0)
        break;
      if (avail > space)
        avail = space;
      int n = stream->readBytes(out_buf + total, (size_t)avail);
      if (n > 0)
        total += n;
    }
    else
    {
      if (!stream->connected())
        break;
      vTaskDelay(pdMS_TO_TICKS(10));
    }
  }
  out_buf[total] = '\0';
  http.end();
  return total > 0;
}

static void url_encode(const char *in, char *out, size_t out_size)
{
  static const char k_hex[] = "0123456789ABCDEF";
  size_t pos = 0;

  if (out_size == 0)
    return;

  while (in != NULL && *in != '\0' && (pos + 4) < out_size)
  {
    unsigned char ch = (unsigned char)*in++;
    if ((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
        (ch >= '0' && ch <= '9') || ch == '-' || ch == '_' || ch == '.')
      out[pos++] = (char)ch;
    else
    {
      out[pos++] = '%';
      out[pos++] = k_hex[(ch >> 4) & 0x0FU];
      out[pos++] = k_hex[ch & 0x0FU];
    }
  }
  out[pos] = '\0';
}

static bool fetch_city_geocode(const char *query, char *city_out, size_t city_size, float *lat_out, float *lon_out)
{
  static char body[HTTP_BODY_BUF_SIZE];
  char enc[WEATHER_CITY_MAX_LEN * 3 + 4];
  char url[224];
  char name_buf[WEATHER_CITY_MAX_LEN];
  const char *res;
  float lat = 0.0f;
  float lon = 0.0f;

  if (query == NULL || query[0] == '\0')
    return false;

  url_encode(query, enc, sizeof(enc));
  snprintf(url, sizeof(url),
           "http://geocoding-api.open-meteo.com/v1/search?name=%s&count=1&language=zh&format=json",
           enc);

  if (!http_get_text(url, body, sizeof(body)))
    return false;

  res = strstr(body, "\"results\":[");
  if (res == NULL)
    return false;

  if (!json_find_number(res, "latitude", &lat) || !json_find_number(res, "longitude", &lon))
    return false;

  if (json_find_string(res, "name", name_buf, sizeof(name_buf)))
    snprintf(city_out, city_size, "%s", name_buf);
  else
    snprintf(city_out, city_size, "%s", query);

  *lat_out = lat;
  *lon_out = lon;
  return true;
}

static bool fetch_ip_location(char *city_out, size_t city_size, float *lat_out, float *lon_out)
{
  static char body[HTTP_BODY_BUF_SIZE];
  char status_buf[16];
  char city_buf[WEATHER_CITY_MAX_LEN];
  float lat = 0.0f;
  float lon = 0.0f;

  if (!http_get_text("http://ip-api.com/json/?lang=zh-CN&fields=status,city,regionName,lat,lon",
                     body, sizeof(body)))
    return false;

  if (!json_find_string(body, "status", status_buf, sizeof(status_buf)))
    return false;
  if (strcmp(status_buf, "success") != 0)
    return false;

  if (!json_find_number(body, "lat", &lat) || !json_find_number(body, "lon", &lon))
    return false;

  if (!json_find_string(body, "city", city_buf, sizeof(city_buf)))
  {
    if (!json_find_string(body, "regionName", city_buf, sizeof(city_buf)))
      snprintf(city_buf, sizeof(city_buf), "%s", WEATHER_DEFAULT_CITY);
  }

  snprintf(city_out, city_size, "%s", city_buf);
  *lat_out = lat;
  *lon_out = lon;
  return true;
}

static bool fetch_open_meteo(float lat, float lon, WeatherSnapshot *dst)
{
  static char body[HTTP_BODY_BUF_SIZE];
  char url[224];
  const char *cur;
  float temp_c = 0.0f;
  float hum = 0.0f;
  float wcode = 0.0f;
  float wind_kmh = 0.0f;
  float wind_deg = 0.0f;
  float is_day = 1.0f;

  snprintf(url, sizeof(url),
           "http://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
           "&current=temperature_2m,relative_humidity_2m,weather_code,wind_speed_10m,wind_direction_10m,is_day"
           "&timezone=auto",
           lat, lon);

  if (!http_get_text(url, body, sizeof(body)))
    return false;

  cur = strstr(body, "\"current\":{");
  if (cur == NULL)
    return false;

  if (!json_find_number(cur, "temperature_2m", &temp_c))
    return false;
  if (!json_find_number(cur, "relative_humidity_2m", &hum))
    return false;
  json_find_number(cur, "weather_code", &wcode);
  json_find_number(cur, "wind_speed_10m", &wind_kmh);
  json_find_number(cur, "wind_direction_10m", &wind_deg);
  json_find_number(cur, "is_day", &is_day);

  if (hum < 0.0f)
    hum = 0.0f;
  if (hum > 100.0f)
    hum = 100.0f;
  if (wind_deg < 0.0f)
    wind_deg = 0.0f;

  dst->temp_c = temp_c;
  dst->humidity = (uint8_t)(hum + 0.5f);
  dst->weather_code = (uint8_t)(wcode + 0.5f);
  dst->kind = map_wmo_code(dst->weather_code);
  dst->wind_kmh = wind_kmh;
  dst->wind_dir_deg = (uint16_t)((uint32_t)(wind_deg + 0.5f) % 360U);
  dst->wind_level = map_wind_level(wind_kmh);
  dst->wind_dir_index = map_wind_dir_index(dst->wind_dir_deg);
  dst->is_day = (is_day >= 0.5f);
  dst->weather_valid = true;
  dst->updated_ms = millis();
  return true;
}

static void weather_worker_task(void *arg)
{
  uint32_t last_attempt_ms = 0;
  bool first_run = true;

  (void)arg;
  for (;;)
  {
    if (ota_manager_is_active())
    {
      vTaskDelay(pdMS_TO_TICKS(500));
      continue;
    }

    if (!wifi_driver_is_sta_connected())
    {
      vTaskDelay(pdMS_TO_TICKS(1000));
      continue;
    }

    if (!g_ntp_started)
    {
      configTzTime(NTP_TZ_INFO, NTP_SERVER_1, NTP_SERVER_2, NTP_SERVER_3);
      g_ntp_started = true;
    }

    uint32_t now_ms = millis();
    uint32_t interval = g_weather.weather_valid ? WEATHER_SYNC_INTERVAL_MS : WEATHER_RETRY_INTERVAL_MS;
    if (first_run || g_force_refresh || (now_ms - last_attempt_ms) >= interval)
    {
      WeatherSnapshot work;
      char query_local[WEATHER_CITY_MAX_LEN];
      bool loc_ok;
      bool w_ok;

      first_run = false;
      g_force_refresh = false;
      last_attempt_ms = now_ms;

      configTzTime(NTP_TZ_INFO, NTP_SERVER_1, NTP_SERVER_2, NTP_SERVER_3);

      portENTER_CRITICAL(&g_weather_mux);
      g_weather.syncing = true;
      work = g_weather;
      snprintf(query_local, sizeof(query_local), "%s", g_pending_city_query);
      g_pending_city_query[0] = '\0';
      portEXIT_CRITICAL(&g_weather_mux);

      if (query_local[0] != '\0')
      {
        loc_ok = fetch_city_geocode(query_local, work.city, sizeof(work.city), &work.lat, &work.lon);
        if (loc_ok)
        {
          work.location_valid = true;
          work.is_manual_loc = true;
          storage_save_location(work.city, work.lat, work.lon);
        }
      }
      else if (!work.is_manual_loc && !work.location_valid)
      {
        loc_ok = fetch_ip_location(work.city, sizeof(work.city), &work.lat, &work.lon);
        if (loc_ok)
          work.location_valid = true;
      }

      w_ok = fetch_open_meteo(work.lat, work.lon, &work);
      work.syncing = false;

      portENTER_CRITICAL(&g_weather_mux);
      if (work.location_valid)
      {
        g_weather.location_valid = true;
        g_weather.is_manual_loc = work.is_manual_loc;
        snprintf(g_weather.city, sizeof(g_weather.city), "%s", work.city);
        g_weather.lat = work.lat;
        g_weather.lon = work.lon;
      }
      if (w_ok)
      {
        g_weather.weather_valid = true;
        g_weather.temp_c = work.temp_c;
        g_weather.humidity = work.humidity;
        g_weather.weather_code = work.weather_code;
        g_weather.kind = work.kind;
        g_weather.wind_kmh = work.wind_kmh;
        g_weather.wind_dir_deg = work.wind_dir_deg;
        g_weather.wind_level = work.wind_level;
        g_weather.wind_dir_index = work.wind_dir_index;
        g_weather.is_day = work.is_day;
        g_weather.updated_ms = work.updated_ms;
      }
      g_weather.syncing = false;
      portEXIT_CRITICAL(&g_weather_mux);
    }

    vTaskDelay(pdMS_TO_TICKS(500));
  }
}

bool time_weather_init(void)
{
  BaseType_t ok;
  char saved_city[WEATHER_CITY_MAX_LEN];
  float saved_lat = 0.0f;
  float saved_lon = 0.0f;

  memset(&g_weather, 0, sizeof(g_weather));
  g_pending_city_query[0] = '\0';
  if (storage_load_location(saved_city, sizeof(saved_city), &saved_lat, &saved_lon))
  {
    snprintf(g_weather.city, sizeof(g_weather.city), "%s", saved_city);
    g_weather.lat = saved_lat;
    g_weather.lon = saved_lon;
    g_weather.location_valid = true;
    g_weather.is_manual_loc = true;
  }
  else
  {
    snprintf(g_weather.city, sizeof(g_weather.city), "%s", WEATHER_DEFAULT_CITY);
    g_weather.lat = WEATHER_DEFAULT_LAT;
    g_weather.lon = WEATHER_DEFAULT_LON;
  }
  g_weather.kind = WEATHER_CLEAR;
  g_weather.is_day = true;
  g_ntp_started = false;
  g_force_refresh = false;

  if (g_worker_task != NULL)
    return true;

  ok = xTaskCreatePinnedToCore(
    weather_worker_task,
    "weather_sync",
    WEATHER_TASK_STACK_BYTES,
    NULL,
    1,
    &g_worker_task,
    WEATHER_TASK_CORE
  );
  return ok == pdPASS;
}

void time_weather_request_refresh(void)
{
  portENTER_CRITICAL(&g_weather_mux);
  if (!g_weather.is_manual_loc)
    g_weather.location_valid = false;
  portEXIT_CRITICAL(&g_weather_mux);
  g_force_refresh = true;
}

void time_weather_set_city_query(const char *city_query)
{
  if (city_query == NULL || city_query[0] == '\0')
    return;

  portENTER_CRITICAL(&g_weather_mux);
  snprintf(g_pending_city_query, sizeof(g_pending_city_query), "%s", city_query);
  portEXIT_CRITICAL(&g_weather_mux);
  g_force_refresh = true;
}

void time_weather_use_auto_location(void)
{
  storage_clear_location();
  portENTER_CRITICAL(&g_weather_mux);
  g_pending_city_query[0] = '\0';
  g_weather.is_manual_loc = false;
  g_weather.location_valid = false;
  portEXIT_CRITICAL(&g_weather_mux);
  g_force_refresh = true;
}

void time_weather_get_clock(ClockSnapshot *out)
{
  struct timeval tv;
  struct tm ti;

  if (out == NULL)
    return;

  memset(out, 0, sizeof(*out));
  gettimeofday(&tv, NULL);
  if (tv.tv_sec < 1700000000L)
  {
    uint32_t sec = millis() / 1000UL;
    out->time_valid = false;
    out->year = 2026;
    out->month = 1;
    out->day = 1;
    out->weekday = 4;
    out->hour = (uint8_t)((sec / 3600UL) % 24UL);
    out->minute = (uint8_t)((sec / 60UL) % 60UL);
    out->second = (uint8_t)(sec % 60UL);
    out->millisecond = (uint16_t)(millis() % 1000UL);
    out->day_phase = calc_day_phase(out->hour);
    return;
  }

  localtime_r(&tv.tv_sec, &ti);
  out->time_valid = true;
  out->year = (uint16_t)(ti.tm_year + 1900);
  out->month = (uint8_t)(ti.tm_mon + 1);
  out->day = (uint8_t)ti.tm_mday;
  out->weekday = (uint8_t)ti.tm_wday;
  out->hour = (uint8_t)ti.tm_hour;
  out->minute = (uint8_t)ti.tm_min;
  out->second = (uint8_t)ti.tm_sec;
  out->millisecond = (uint16_t)(tv.tv_usec / 1000L);
  out->day_phase = calc_day_phase(out->hour);
}

void time_weather_get_weather(WeatherSnapshot *out)
{
  if (out == NULL)
    return;

  portENTER_CRITICAL(&g_weather_mux);
  *out = g_weather;
  portEXIT_CRITICAL(&g_weather_mux);
}

const char *time_weather_day_phase_name(DayPhase phase)
{
  if (phase == DAY_PHASE_MIDNIGHT)
    return "MIDNIGHT";
  if (phase == DAY_PHASE_DAWN)
    return "DAWN";
  if (phase == DAY_PHASE_DAY)
    return "DAY";
  if (phase == DAY_PHASE_DUSK)
    return "DUSK";
  return "NIGHT";
}

const char *time_weather_kind_name(WeatherKind kind)
{
  if (kind == WEATHER_CLEAR)
    return "CLEAR";
  if (kind == WEATHER_PARTLY_CLOUDY)
    return "CLOUDY";
  if (kind == WEATHER_OVERCAST)
    return "OVERCAST";
  if (kind == WEATHER_FOG)
    return "FOG";
  if (kind == WEATHER_DRIZZLE)
    return "DRIZZLE";
  if (kind == WEATHER_RAIN)
    return "RAIN";
  if (kind == WEATHER_SNOW)
    return "SNOW";
  return "STORM";
}

const char *time_weather_wind_dir_name(uint8_t dir_index)
{
  static const char *k_names[8] =
  {
    "北风", "东北风", "东风", "东南风",
    "南风", "西南风", "西风", "西北风"
  };

  return k_names[dir_index & 7U];
}
