#ifndef BOARD_CONFIG_H
#define BOARD_CONFIG_H

#include <stdint.h>
#include <stdbool.h>
#include <driver/spi_master.h>

#define BOARD_SERIAL_BAUD         115200

#define SCREEN_WIDTH              240
#define SCREEN_HEIGHT             240
#define PRISM_SAFE_MARGIN_PX      12

#define PIN_TFT_SCK               12
#define PIN_TFT_MOSI              11
#define PIN_TFT_MISO              -1
#define PIN_TFT_RST               10
#define PIN_TFT_DC                9
#define PIN_TFT_CS                8
#define PIN_TFT_BLK               18

#define TFT_SPI_HOST              SPI2_HOST
#define TFT_SPI_FREQ_WRITE        80000000
#define TFT_SPI_FREQ_READ         16000000
#define TFT_SPI_MODE              0
#define TFT_SPI_DMA_CHANNEL       SPI_DMA_CH_AUTO

#define TFT_INVERT_COLORS         1
#define TFT_RGB_ORDER             0
#define TFT_MEMORY_WIDTH          240
#define TFT_MEMORY_HEIGHT         320
#define TFT_OFFSET_X              0
#define TFT_OFFSET_Y              0
#define TFT_DEFAULT_ROTATION      0
#define TFT_DEFAULT_MIRROR        1

#define TARGET_FPS                60
#define FRAME_INTERVAL_US         (1000000UL / TARGET_FPS)
#define SHOW_FPS_OVERLAY          0

#define TFT_BL_PWM_FREQ           5000
#define TFT_BL_PWM_CHANNEL        0
#define TFT_BL_INVERT             0
#define TFT_BL_DEFAULT_BRIGHTNESS 160

#define PIN_BTN_BOOT              0
#define BTN_BOOT_ACTIVE_LOW       1
#define BTN_DEBOUNCE_MS           30UL
#define BTN_DOUBLE_CLICK_MS       400UL
#define BTN_LONG_PRESS_MS         1000UL
#define BTN_VERY_LONG_PRESS_MS    5000UL

#define WIFI_AP_SSID              "CyberTank-S3"
#define WIFI_AP_PASS              "12345678"
#define WIFI_AP_IP_0              192
#define WIFI_AP_IP_1              168
#define WIFI_AP_IP_2              4
#define WIFI_AP_IP_3              1
#define WIFI_MDNS_HOST            "cybertank"
#define WIFI_AP_CHANNEL           1
#define WIFI_AP_MAX_CONN          4
#define WIFI_POLL_INTERVAL_MS     500UL
#define WIFI_STA_RECONNECT_MS     15000UL
#define WIFI_SCAN_MAX_RESULTS     16
#define WIFI_SSID_MAX_LEN         33
#define WIFI_PASS_MAX_LEN         65
#define WEB_SERVER_PORT           80

#define NTP_TZ_INFO               "CST-8"
#define NTP_SERVER_1              "ntp.aliyun.com"
#define NTP_SERVER_2              "ntp.tencent.com"
#define NTP_SERVER_3              "pool.ntp.org"
#define WEATHER_SYNC_INTERVAL_MS  3600000UL
#define WEATHER_RETRY_INTERVAL_MS 15000UL
#define WEATHER_HTTP_TIMEOUT_MS   4000
#define WEATHER_TASK_STACK_BYTES  5120
#define WEATHER_TASK_CORE         0
#define WEATHER_CITY_MAX_LEN      32
#define WEATHER_DEFAULT_CITY      "杭州市"
#define WEATHER_DEFAULT_LAT       30.2741f
#define WEATHER_DEFAULT_LON       120.1551f

#define CTAN_DIR                  "/ctan"
#define CTAN_MAX_FILES            16
#define CTAN_NAME_MAX_LEN         32
#define CTAN_MAX_BYTES            (4UL * 1024UL * 1024UL)

#define FW_VERSION                "1.0.0"
#define OTA_MANIFEST_URL          "https://cyberangel55321.github.io/cybertank/version.json"
#define OTA_HTTP_TIMEOUT_MS       15000

#endif
