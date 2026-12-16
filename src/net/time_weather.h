#ifndef TIME_WEATHER_H
#define TIME_WEATHER_H

#include <stdint.h>
#include <stdbool.h>
#include "board_config.h"

#ifdef __cplusplus
extern "C"
{
#endif

typedef enum
{
  DAY_PHASE_MIDNIGHT = 0,
  DAY_PHASE_DAWN,
  DAY_PHASE_DAY,
  DAY_PHASE_DUSK,
  DAY_PHASE_NIGHT
} DayPhase;

typedef enum
{
  WEATHER_CLEAR = 0,
  WEATHER_PARTLY_CLOUDY,
  WEATHER_OVERCAST,
  WEATHER_FOG,
  WEATHER_DRIZZLE,
  WEATHER_RAIN,
  WEATHER_SNOW,
  WEATHER_STORM
} WeatherKind;

typedef struct
{
  bool time_valid;
  uint16_t year;
  uint8_t month;
  uint8_t day;
  uint8_t weekday;
  uint8_t hour;
  uint8_t minute;
  uint8_t second;
  uint16_t millisecond;
  DayPhase day_phase;
} ClockSnapshot;

typedef struct
{
  bool location_valid;
  bool is_manual_loc;
  bool weather_valid;
  bool syncing;
  char city[WEATHER_CITY_MAX_LEN];
  float lat;
  float lon;
  float temp_c;
  uint8_t humidity;
  uint8_t weather_code;
  WeatherKind kind;
  float wind_kmh;
  uint16_t wind_dir_deg;
  uint8_t wind_level;
  uint8_t wind_dir_index;
  bool is_day;
  uint32_t updated_ms;
} WeatherSnapshot;

bool time_weather_init(void);
void time_weather_request_refresh(void);
void time_weather_set_city_query(const char *city_query);
void time_weather_use_auto_location(void);
void time_weather_get_clock(ClockSnapshot *out);
void time_weather_get_weather(WeatherSnapshot *out);
const char *time_weather_day_phase_name(DayPhase phase);
const char *time_weather_kind_name(WeatherKind kind);
const char *time_weather_wind_dir_name(uint8_t dir_index);

#ifdef __cplusplus
}
#endif

#endif
