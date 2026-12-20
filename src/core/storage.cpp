#include "core/storage.h"

#include <Preferences.h>
#include "net/ota_manager.h"

#define NVS_NAMESPACE   "cybertank"
#define KEY_SCENE       "scene"
#define KEY_CLOCK_THEME "c_theme"
#define KEY_CLOCK_PETS  "c_pets"
#define KEY_CUSTOM_NAME "c_file"
#define KEY_MIRROR      "mirror"
#define KEY_BRIGHTNESS  "bright"
#define KEY_WIFI_SSID   "w_ssid"
#define KEY_WIFI_PASS   "w_pass"
#define KEY_LOC_CITY    "l_city"
#define KEY_LOC_LAT     "l_lat"
#define KEY_LOC_LON     "l_lon"

static Preferences g_prefs;
static bool g_ready = false;

bool storage_init(void)
{
  g_ready = g_prefs.begin(NVS_NAMESPACE, false);
  return g_ready;
}

void storage_load_state(AppState *state)
{
  if (!g_ready || state == NULL)
    return;

  state->scene_index = g_prefs.getUChar(KEY_SCENE, state->scene_index);
  state->clock_theme = g_prefs.getUChar(KEY_CLOCK_THEME, state->clock_theme);
  state->clock_mascots = g_prefs.getUChar(KEY_CLOCK_PETS, state->clock_mascots);
  state->mirror_enabled = g_prefs.getBool(KEY_MIRROR, state->mirror_enabled);
  state->brightness = g_prefs.getUChar(KEY_BRIGHTNESS, state->brightness);
  g_prefs.getString(KEY_CUSTOM_NAME, state->custom_name, sizeof(state->custom_name));
}

void storage_save_state(const AppState *state)
{
  if (!g_ready || state == NULL || ota_manager_is_active())
    return;

  g_prefs.putUChar(KEY_SCENE, state->scene_index);
  g_prefs.putUChar(KEY_CLOCK_THEME, state->clock_theme);
  g_prefs.putUChar(KEY_CLOCK_PETS, state->clock_mascots);
  g_prefs.putBool(KEY_MIRROR, state->mirror_enabled);
  g_prefs.putUChar(KEY_BRIGHTNESS, state->brightness);
  g_prefs.putString(KEY_CUSTOM_NAME, state->custom_name);
}

bool storage_load_wifi(char *ssid, size_t ssid_len, char *pass, size_t pass_len)
{
  size_t s_read;

  if (!g_ready || ssid == NULL || pass == NULL || ssid_len == 0 || pass_len == 0)
    return false;

  ssid[0] = '\0';
  pass[0] = '\0';
  s_read = g_prefs.getString(KEY_WIFI_SSID, ssid, ssid_len);
  if (s_read == 0 || ssid[0] == '\0')
    return false;

  g_prefs.getString(KEY_WIFI_PASS, pass, pass_len);
  return true;
}

void storage_save_wifi(const char *ssid, const char *pass)
{
  if (!g_ready || ssid == NULL || ota_manager_is_active())
    return;

  g_prefs.putString(KEY_WIFI_SSID, ssid);
  g_prefs.putString(KEY_WIFI_PASS, (pass != NULL) ? pass : "");
}

void storage_clear_wifi(void)
{
  if (!g_ready || ota_manager_is_active())
    return;

  g_prefs.remove(KEY_WIFI_SSID);
  g_prefs.remove(KEY_WIFI_PASS);
}

bool storage_load_location(char *city, size_t city_len, float *lat, float *lon)
{
  size_t n;

  if (!g_ready || city == NULL || lat == NULL || lon == NULL || city_len < 2)
    return false;

  city[0] = '\0';
  n = g_prefs.getString(KEY_LOC_CITY, city, city_len);
  if (n == 0 || city[0] == '\0')
    return false;

  *lat = g_prefs.getFloat(KEY_LOC_LAT, 0.0f);
  *lon = g_prefs.getFloat(KEY_LOC_LON, 0.0f);
  return (*lat != 0.0f || *lon != 0.0f);
}

void storage_save_location(const char *city, float lat, float lon)
{
  if (!g_ready || city == NULL || city[0] == '\0' || ota_manager_is_active())
    return;

  g_prefs.putString(KEY_LOC_CITY, city);
  g_prefs.putFloat(KEY_LOC_LAT, lat);
  g_prefs.putFloat(KEY_LOC_LON, lon);
}

void storage_clear_location(void)
{
  if (!g_ready || ota_manager_is_active())
    return;

  g_prefs.remove(KEY_LOC_CITY);
  g_prefs.remove(KEY_LOC_LAT);
  g_prefs.remove(KEY_LOC_LON);
}

void storage_reset_all(void)
{
  if (!g_ready || ota_manager_is_active())
    return;

  g_prefs.clear();
}
