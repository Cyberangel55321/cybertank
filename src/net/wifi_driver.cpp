#include "net/wifi_driver.h"

#include <WiFi.h>
#include <ESPmDNS.h>
#include <string.h>
#include <stdio.h>
#include "core/storage.h"

static WifiInfo g_info;
static char g_sta_pass[WIFI_PASS_MAX_LEN];
static bool g_has_sta_cred = false;
static bool g_scan_running = false;
static uint32_t g_last_poll_ms = 0;
static uint32_t g_last_retry_ms = 0;

static void copy_ip_str(IPAddress ip, char *out, size_t out_len)
{
  snprintf(out, out_len, "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
}

static void start_mdns_if_needed(void)
{
  if (g_info.mdns_active)
    return;

  if (MDNS.begin(WIFI_MDNS_HOST))
  {
    MDNS.addService("http", "tcp", WEB_SERVER_PORT);
    g_info.mdns_active = true;
  }
}

static void start_sta_attempt(uint32_t now_ms)
{
  if (!g_has_sta_cred || g_info.sta_ssid[0] == '\0')
  {
    g_info.sta_status = WIFI_STA_IDLE;
    return;
  }

  WiFi.begin(g_info.sta_ssid, g_sta_pass);
  g_info.sta_status = WIFI_STA_CONNECTING;
  g_last_retry_ms = now_ms;
}

uint8_t wifi_driver_rssi_to_bars(int8_t rssi)
{
  if (rssi == 0)
    return 0;
  if (rssi >= -55)
    return 4;
  if (rssi >= -68)
    return 3;
  if (rssi >= -80)
    return 2;
  return 1;
}

bool wifi_driver_init(void)
{
  IPAddress ap_ip(WIFI_AP_IP_0, WIFI_AP_IP_1, WIFI_AP_IP_2, WIFI_AP_IP_3);
  IPAddress ap_mask(255, 255, 255, 0);

  memset(&g_info, 0, sizeof(g_info));
  g_sta_pass[0] = '\0';
  g_has_sta_cred = false;
  g_scan_running = false;
  snprintf(g_info.ap_ip, sizeof(g_info.ap_ip), "0.0.0.0");
  snprintf(g_info.sta_ip, sizeof(g_info.sta_ip), "0.0.0.0");

  WiFi.persistent(false);
  WiFi.mode(WIFI_AP_STA);
  WiFi.setSleep(false);
  WiFi.setAutoReconnect(true);
  WiFi.softAPConfig(ap_ip, ap_ip, ap_mask);

  g_info.ap_active = WiFi.softAP(WIFI_AP_SSID, WIFI_AP_PASS, WIFI_AP_CHANNEL, 0, WIFI_AP_MAX_CONN);
  if (g_info.ap_active)
  {
    copy_ip_str(WiFi.softAPIP(), g_info.ap_ip, sizeof(g_info.ap_ip));
    start_mdns_if_needed();
  }

  if (storage_load_wifi(g_info.sta_ssid, sizeof(g_info.sta_ssid), g_sta_pass, sizeof(g_sta_pass)))
  {
    g_has_sta_cred = true;
    start_sta_attempt(millis());
  }
  else
    g_info.sta_status = WIFI_STA_IDLE;

  g_last_poll_ms = millis();
  return g_info.ap_active;
}

void wifi_driver_connect(const char *ssid, const char *pass, bool save_to_nvs)
{
  if (ssid == NULL || ssid[0] == '\0')
    return;

  snprintf(g_info.sta_ssid, sizeof(g_info.sta_ssid), "%s", ssid);
  snprintf(g_sta_pass, sizeof(g_sta_pass), "%s", (pass != NULL) ? pass : "");
  g_has_sta_cred = true;

  if (save_to_nvs)
    storage_save_wifi(g_info.sta_ssid, g_sta_pass);

  WiFi.disconnect(false, false);
  start_sta_attempt(millis());
}

void wifi_driver_forget_sta(void)
{
  WiFi.disconnect(false, false);
  storage_clear_wifi();
  g_has_sta_cred = false;
  g_info.sta_ssid[0] = '\0';
  g_sta_pass[0] = '\0';
  g_info.sta_status = WIFI_STA_IDLE;
  g_info.rssi = 0;
  g_info.signal_bars = 0;
  snprintf(g_info.sta_ip, sizeof(g_info.sta_ip), "0.0.0.0");
}

bool wifi_driver_poll(uint32_t now_ms)
{
  WifiStaStatus prev_status;
  wl_status_t raw;

  if ((now_ms - g_last_poll_ms) < WIFI_POLL_INTERVAL_MS)
    return false;
  g_last_poll_ms = now_ms;

  prev_status = g_info.sta_status;
  g_info.ap_clients = (uint8_t)WiFi.softAPgetStationNum();

  if (!g_has_sta_cred)
  {
    g_info.sta_status = WIFI_STA_IDLE;
    g_info.rssi = 0;
    g_info.signal_bars = 0;
    return (g_info.sta_status != prev_status);
  }

  raw = WiFi.status();
  if (raw == WL_CONNECTED)
  {
    g_info.sta_status = WIFI_STA_CONNECTED;
    g_info.rssi = (int8_t)WiFi.RSSI();
    g_info.signal_bars = wifi_driver_rssi_to_bars(g_info.rssi);
    copy_ip_str(WiFi.localIP(), g_info.sta_ip, sizeof(g_info.sta_ip));
    start_mdns_if_needed();
  }
  else
  {
    g_info.rssi = 0;
    g_info.signal_bars = 0;
    snprintf(g_info.sta_ip, sizeof(g_info.sta_ip), "0.0.0.0");

    if (raw == WL_NO_SSID_AVAIL || raw == WL_CONNECT_FAILED || raw == WL_DISCONNECTED)
      g_info.sta_status = WIFI_STA_DISCONNECTED;
    else
      g_info.sta_status = WIFI_STA_CONNECTING;

    if (!g_scan_running && (now_ms - g_last_retry_ms) >= WIFI_STA_RECONNECT_MS)
      start_sta_attempt(now_ms);
  }

  return (g_info.sta_status != prev_status);
}

void wifi_driver_scan_start(void)
{
  if (WiFi.scanComplete() == WIFI_SCAN_RUNNING)
  {
    g_scan_running = true;
    return;
  }

  WiFi.scanDelete();
  WiFi.scanNetworks(true, false);
  g_scan_running = true;
}

int wifi_driver_scan_poll(WifiScanEntry *out_list, int max_count)
{
  int n = WiFi.scanComplete();
  int out_cnt = 0;
  int i;
  int j;

  if (n == WIFI_SCAN_RUNNING)
  {
    g_scan_running = true;
    return -1;
  }

  g_scan_running = false;
  if (n <= 0 || out_list == NULL || max_count <= 0)
  {
    if (n >= 0)
      WiFi.scanDelete();
    return 0;
  }

  for (i = 0; i < n; i++)
  {
    String s = WiFi.SSID(i);
    int8_t rssi = (int8_t)WiFi.RSSI(i);
    bool secured = (WiFi.encryptionType(i) != WIFI_AUTH_OPEN);
    int dup = -1;

    if (s.length() == 0)
      continue;

    for (j = 0; j < out_cnt; j++)
    {
      if (strcmp(out_list[j].ssid, s.c_str()) == 0)
      {
        dup = j;
        break;
      }
    }

    if (dup >= 0)
    {
      if (rssi > out_list[dup].rssi)
      {
        out_list[dup].rssi = rssi;
        out_list[dup].bars = wifi_driver_rssi_to_bars(rssi);
      }
      continue;
    }

    if (out_cnt < max_count)
    {
      snprintf(out_list[out_cnt].ssid, sizeof(out_list[out_cnt].ssid), "%s", s.c_str());
      out_list[out_cnt].rssi = rssi;
      out_list[out_cnt].bars = wifi_driver_rssi_to_bars(rssi);
      out_list[out_cnt].secured = secured;
      out_cnt++;
    }
  }

  for (i = 0; i < out_cnt - 1; i++)
  {
    for (j = i + 1; j < out_cnt; j++)
    {
      if (out_list[j].rssi > out_list[i].rssi)
      {
        WifiScanEntry tmp = out_list[i];
        out_list[i] = out_list[j];
        out_list[j] = tmp;
      }
    }
  }

  WiFi.scanDelete();
  return out_cnt;
}

bool wifi_driver_is_sta_connected(void)
{
  return (g_info.sta_status == WIFI_STA_CONNECTED);
}

const WifiInfo *wifi_driver_get_info(void)
{
  return &g_info;
}

const char *wifi_driver_status_name(WifiStaStatus status)
{
  if (status == WIFI_STA_IDLE)
    return "IDLE";
  if (status == WIFI_STA_CONNECTING)
    return "CONNECTING";
  if (status == WIFI_STA_CONNECTED)
    return "CONNECTED";
  return "DISCONNECTED";
}
