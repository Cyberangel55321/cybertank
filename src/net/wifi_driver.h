#ifndef WIFI_DRIVER_H
#define WIFI_DRIVER_H

#include <stdint.h>
#include <stdbool.h>
#include "board_config.h"

#ifdef __cplusplus
extern "C"
{
#endif

typedef enum
{
  WIFI_STA_IDLE = 0,
  WIFI_STA_CONNECTING,
  WIFI_STA_CONNECTED,
  WIFI_STA_DISCONNECTED
} WifiStaStatus;

typedef struct
{
  bool ap_active;
  bool mdns_active;
  WifiStaStatus sta_status;
  uint8_t ap_clients;
  uint8_t signal_bars;
  int8_t rssi;
  char ap_ip[16];
  char sta_ip[16];
  char sta_ssid[WIFI_SSID_MAX_LEN];
} WifiInfo;

typedef struct
{
  char ssid[WIFI_SSID_MAX_LEN];
  int8_t rssi;
  uint8_t bars;
  bool secured;
} WifiScanEntry;

bool wifi_driver_init(void);
void wifi_driver_connect(const char *ssid, const char *pass, bool save_to_nvs);
void wifi_driver_forget_sta(void);
bool wifi_driver_poll(uint32_t now_ms);
bool wifi_driver_is_sta_connected(void);
uint8_t wifi_driver_rssi_to_bars(int8_t rssi);
void wifi_driver_scan_start(void);
int wifi_driver_scan_poll(WifiScanEntry *out_list, int max_count);
const WifiInfo *wifi_driver_get_info(void);
const char *wifi_driver_status_name(WifiStaStatus status);

#ifdef __cplusplus
}
#endif

#endif
