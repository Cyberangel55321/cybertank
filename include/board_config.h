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
#define SHOW_FPS_OVERLAY          1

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

#endif
