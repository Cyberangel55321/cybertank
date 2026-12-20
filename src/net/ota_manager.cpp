#include "net/ota_manager.h"

#include <Arduino.h>
#include <Update.h>
#include <esp_ota_ops.h>
#include <stdio.h>
#include <string.h>
#include "board_config.h"
#include "core/app_state.h"
#include "drivers/display_driver.h"
#include "scenes/scene_custom.h"
#include "scenes/scene_manager.h"

#define SAFE_L              PRISM_SAFE_MARGIN_PX
#define SAFE_T              PRISM_SAFE_MARGIN_PX
#define SAFE_SIZE           (SCREEN_WIDTH - PRISM_SAFE_MARGIN_PX * 2)
#define OTA_REBOOT_DELAY_MS 900UL
#define OTA_FAIL_HOLD_MS    2200UL

static OtaStatus g_ota;
static int g_last_drawn_pct = -1;
static OtaState g_last_drawn_state = OTA_IDLE;
static uint32_t g_reboot_at_ms = 0;
static uint32_t g_recover_at_ms = 0;

static void draw_centered_utf8(int y, const char *text, uint16_t col)
{
  int w = display_measure_utf8_width(text);
  int x = SAFE_L + (SAFE_SIZE - w) / 2;
  if (x < SAFE_L + 4)
    x = SAFE_L + 4;
  display_draw_utf8_text(x, y, text, col, SAFE_L + 2, y - 2, SAFE_SIZE - 4, 22);
}

static void draw_ota_screen(const char *sub_text)
{
  char title_buf[32];
  char ver_buf[32];
  uint16_t accent = display_rgb565(56, 189, 248);
  uint16_t ok_col = display_rgb565(45, 212, 191);
  uint16_t err_col = display_rgb565(251, 113, 133);
  uint16_t dim = display_rgb565(28, 46, 68);
  uint16_t track = display_rgb565(20, 30, 44);
  uint16_t white = display_rgb565(242, 248, 255);
  uint16_t muted = display_rgb565(132, 154, 180);
  uint16_t bar_col = accent;
  int bar_x = SAFE_L + 24;
  int bar_y = 116;
  int bar_w = SAFE_SIZE - 48;
  int bar_h = 14;
  int fill_w;

  if (g_ota.state == OTA_SUCCESS)
    bar_col = ok_col;
  else if (g_ota.state == OTA_FAILED)
    bar_col = err_col;

  display_clear(COLOR_BLACK);
  display_draw_round_rect(SAFE_L + 4, SAFE_T + 4, SAFE_SIZE - 8, SAFE_SIZE - 8, 12, dim);

  if (g_ota.state == OTA_FAILED)
    snprintf(title_buf, sizeof(title_buf), "升级失败");
  else if (g_ota.state == OTA_SUCCESS)
    snprintf(title_buf, sizeof(title_buf), "升级完成 100%%");
  else
    snprintf(title_buf, sizeof(title_buf), "正在升级 %u%%", (unsigned int)g_ota.percent);

  draw_centered_utf8(82, title_buf, white);

  display_fill_round_rect(bar_x, bar_y, bar_w, bar_h, 7, track);
  display_draw_round_rect(bar_x, bar_y, bar_w, bar_h, 7, dim);
  fill_w = (int)((uint32_t)(bar_w - 4) * (uint32_t)g_ota.percent / 100U);
  if (fill_w < 6 && g_ota.percent > 0)
    fill_w = 6;
  if (fill_w > 0)
    display_fill_round_rect(bar_x + 2, bar_y + 2, fill_w, bar_h - 4, 5, bar_col);

  if (sub_text != NULL && sub_text[0] != '\0')
    draw_centered_utf8(146, sub_text, (g_ota.state == OTA_FAILED) ? err_col : accent);

  snprintf(ver_buf, sizeof(ver_buf), "v%s -> %s", FW_VERSION, g_ota.target_slot);
  draw_centered_utf8(184, ver_buf, muted);

  display_flush();
  g_last_drawn_pct = (int)g_ota.percent;
  g_last_drawn_state = g_ota.state;
}

void ota_manager_init(void)
{
  const esp_partition_t *run_part;
  const esp_partition_t *next_part;

  memset(&g_ota, 0, sizeof(g_ota));
  g_ota.state = OTA_IDLE;
  snprintf(g_ota.active_slot, sizeof(g_ota.active_slot), "unknown");
  snprintf(g_ota.target_slot, sizeof(g_ota.target_slot), "unknown");
  snprintf(g_ota.message, sizeof(g_ota.message), "ready");

  run_part = esp_ota_get_running_partition();
  if (run_part != NULL)
    snprintf(g_ota.active_slot, sizeof(g_ota.active_slot), "%s", run_part->label);

  next_part = esp_ota_get_next_update_partition(NULL);
  if (next_part != NULL)
    snprintf(g_ota.target_slot, sizeof(g_ota.target_slot), "%s", next_part->label);

  g_last_drawn_pct = -1;
  g_last_drawn_state = OTA_IDLE;
  g_reboot_at_ms = 0;
  g_recover_at_ms = 0;
}

bool ota_manager_is_active(void)
{
  return g_ota.state != OTA_IDLE;
}

bool ota_manager_begin_upload(uint32_t total_bytes)
{
  size_t req_size;

  if (ota_manager_is_active())
    return false;

  scene_custom_release_buffer();

  g_ota.state = OTA_RUNNING;
  g_ota.percent = 0;
  g_ota.written_bytes = 0;
  g_ota.total_bytes = total_bytes;
  g_reboot_at_ms = 0;
  g_recover_at_ms = 0;
  snprintf(g_ota.message, sizeof(g_ota.message), "写入固件中...");

  req_size = (total_bytes > 0) ? (size_t)total_bytes : UPDATE_SIZE_UNKNOWN;
  if (!Update.begin(req_size, U_FLASH))
  {
    ota_manager_abort("分区初始化失败");
    return false;
  }

  g_last_drawn_pct = -1;
  draw_ota_screen(g_ota.message);
  return true;
}

bool ota_manager_write_chunk(const uint8_t *data, size_t len)
{
  uint8_t pct;

  if (g_ota.state != OTA_RUNNING || data == NULL)
    return false;
  if (len == 0)
    return true;

  if (Update.write((uint8_t *)data, len) != len)
  {
    ota_manager_abort("闪存写入失败");
    return false;
  }

  g_ota.written_bytes += (uint32_t)len;
  if (g_ota.total_bytes > 0)
  {
    uint32_t calc = (uint32_t)(((uint64_t)g_ota.written_bytes * 100ULL) / (uint64_t)g_ota.total_bytes);
    pct = (calc > 99U) ? 99U : (uint8_t)calc;
  }
  else
  {
    uint32_t est = g_ota.written_bytes / 16384U;
    pct = (est > 99U) ? 99U : (uint8_t)est;
  }

  g_ota.percent = pct;
  if ((int)g_ota.percent != g_last_drawn_pct)
    draw_ota_screen(g_ota.message);

  return true;
}

bool ota_manager_finish_upload(void)
{
  if (g_ota.state != OTA_RUNNING)
    return false;

  g_ota.state = OTA_VERIFYING;
  snprintf(g_ota.message, sizeof(g_ota.message), "校验固件中...");
  draw_ota_screen(g_ota.message);

  if (!Update.end(true))
  {
    ota_manager_abort("固件校验失败");
    return false;
  }

  g_ota.state = OTA_SUCCESS;
  g_ota.percent = 100;
  snprintf(g_ota.message, sizeof(g_ota.message), "即将自动重启");
  draw_ota_screen(g_ota.message);
  g_reboot_at_ms = millis() + OTA_REBOOT_DELAY_MS;
  return true;
}

void ota_manager_abort(const char *reason)
{
  Update.abort();
  g_ota.state = OTA_FAILED;
  snprintf(g_ota.message, sizeof(g_ota.message), "%s",
           (reason != NULL && reason[0] != '\0') ? reason : "已恢复原系统");
  draw_ota_screen(g_ota.message);
  g_reboot_at_ms = 0;
  g_recover_at_ms = millis() + OTA_FAIL_HOLD_MS;
}

void ota_manager_poll(uint32_t now_ms)
{
  if (g_ota.state == OTA_SUCCESS && g_reboot_at_ms != 0 && (int32_t)(now_ms - g_reboot_at_ms) >= 0)
  {
    g_reboot_at_ms = 0;
    ESP.restart();
    return;
  }

  if (g_ota.state == OTA_FAILED && g_recover_at_ms != 0 && (int32_t)(now_ms - g_recover_at_ms) >= 0)
  {
    AppState *state = app_state_get();
    g_recover_at_ms = 0;
    g_ota.state = OTA_IDLE;
    g_ota.percent = 0;
    g_ota.written_bytes = 0;
    g_ota.total_bytes = 0;
    snprintf(g_ota.message, sizeof(g_ota.message), "ready");
    scene_manager_select(state->scene_index);
  }
}

const OtaStatus *ota_manager_get_status(void)
{
  return &g_ota;
}

const char *ota_manager_state_name(OtaState state)
{
  if (state == OTA_RUNNING)
    return "RUNNING";
  if (state == OTA_VERIFYING)
    return "VERIFYING";
  if (state == OTA_SUCCESS)
    return "SUCCESS";
  if (state == OTA_FAILED)
    return "FAILED";
  return "IDLE";
}
