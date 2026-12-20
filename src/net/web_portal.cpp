#include "net/web_portal.h"

#include <WebServer.h>
#include <stdio.h>
#include <stdlib.h>
#include "board_config.h"
#include "core/app_state.h"
#include "core/storage.h"
#include "core/fs_storage.h"
#include "drivers/display_driver.h"
#include "net/wifi_driver.h"
#include "net/time_weather.h"
#include "net/ota_manager.h"
#include "scenes/scene_manager.h"
#include "scenes/scene_fish_tank.h"
#include "scenes/scene_clock.h"
#include "scenes/scene_custom.h"
#include "web_bundle.h"

static WebServer g_server(WEB_SERVER_PORT);
static bool g_started = false;
static WifiScanEntry g_scan_cache[WIFI_SCAN_MAX_RESULTS];
static int g_scan_count = 0;
static bool g_upload_ok = false;
static uint32_t g_upload_bytes = 0;
static char g_upload_name[CTAN_NAME_MAX_LEN];
static bool g_ota_upload_ok = false;

static void send_gz(const char *mime, const uint8_t *data, size_t len)
{
  g_server.sendHeader("Content-Encoding", "gzip");
  g_server.sendHeader("Cache-Control", "no-cache");
  g_server.send_P(200, mime, (const char *)data, len);
}

static void json_escape(const char *in, char *out, size_t out_len)
{
  size_t pos = 0;
  size_t i = 0;

  if (out_len == 0)
    return;

  while (in != NULL && in[i] != '\0' && (pos + 2) < out_len)
  {
    char c = in[i++];
    if (c == '"' || c == '\\')
    {
      out[pos++] = '\\';
      out[pos++] = c;
    }
    else if ((unsigned char)c >= 0x20U)
      out[pos++] = c;
  }
  out[pos] = '\0';
}

static void send_state_json(void)
{
  AppState *state = app_state_get();
  const WifiInfo *w = wifi_driver_get_info();
  const OtaStatus *o = ota_manager_get_status();
  WeatherSnapshot ws;
  char safe_ssid[WIFI_SSID_MAX_LEN * 2];
  char safe_city[WEATHER_CITY_MAX_LEN * 2];
  char counts_buf[64];
  char buf[640];
  size_t cpos = 0;
  int i;

  time_weather_get_weather(&ws);
  json_escape(w->sta_ssid, safe_ssid, sizeof(safe_ssid));
  json_escape(ws.city, safe_city, sizeof(safe_city));
  cpos += (size_t)snprintf(counts_buf + cpos, sizeof(counts_buf) - cpos, "[");
  for (i = 0; i < FISH_SPECIES_COUNT; i++)
  {
    cpos += (size_t)snprintf(counts_buf + cpos, sizeof(counts_buf) - cpos,
                             (i == 0) ? "%u" : ",%u",
                             (unsigned int)scene_fish_tank_get_species_count((uint8_t)i));
  }
  snprintf(counts_buf + cpos, sizeof(counts_buf) - cpos, "]");

  snprintf(buf, sizeof(buf),
           "{\"scene\":%u,\"clock_theme\":%u,\"clock_mascots\":%u,\"mirror\":%u,\"bright\":%u,\"feed\":%lu,\"fps\":%.1f,"
           "\"counts\":%s,\"total\":%u,\"max_per\":%u,\"max_total\":%u,"
           "\"city\":\"%s\",\"manual_loc\":%u,\"temp\":%.1f,\"hum\":%u,\"weather_ok\":%u,"
           "\"bars\":%u,\"ap_ip\":\"%s\",\"sta_ip\":\"%s\",\"sta_ssid\":\"%s\","
           "\"sta_status\":\"%s\",\"mdns\":\"%s.local\",\"fw\":\"%s\",\"slot\":\"%s\"}",
           (unsigned int)state->scene_index,
           (unsigned int)scene_clock_get_theme(),
           (unsigned int)scene_clock_get_mascots(),
           state->mirror_enabled ? 1U : 0U,
           (unsigned int)state->brightness,
           (unsigned long)state->feed_count,
           state->fps,
           counts_buf,
           (unsigned int)scene_fish_tank_get_total_count(),
           (unsigned int)FISH_MAX_PER_SPECIES,
           (unsigned int)FISH_MAX_TOTAL,
           safe_city,
           ws.is_manual_loc ? 1U : 0U,
           ws.temp_c,
           (unsigned int)ws.humidity,
           ws.weather_valid ? 1U : 0U,
           (unsigned int)w->signal_bars,
           w->ap_ip,
           w->sta_ip,
           safe_ssid,
           wifi_driver_status_name(w->sta_status),
           WIFI_MDNS_HOST,
           FW_VERSION,
           o->active_slot);

  g_server.send(200, "application/json", buf);
}

static void handle_api_scene(void)
{
  AppState *state = app_state_get();
  if (g_server.hasArg("id"))
  {
    int id = atoi(g_server.arg("id").c_str());
    if (id >= 0 && id < (int)scene_manager_count())
    {
      scene_manager_select((uint8_t)id);
      state->scene_index = scene_manager_current_index();
      storage_save_state(state);
    }
  }
  send_state_json();
}

static void handle_api_feed(void)
{
  int n = 1;
  if (g_server.hasArg("n"))
    n = atoi(g_server.arg("n").c_str());
  if (n < 1)
    n = 1;
  else if (n > 5)
    n = 5;

  scene_manager_feed((uint8_t)n);
  send_state_json();
}

static void handle_api_bright(void)
{
  AppState *state = app_state_get();
  if (g_server.hasArg("v"))
  {
    int v = atoi(g_server.arg("v").c_str());
    if (v < 20)
      v = 20;
    else if (v > 255)
      v = 255;

    state->brightness = (uint8_t)v;
    display_set_brightness(state->brightness);
    storage_save_state(state);
  }
  send_state_json();
}

static void handle_api_mirror(void)
{
  AppState *state = app_state_get();
  if (g_server.hasArg("en"))
  {
    int en = atoi(g_server.arg("en").c_str());
    state->mirror_enabled = (en != 0);
    display_set_mirror(state->mirror_enabled);
    storage_save_state(state);
  }
  send_state_json();
}

static void handle_api_fish(void)
{
  if (g_server.hasArg("clear"))
    scene_fish_tank_clear_all();
  else if (g_server.hasArg("default"))
    scene_fish_tank_reset_default_counts();
  else if (g_server.hasArg("id") && g_server.hasArg("cnt"))
  {
    int id = atoi(g_server.arg("id").c_str());
    int cnt = atoi(g_server.arg("cnt").c_str());
    if (id >= 0 && id < FISH_SPECIES_COUNT && cnt >= 0)
      scene_fish_tank_set_species_count((uint8_t)id, (uint8_t)cnt);
  }
  send_state_json();
}

static void handle_api_wifi_scan(void)
{
  char buf[1536];
  size_t pos = 0;
  int res;
  int i;

  if (g_server.hasArg("start"))
  {
    wifi_driver_scan_start();
    g_server.send(200, "application/json", "{\"scanning\":true,\"list\":[]}");
    return;
  }

  res = wifi_driver_scan_poll(g_scan_cache, WIFI_SCAN_MAX_RESULTS);
  if (res < 0)
  {
    g_server.send(200, "application/json", "{\"scanning\":true,\"list\":[]}");
    return;
  }

  g_scan_count = res;
  pos += (size_t)snprintf(buf + pos, sizeof(buf) - pos, "{\"scanning\":false,\"list\":[");
  for (i = 0; i < g_scan_count; i++)
  {
    char safe_ssid[WIFI_SSID_MAX_LEN * 2];
    json_escape(g_scan_cache[i].ssid, safe_ssid, sizeof(safe_ssid));
    pos += (size_t)snprintf(buf + pos, sizeof(buf) - pos,
                            "%s{\"ssid\":\"%s\",\"bars\":%u,\"secured\":%s}",
                            (i == 0) ? "" : ",",
                            safe_ssid,
                            (unsigned int)g_scan_cache[i].bars,
                            g_scan_cache[i].secured ? "true" : "false");
    if (pos + 96 >= sizeof(buf))
      break;
  }
  snprintf(buf + pos, sizeof(buf) - pos, "]}");
  g_server.send(200, "application/json", buf);
}

static void handle_api_wifi_connect(void)
{
  if (g_server.hasArg("ssid"))
  {
    String ssid = g_server.arg("ssid");
    String pass = g_server.hasArg("pass") ? g_server.arg("pass") : String("");
    if (ssid.length() > 0)
      wifi_driver_connect(ssid.c_str(), pass.c_str(), true);
  }
  send_state_json();
}

static void handle_api_wifi_forget(void)
{
  wifi_driver_forget_sta();
  send_state_json();
}

static void handle_api_clock_theme(void)
{
  if (g_server.hasArg("id"))
  {
    int id = atoi(g_server.arg("id").c_str());
    if (id >= 0 && id < CLOCK_THEME_COUNT)
      scene_clock_set_theme((uint8_t)id);
  }
  send_state_json();
}

static void handle_api_clock_mascots(void)
{
  if (g_server.hasArg("mask"))
  {
    int mask = atoi(g_server.arg("mask").c_str());
    scene_clock_set_mascots((uint8_t)(mask & 0x0F));
  }
  send_state_json();
}

static void handle_api_weather_sync(void)
{
  time_weather_request_refresh();
  send_state_json();
}

static void handle_api_weather_loc(void)
{
  if (g_server.hasArg("auto"))
    time_weather_use_auto_location();
  else if (g_server.hasArg("q"))
  {
    String q = g_server.arg("q");
    q.trim();
    if (q.length() > 0)
      time_weather_set_city_query(q.c_str());
  }
  send_state_json();
}

static void send_custom_list_json(void)
{
  FsFileEntry list[CTAN_MAX_FILES];
  int count;
  int i;
  uint32_t tot_kb = 0;
  uint32_t used_kb = 0;
  uint32_t free_kb = 0;
  char safe_active[CTAN_NAME_MAX_LEN * 2];
  char buf[1536];
  size_t pos = 0;

  fs_storage_get_stats(&tot_kb, &used_kb, &free_kb);
  count = fs_storage_list_ctan(list, CTAN_MAX_FILES);
  json_escape(scene_custom_current_file(), safe_active, sizeof(safe_active));

  pos += (size_t)snprintf(buf + pos, sizeof(buf) - pos,
                          "{\"ready\":%s,\"total_kb\":%lu,\"used_kb\":%lu,\"free_kb\":%lu,"
                          "\"active\":\"%s\",\"files\":[",
                          fs_storage_is_ready() ? "true" : "false",
                          (unsigned long)tot_kb,
                          (unsigned long)used_kb,
                          (unsigned long)free_kb,
                          safe_active);

  for (i = 0; i < count; i++)
  {
    char safe_name[CTAN_NAME_MAX_LEN * 2];
    json_escape(list[i].name, safe_name, sizeof(safe_name));
    pos += (size_t)snprintf(buf + pos, sizeof(buf) - pos,
                            "%s{\"name\":\"%s\",\"size\":%lu}",
                            (i == 0) ? "" : ",",
                            safe_name,
                            (unsigned long)list[i].size_bytes);
    if (pos + 96 >= sizeof(buf))
      break;
  }
  snprintf(buf + pos, sizeof(buf) - pos, "]}");
  g_server.send(200, "application/json", buf);
}

static void handle_api_custom_select(void)
{
  AppState *state = app_state_get();
  if (g_server.hasArg("name"))
  {
    String nm = g_server.arg("name");
    if (scene_custom_select_file(nm.c_str()))
    {
      scene_manager_select(3);
      state->scene_index = scene_manager_current_index();
      storage_save_state(state);
    }
  }
  send_custom_list_json();
}

static void handle_api_custom_delete(void)
{
  if (g_server.hasArg("name"))
  {
    String nm = g_server.arg("name");
    bool was_active = (strcmp(nm.c_str(), scene_custom_current_file()) == 0);
    if (fs_storage_delete_ctan(nm.c_str()) && was_active)
      scene_custom_reload();
  }
  send_custom_list_json();
}

static void handle_api_custom_upload_data(void)
{
  HTTPUpload &up = g_server.upload();

  if (up.status == UPLOAD_FILE_START)
  {
    const char *raw = up.filename.c_str();
    const char *slash = strrchr(raw, '/');
    const char *base = (slash != NULL) ? (slash + 1) : raw;
    size_t len;

    g_upload_ok = false;
    g_upload_bytes = 0;
    snprintf(g_upload_name, sizeof(g_upload_name), "%s", base);
    len = strlen(g_upload_name);
    if (len < 5 || strcmp(g_upload_name + len - 5, ".ctan") != 0)
    {
      if (len + 5 < sizeof(g_upload_name))
        strcat(g_upload_name, ".ctan");
      else
        snprintf(g_upload_name, sizeof(g_upload_name), "anim.ctan");
    }
    g_upload_ok = fs_storage_write_begin(g_upload_name);
  }
  else if (up.status == UPLOAD_FILE_WRITE)
  {
    if (g_upload_ok)
    {
      if (g_upload_bytes + up.currentSize > CTAN_MAX_BYTES)
        g_upload_ok = false;
      else if (!fs_storage_write_chunk(up.buf, up.currentSize))
        g_upload_ok = false;
      else
        g_upload_bytes += up.currentSize;
    }
  }
  else if (up.status == UPLOAD_FILE_END)
  {
    fs_storage_write_end(g_upload_ok && g_upload_bytes > 16);
  }
  else if (up.status == UPLOAD_FILE_ABORTED)
  {
    g_upload_ok = false;
    fs_storage_write_end(false);
  }
}

static void send_ota_status_json(void)
{
  OtaStatus o;
  char safe_msg[96];
  char safe_cmsg[96];
  char safe_notes[192];
  char buf[768];

  ota_manager_get_status_copy(&o);
  json_escape(o.message, safe_msg, sizeof(safe_msg));
  json_escape(o.check_msg, safe_cmsg, sizeof(safe_cmsg));
  json_escape(o.remote_notes, safe_notes, sizeof(safe_notes));
  snprintf(buf, sizeof(buf),
           "{\"fw\":\"%s\",\"active_slot\":\"%s\",\"target_slot\":\"%s\","
           "\"state\":\"%s\",\"percent\":%u,\"written\":%lu,\"total\":%lu,\"msg\":\"%s\","
           "\"check_state\":\"%s\",\"has_update\":%s,\"remote_ver\":\"%s\","
           "\"remote_notes\":\"%s\",\"has_md5\":%s,\"check_msg\":\"%s\"}",
           FW_VERSION,
           o.active_slot,
           o.target_slot,
           ota_manager_state_name(o.state),
           (unsigned int)o.percent,
           (unsigned long)o.written_bytes,
           (unsigned long)o.total_bytes,
           safe_msg,
           ota_manager_check_name(o.check_state),
           o.has_update ? "true" : "false",
           o.remote_version,
           safe_notes,
           (strlen(o.remote_md5) == 32) ? "true" : "false",
           safe_cmsg);
  g_server.send(200, "application/json", buf);
}

static void handle_api_ota_check(void)
{
  ota_manager_check_remote();
  send_ota_status_json();
}

static void handle_api_ota_remote_start(void)
{
  bool force = g_server.hasArg("force") && (atoi(g_server.arg("force").c_str()) != 0);
  if (!ota_manager_start_remote(force))
  {
    g_server.send(400, "application/json", "{\"ok\":false,\"msg\":\"无法启动远程升级，请先检查更新并确认 Wi-Fi 已连接\"}");
    return;
  }
  send_ota_status_json();
}

static void handle_api_ota_upload_data(void)
{
  HTTPUpload &up = g_server.upload();

  if (up.status == UPLOAD_FILE_START)
  {
    uint32_t total = 0;
    if (g_server.hasArg("size"))
      total = (uint32_t)strtoul(g_server.arg("size").c_str(), NULL, 10);
    g_ota_upload_ok = ota_manager_begin_upload(total);
  }
  else if (up.status == UPLOAD_FILE_WRITE)
  {
    if (g_ota_upload_ok && !ota_manager_write_chunk(up.buf, up.currentSize))
      g_ota_upload_ok = false;
  }
  else if (up.status == UPLOAD_FILE_END)
  {
    if (g_ota_upload_ok)
      g_ota_upload_ok = ota_manager_finish_upload();
    else if (ota_manager_is_active())
      ota_manager_abort("传输中断");
  }
  else if (up.status == UPLOAD_FILE_ABORTED)
  {
    g_ota_upload_ok = false;
    ota_manager_abort("连接已中断");
  }
}

static void handle_api_ota_upload_done(void)
{
  if (!g_ota_upload_ok)
  {
    g_server.send(500, "application/json", "{\"ok\":false,\"msg\":\"OTA 升级失败，已恢复原系统\"}");
    return;
  }
  g_server.send(200, "application/json", "{\"ok\":true,\"msg\":\"升级成功，设备即将重启\"}");
}

static void handle_api_custom_upload_done(void)
{
  AppState *state = app_state_get();

  if (!g_upload_ok || g_upload_bytes <= 16)
  {
    g_server.send(400, "application/json", "{\"ok\":false,\"err\":\"upload_failed\"}");
    return;
  }

  if (scene_custom_select_file(g_upload_name))
  {
    scene_manager_select(3);
    state->scene_index = scene_manager_current_index();
    storage_save_state(state);
    send_custom_list_json();
    return;
  }

  fs_storage_delete_ctan(g_upload_name);
  g_server.send(400, "application/json", "{\"ok\":false,\"err\":\"invalid_ctan\"}");
}

typedef struct
{
  const char *uri;
  const char *mime;
  const uint8_t *data;
  size_t len;
} WebAsset;

static const WebAsset k_web_assets[] =
{
  {"/",                     "text/html; charset=utf-8",              web_index_html_gz,      web_index_html_gz_len},
  {"/pages/index.js",       "application/javascript; charset=utf-8", web_index_js_gz,        web_index_js_gz_len},
  {"/wifi",                    "text/html; charset=utf-8",              web_wifi_html_gz,       web_wifi_html_gz_len},
  {"/pages/wifi.js",           "application/javascript; charset=utf-8", web_wifi_js_gz,         web_wifi_js_gz_len},
  {"/ota",                     "text/html; charset=utf-8",              web_ota_html_gz,        web_ota_html_gz_len},
  {"/pages/ota.js",            "application/javascript; charset=utf-8", web_ota_js_gz,          web_ota_js_gz_len},
  {"/vendor/dawn-base.css", "text/css; charset=utf-8",               web_dawn_base_css_gz,   web_dawn_base_css_gz_len},
  {"/common/app.css",       "text/css; charset=utf-8",               web_app_css_gz,         web_app_css_gz_len},
  {"/common/common.js",     "application/javascript; charset=utf-8", web_common_js_gz,       web_common_js_gz_len},
  {"/scenes/tree",          "text/html; charset=utf-8",              web_tree_html_gz,       web_tree_html_gz_len},
  {"/scenes/tree/tree.js",  "application/javascript; charset=utf-8", web_tree_js_gz,         web_tree_js_gz_len},
  {"/scenes/fish",          "text/html; charset=utf-8",              web_fish_html_gz,       web_fish_html_gz_len},
  {"/scenes/fish/fish.js",  "application/javascript; charset=utf-8", web_fish_js_gz,         web_fish_js_gz_len},
  {"/scenes/clock",            "text/html; charset=utf-8",              web_clock_html_gz,      web_clock_html_gz_len},
  {"/scenes/clock/clock.js",   "application/javascript; charset=utf-8", web_clock_js_gz,        web_clock_js_gz_len},
  {"/scenes/custom",           "text/html; charset=utf-8",              web_custom_html_gz,     web_custom_html_gz_len},
  {"/scenes/custom/custom.js", "application/javascript; charset=utf-8", web_custom_js_gz,       web_custom_js_gz_len},
  {"/assets/fish-icons.js",    "application/javascript; charset=utf-8", web_fish_icons_js_gz,   web_fish_icons_js_gz_len}
};

#define WEB_ASSET_COUNT  (sizeof(k_web_assets) / sizeof(k_web_assets[0]))

static void handle_static_or_404(void)
{
  String uri = g_server.uri();
  size_t i;

  for (i = 0; i < WEB_ASSET_COUNT; i++)
  {
    if (strcmp(uri.c_str(), k_web_assets[i].uri) == 0)
    {
      send_gz(k_web_assets[i].mime, k_web_assets[i].data, k_web_assets[i].len);
      return;
    }
  }

  g_server.send(404, "text/plain", "Not Found");
}

bool web_portal_init(void)
{
  g_server.on("/api/state", HTTP_GET, send_state_json);
  g_server.on("/api/scene", HTTP_GET, handle_api_scene);
  g_server.on("/api/feed", HTTP_GET, handle_api_feed);
  g_server.on("/api/bright", HTTP_GET, handle_api_bright);
  g_server.on("/api/mirror", HTTP_GET, handle_api_mirror);
  g_server.on("/api/fish", HTTP_GET, handle_api_fish);
  g_server.on("/api/wifi_scan", HTTP_GET, handle_api_wifi_scan);
  g_server.on("/api/wifi_connect", HTTP_GET, handle_api_wifi_connect);
  g_server.on("/api/wifi_forget", HTTP_GET, handle_api_wifi_forget);
  g_server.on("/api/clock_theme", HTTP_GET, handle_api_clock_theme);
  g_server.on("/api/clock_mascots", HTTP_GET, handle_api_clock_mascots);
  g_server.on("/api/weather_sync", HTTP_GET, handle_api_weather_sync);
  g_server.on("/api/weather_loc", HTTP_GET, handle_api_weather_loc);
  g_server.on("/api/custom_list", HTTP_GET, send_custom_list_json);
  g_server.on("/api/custom_select", HTTP_GET, handle_api_custom_select);
  g_server.on("/api/custom_delete", HTTP_GET, handle_api_custom_delete);
  g_server.on("/api/custom_upload", HTTP_POST, handle_api_custom_upload_done, handle_api_custom_upload_data);
  g_server.on("/api/ota_status", HTTP_GET, send_ota_status_json);
  g_server.on("/api/ota_check", HTTP_GET, handle_api_ota_check);
  g_server.on("/api/ota_remote_start", HTTP_POST, handle_api_ota_remote_start);
  g_server.on("/api/ota_upload", HTTP_POST, handle_api_ota_upload_done, handle_api_ota_upload_data);
  g_server.onNotFound(handle_static_or_404);

  g_server.begin();
  g_started = true;
  return true;
}

void web_portal_poll(void)
{
  if (!g_started)
    return;
  g_server.handleClient();
}
