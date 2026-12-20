#include "net/ota_manager.h"

#include <Arduino.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <Update.h>
#include <WiFiClientSecure.h>
#include <esp_ota_ops.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "board_config.h"
#include "core/app_state.h"
#include "drivers/display_driver.h"
#include "net/wifi_driver.h"
#include "scenes/scene_custom.h"
#include "scenes/scene_manager.h"

#define OTA_REBOOT_DELAY_MS 900UL
#define OTA_FAIL_HOLD_MS    2400UL
#define OTA_TASK_STACK      6144
#define OTA_CHUNK_SIZE      1024

static OtaStatus g_ota;
static portMUX_TYPE g_ota_mux = portMUX_INITIALIZER_UNLOCKED;
static volatile bool g_screen_dirty = false;
static volatile bool g_restore_canvas_pending = false;
static bool g_direct_mode_on = false;
static int g_last_drawn_pct = -1;
static uint32_t g_reboot_at_ms = 0;
static uint32_t g_recover_at_ms = 0;
static TaskHandle_t g_check_task = NULL;
static TaskHandle_t g_remote_task = NULL;

static void enter_ota_memory_mode(void)
{
  if (g_direct_mode_on)
    return;
  scene_custom_release_buffer();
  display_enter_direct_mode();
  g_direct_mode_on = true;
  Serial.printf("[S6.2] Direct OTA mode ON | FreeHeap=%lu MaxAlloc=%lu\n",
                (unsigned long)ESP.getFreeHeap(),
                (unsigned long)ESP.getMaxAllocHeap());
}

static void exit_ota_memory_mode(void)
{
  AppState *state = app_state_get();
  if (!g_direct_mode_on)
    return;
  display_exit_direct_mode();
  g_direct_mode_on = false;
  scene_manager_select(state->scene_index);
}

static void draw_ota_screen(const OtaStatus *st)
{
  char title_buf[32];
  char ver_buf[40];
  uint8_t tone = 0;

  if (st->state == OTA_SUCCESS)
  {
    tone = 1;
    snprintf(title_buf, sizeof(title_buf), "升级完成 100%%");
  }
  else if (st->state == OTA_FAILED)
  {
    tone = 2;
    snprintf(title_buf, sizeof(title_buf), "升级失败");
  }
  else if (st->check_state == OTA_CHECK_BUSY && st->state == OTA_IDLE)
  {
    snprintf(title_buf, sizeof(title_buf), "正在检查更新");
  }
  else
  {
    snprintf(title_buf, sizeof(title_buf), "正在升级 %u%%", (unsigned int)st->percent);
  }

  snprintf(ver_buf, sizeof(ver_buf), "v%s -> %s", FW_VERSION, st->target_slot);
  display_draw_ota_direct(
    st->percent,
    title_buf,
    (st->state == OTA_IDLE) ? st->check_msg : st->message,
    ver_buf,
    tone
  );
  g_last_drawn_pct = (int)st->percent;
}

static bool json_extract_str(const char *json, const char *key, char *out, size_t out_size)
{
  char pat[36];
  const char *p;
  size_t i = 0;

  if (json == NULL || key == NULL || out == NULL || out_size < 2)
    return false;

  snprintf(pat, sizeof(pat), "\"%s\"", key);
  p = strstr(json, pat);
  if (p == NULL)
    return false;

  p += strlen(pat);
  while (*p == ' ' || *p == '\t' || *p == ':')
    p++;
  if (*p != '"')
    return false;
  p++;

  while (*p != '\0' && *p != '"' && i < (out_size - 1))
  {
    if (*p == '\\' && p[1] != '\0')
      p++;
    out[i++] = *p++;
  }
  out[i] = '\0';
  return i > 0;
}

static void parse_semver(const char *s, int *maj, int *min, int *pat)
{
  *maj = 0;
  *min = 0;
  *pat = 0;
  if (s == NULL)
    return;
  if (*s == 'v' || *s == 'V')
    s++;
  sscanf(s, "%d.%d.%d", maj, min, pat);
}

static int compare_semver(const char *a, const char *b)
{
  int a0;
  int a1;
  int a2;
  int b0;
  int b1;
  int b2;

  parse_semver(a, &a0, &a1, &a2);
  parse_semver(b, &b0, &b1, &b2);

  if (a0 != b0)
    return (a0 > b0) ? 1 : -1;
  if (a1 != b1)
    return (a1 > b1) ? 1 : -1;
  if (a2 != b2)
    return (a2 > b2) ? 1 : -1;
  return 0;
}

static void set_remote_fail(const char *reason)
{
  Update.abort();
  Serial.printf("[S6.2] Remote OTA failed: %s (FreeHeap=%lu)\n",
                (reason != NULL) ? reason : "unknown",
                (unsigned long)ESP.getFreeHeap());
  portENTER_CRITICAL(&g_ota_mux);
  g_ota.state = OTA_FAILED;
  snprintf(g_ota.message, sizeof(g_ota.message), "%s",
           (reason != NULL && reason[0] != '\0') ? reason : "已恢复原系统");
  g_reboot_at_ms = 0;
  g_recover_at_ms = millis() + OTA_FAIL_HOLD_MS;
  g_screen_dirty = true;
  portEXIT_CRITICAL(&g_ota_mux);
}

static void remote_check_task(void *arg)
{
  int code = -1;
  String body;
  char ver[20];
  char url[160];
  char md5[36];
  char notes[96];
  int attempt;

  (void)arg;
  ver[0] = '\0';
  url[0] = '\0';
  md5[0] = '\0';
  notes[0] = '\0';

  for (attempt = 0; attempt < 2; attempt++)
  {
    WiFiClientSecure client;
    HTTPClient http;

    client.setInsecure();
    http.setTimeout(OTA_HTTP_TIMEOUT_MS);
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);

    if (http.begin(client, OTA_MANIFEST_URL))
    {
      code = http.GET();
      if (code == HTTP_CODE_OK)
        body = http.getString();
      else
        Serial.printf("[S6.2] Check attempt %d failed: HTTP %d (%s)\n",
                      attempt + 1, code, http.errorToString(code).c_str());
      http.end();
      if (code == HTTP_CODE_OK && body.length() > 0)
        break;
    }
    vTaskDelay(pdMS_TO_TICKS(400));
  }

  if (code != HTTP_CODE_OK || body.length() == 0)
  {
    portENTER_CRITICAL(&g_ota_mux);
    g_ota.check_state = OTA_CHECK_ERR;
    snprintf(g_ota.check_msg, sizeof(g_ota.check_msg), "拉取清单失败 (HTTP %d)", code);
    g_restore_canvas_pending = true;
    portEXIT_CRITICAL(&g_ota_mux);
    g_check_task = NULL;
    vTaskDelete(NULL);
    return;
  }

  if (!json_extract_str(body.c_str(), "version", ver, sizeof(ver)) ||
      !json_extract_str(body.c_str(), "url", url, sizeof(url)))
  {
    portENTER_CRITICAL(&g_ota_mux);
    g_ota.check_state = OTA_CHECK_ERR;
    snprintf(g_ota.check_msg, sizeof(g_ota.check_msg), "version.json 格式无效");
    g_restore_canvas_pending = true;
    portEXIT_CRITICAL(&g_ota_mux);
    g_check_task = NULL;
    vTaskDelete(NULL);
    return;
  }

  json_extract_str(body.c_str(), "md5", md5, sizeof(md5));
  json_extract_str(body.c_str(), "notes", notes, sizeof(notes));

  portENTER_CRITICAL(&g_ota_mux);
  snprintf(g_ota.remote_version, sizeof(g_ota.remote_version), "%s", ver);
  snprintf(g_ota.remote_url, sizeof(g_ota.remote_url), "%s", url);
  snprintf(g_ota.remote_md5, sizeof(g_ota.remote_md5), "%s", md5);
  snprintf(g_ota.remote_notes, sizeof(g_ota.remote_notes), "%s", notes);
  g_ota.has_update = (compare_semver(ver, FW_VERSION) > 0);
  g_ota.check_state = OTA_CHECK_OK;
  snprintf(g_ota.check_msg, sizeof(g_ota.check_msg),
           g_ota.has_update ? "发现新版本" : "当前已是最新版本");
  g_restore_canvas_pending = true;
  portEXIT_CRITICAL(&g_ota_mux);

  Serial.printf("[S6.2] Check OK: remote=v%s has_update=%d\n", ver, g_ota.has_update ? 1 : 0);
  g_check_task = NULL;
  vTaskDelete(NULL);
}

static void remote_ota_task(void *arg)
{
  uint8_t buf[OTA_CHUNK_SIZE];
  WiFiClientSecure client;
  HTTPClient http;
  char url[160];
  char md5[36];
  int code = -1;
  int content_len;
  uint32_t written = 0;
  uint32_t last_rx_ms;
  WiFiClient *stream;
  int attempt;

  (void)arg;
  portENTER_CRITICAL(&g_ota_mux);
  snprintf(url, sizeof(url), "%s", g_ota.remote_url);
  snprintf(md5, sizeof(md5), "%s", g_ota.remote_md5);
  portEXIT_CRITICAL(&g_ota_mux);

  client.setInsecure();
  http.setTimeout(OTA_HTTP_TIMEOUT_MS);
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);

  for (attempt = 0; attempt < 2; attempt++)
  {
    if (!http.begin(client, url))
    {
      vTaskDelay(pdMS_TO_TICKS(500));
      continue;
    }
    code = http.GET();
    if (code == HTTP_CODE_OK)
      break;
    Serial.printf("[S6.2] Firmware GET attempt %d failed: HTTP %d (%s)\n",
                  attempt + 1, code, http.errorToString(code).c_str());
    http.end();
    vTaskDelay(pdMS_TO_TICKS(600));
  }

  if (code != HTTP_CODE_OK)
  {
    char err[48];
    snprintf(err, sizeof(err), "下载失败 HTTP %d", code);
    set_remote_fail(err);
    g_remote_task = NULL;
    vTaskDelete(NULL);
    return;
  }

  content_len = http.getSize();
  if (content_len <= 0)
  {
    http.end();
    set_remote_fail("固件长度无效");
    g_remote_task = NULL;
    vTaskDelete(NULL);
    return;
  }

  portENTER_CRITICAL(&g_ota_mux);
  g_ota.total_bytes = (uint32_t)content_len;
  snprintf(g_ota.message, sizeof(g_ota.message), "正在下载写入...");
  g_screen_dirty = true;
  portEXIT_CRITICAL(&g_ota_mux);

  if (!Update.begin((size_t)content_len, U_FLASH))
  {
    http.end();
    set_remote_fail("分区空间不足");
    g_remote_task = NULL;
    vTaskDelete(NULL);
    return;
  }

  if (strlen(md5) == 32)
    Update.setMD5(md5);

  stream = http.getStreamPtr();
  last_rx_ms = millis();

  while (written < (uint32_t)content_len)
  {
    int avail = stream->available();
    if (avail > 0)
    {
      size_t to_read = (size_t)avail;
      size_t remain = (size_t)((uint32_t)content_len - written);
      size_t got;
      uint8_t pct;

      if (to_read > OTA_CHUNK_SIZE)
        to_read = OTA_CHUNK_SIZE;
      if (to_read > remain)
        to_read = remain;

      got = stream->readBytes(buf, to_read);
      if (got == 0)
      {
        vTaskDelay(pdMS_TO_TICKS(5));
        continue;
      }

      if (Update.write(buf, got) != got)
      {
        http.end();
        set_remote_fail("闪存写入失败");
        g_remote_task = NULL;
        vTaskDelete(NULL);
        return;
      }

      written += (uint32_t)got;
      last_rx_ms = millis();
      pct = (uint8_t)(((uint64_t)written * 100ULL) / (uint64_t)content_len);
      if (pct > 99U)
        pct = 99U;

      portENTER_CRITICAL(&g_ota_mux);
      g_ota.written_bytes = written;
      if (pct != g_ota.percent)
      {
        g_ota.percent = pct;
        g_screen_dirty = true;
      }
      portEXIT_CRITICAL(&g_ota_mux);
    }
    else
    {
      if (!http.connected() || (millis() - last_rx_ms) > (uint32_t)OTA_HTTP_TIMEOUT_MS)
      {
        http.end();
        set_remote_fail("网络中断已恢复");
        g_remote_task = NULL;
        vTaskDelete(NULL);
        return;
      }
      vTaskDelay(pdMS_TO_TICKS(10));
    }
  }

  http.end();

  portENTER_CRITICAL(&g_ota_mux);
  g_ota.state = OTA_VERIFYING;
  snprintf(g_ota.message, sizeof(g_ota.message), "校验固件中...");
  g_screen_dirty = true;
  portEXIT_CRITICAL(&g_ota_mux);

  if (!Update.end(true))
  {
    set_remote_fail("固件校验失败");
    g_remote_task = NULL;
    vTaskDelete(NULL);
    return;
  }

  portENTER_CRITICAL(&g_ota_mux);
  g_ota.state = OTA_SUCCESS;
  g_ota.percent = 100;
  snprintf(g_ota.message, sizeof(g_ota.message), "即将自动重启");
  g_reboot_at_ms = millis() + OTA_REBOOT_DELAY_MS;
  g_screen_dirty = true;
  portEXIT_CRITICAL(&g_ota_mux);

  g_remote_task = NULL;
  vTaskDelete(NULL);
}

void ota_manager_init(void)
{
  const esp_partition_t *run_part;
  const esp_partition_t *next_part;

  memset(&g_ota, 0, sizeof(g_ota));
  g_ota.state = OTA_IDLE;
  g_ota.check_state = OTA_CHECK_IDLE;
  snprintf(g_ota.active_slot, sizeof(g_ota.active_slot), "unknown");
  snprintf(g_ota.target_slot, sizeof(g_ota.target_slot), "unknown");
  snprintf(g_ota.message, sizeof(g_ota.message), "ready");
  snprintf(g_ota.check_msg, sizeof(g_ota.check_msg), "未检查");

  run_part = esp_ota_get_running_partition();
  if (run_part != NULL)
    snprintf(g_ota.active_slot, sizeof(g_ota.active_slot), "%s", run_part->label);

  next_part = esp_ota_get_next_update_partition(NULL);
  if (next_part != NULL)
    snprintf(g_ota.target_slot, sizeof(g_ota.target_slot), "%s", next_part->label);

  g_screen_dirty = false;
  g_restore_canvas_pending = false;
  g_direct_mode_on = false;
  g_last_drawn_pct = -1;
  g_reboot_at_ms = 0;
  g_recover_at_ms = 0;
}

bool ota_manager_is_active(void)
{
  bool active;
  portENTER_CRITICAL(&g_ota_mux);
  active = (g_ota.state != OTA_IDLE) || (g_ota.check_state == OTA_CHECK_BUSY) || g_direct_mode_on;
  portEXIT_CRITICAL(&g_ota_mux);
  return active;
}

bool ota_manager_begin_upload(uint32_t total_bytes)
{
  size_t req_size;
  OtaStatus snap;

  if (ota_manager_is_active())
    return false;

  enter_ota_memory_mode();

  portENTER_CRITICAL(&g_ota_mux);
  g_ota.state = OTA_RUNNING;
  g_ota.percent = 0;
  g_ota.written_bytes = 0;
  g_ota.total_bytes = total_bytes;
  g_reboot_at_ms = 0;
  g_recover_at_ms = 0;
  snprintf(g_ota.message, sizeof(g_ota.message), "写入固件中...");
  snap = g_ota;
  portEXIT_CRITICAL(&g_ota_mux);

  req_size = (total_bytes > 0) ? (size_t)total_bytes : UPDATE_SIZE_UNKNOWN;
  if (!Update.begin(req_size, U_FLASH))
  {
    ota_manager_abort("分区初始化失败");
    return false;
  }

  g_last_drawn_pct = -1;
  draw_ota_screen(&snap);
  return true;
}

bool ota_manager_write_chunk(const uint8_t *data, size_t len)
{
  uint8_t pct;
  bool need_draw = false;
  OtaStatus snap;

  if (g_ota.state != OTA_RUNNING || data == NULL)
    return false;
  if (len == 0)
    return true;

  if (Update.write((uint8_t *)data, len) != len)
  {
    ota_manager_abort("闪存写入失败");
    return false;
  }

  portENTER_CRITICAL(&g_ota_mux);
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
  {
    snap = g_ota;
    need_draw = true;
  }
  portEXIT_CRITICAL(&g_ota_mux);

  if (need_draw)
    draw_ota_screen(&snap);
  return true;
}

bool ota_manager_finish_upload(void)
{
  OtaStatus snap;

  if (g_ota.state != OTA_RUNNING)
    return false;

  portENTER_CRITICAL(&g_ota_mux);
  g_ota.state = OTA_VERIFYING;
  snprintf(g_ota.message, sizeof(g_ota.message), "校验固件中...");
  snap = g_ota;
  portEXIT_CRITICAL(&g_ota_mux);
  draw_ota_screen(&snap);

  if (!Update.end(true))
  {
    ota_manager_abort("固件校验失败");
    return false;
  }

  portENTER_CRITICAL(&g_ota_mux);
  g_ota.state = OTA_SUCCESS;
  g_ota.percent = 100;
  snprintf(g_ota.message, sizeof(g_ota.message), "即将自动重启");
  g_reboot_at_ms = millis() + OTA_REBOOT_DELAY_MS;
  snap = g_ota;
  portEXIT_CRITICAL(&g_ota_mux);
  draw_ota_screen(&snap);
  return true;
}

void ota_manager_abort(const char *reason)
{
  OtaStatus snap;

  Update.abort();
  portENTER_CRITICAL(&g_ota_mux);
  g_ota.state = OTA_FAILED;
  snprintf(g_ota.message, sizeof(g_ota.message), "%s",
           (reason != NULL && reason[0] != '\0') ? reason : "已恢复原系统");
  g_reboot_at_ms = 0;
  g_recover_at_ms = millis() + OTA_FAIL_HOLD_MS;
  snap = g_ota;
  portEXIT_CRITICAL(&g_ota_mux);
  draw_ota_screen(&snap);
}

bool ota_manager_check_remote(void)
{
  BaseType_t ok;
  OtaStatus snap;

  if (ota_manager_is_active() || g_check_task != NULL)
    return false;

  if (!wifi_driver_is_sta_connected())
  {
    portENTER_CRITICAL(&g_ota_mux);
    g_ota.check_state = OTA_CHECK_ERR;
    snprintf(g_ota.check_msg, sizeof(g_ota.check_msg), "请先连接外网 Wi-Fi");
    portEXIT_CRITICAL(&g_ota_mux);
    return false;
  }

  enter_ota_memory_mode();

  portENTER_CRITICAL(&g_ota_mux);
  g_ota.check_state = OTA_CHECK_BUSY;
  g_ota.percent = 0;
  snprintf(g_ota.check_msg, sizeof(g_ota.check_msg), "连接 GitHub...");
  snap = g_ota;
  portEXIT_CRITICAL(&g_ota_mux);

  draw_ota_screen(&snap);

  ok = xTaskCreatePinnedToCore(
    remote_check_task,
    "ota_check",
    OTA_TASK_STACK,
    NULL,
    1,
    &g_check_task,
    0
  );
  if (ok != pdPASS)
  {
    portENTER_CRITICAL(&g_ota_mux);
    g_ota.check_state = OTA_CHECK_ERR;
    snprintf(g_ota.check_msg, sizeof(g_ota.check_msg), "创建检查任务失败");
    portEXIT_CRITICAL(&g_ota_mux);
    exit_ota_memory_mode();
    return false;
  }
  return true;
}

bool ota_manager_start_remote(bool allow_same_version)
{
  BaseType_t ok;
  OtaStatus snap;

  if (ota_manager_is_active() || g_remote_task != NULL)
    return false;
  if (!wifi_driver_is_sta_connected())
    return false;

  portENTER_CRITICAL(&g_ota_mux);
  if (g_ota.check_state != OTA_CHECK_OK || g_ota.remote_url[0] == '\0')
  {
    portEXIT_CRITICAL(&g_ota_mux);
    return false;
  }
  if (!allow_same_version && !g_ota.has_update)
  {
    portEXIT_CRITICAL(&g_ota_mux);
    return false;
  }
  portEXIT_CRITICAL(&g_ota_mux);

  enter_ota_memory_mode();

  portENTER_CRITICAL(&g_ota_mux);
  g_ota.state = OTA_RUNNING;
  g_ota.percent = 0;
  g_ota.written_bytes = 0;
  g_ota.total_bytes = 0;
  g_reboot_at_ms = 0;
  g_recover_at_ms = 0;
  snprintf(g_ota.message, sizeof(g_ota.message), "连接更新服务器...");
  snap = g_ota;
  g_screen_dirty = false;
  portEXIT_CRITICAL(&g_ota_mux);

  g_last_drawn_pct = -1;
  draw_ota_screen(&snap);

  ok = xTaskCreatePinnedToCore(
    remote_ota_task,
    "ota_remote",
    OTA_TASK_STACK,
    NULL,
    1,
    &g_remote_task,
    0
  );
  if (ok != pdPASS)
  {
    ota_manager_abort("升级任务启动失败");
    return false;
  }
  return true;
}

void ota_manager_poll(uint32_t now_ms)
{
  OtaStatus snap;
  bool dirty = false;
  bool restore_now = false;
  uint32_t reboot_at = 0;
  uint32_t recover_at = 0;

  portENTER_CRITICAL(&g_ota_mux);
  snap = g_ota;
  dirty = g_screen_dirty;
  g_screen_dirty = false;
  restore_now = g_restore_canvas_pending;
  g_restore_canvas_pending = false;
  reboot_at = g_reboot_at_ms;
  recover_at = g_recover_at_ms;
  portEXIT_CRITICAL(&g_ota_mux);

  if (restore_now && snap.state == OTA_IDLE)
  {
    exit_ota_memory_mode();
    return;
  }

  if (dirty && snap.state != OTA_IDLE)
    draw_ota_screen(&snap);

  if (snap.state == OTA_SUCCESS && reboot_at != 0 && (int32_t)(now_ms - reboot_at) >= 0)
  {
    g_reboot_at_ms = 0;
    ESP.restart();
    return;
  }

  if (snap.state == OTA_FAILED && recover_at != 0 && (int32_t)(now_ms - recover_at) >= 0)
  {
    portENTER_CRITICAL(&g_ota_mux);
    g_recover_at_ms = 0;
    g_ota.state = OTA_IDLE;
    g_ota.percent = 0;
    g_ota.written_bytes = 0;
    g_ota.total_bytes = 0;
    snprintf(g_ota.message, sizeof(g_ota.message), "ready");
    portEXIT_CRITICAL(&g_ota_mux);
    exit_ota_memory_mode();
  }
}

void ota_manager_get_status_copy(OtaStatus *out)
{
  if (out == NULL)
    return;

  portENTER_CRITICAL(&g_ota_mux);
  *out = g_ota;
  portEXIT_CRITICAL(&g_ota_mux);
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

const char *ota_manager_check_name(OtaCheckState state)
{
  if (state == OTA_CHECK_BUSY)
    return "BUSY";
  if (state == OTA_CHECK_OK)
    return "OK";
  if (state == OTA_CHECK_ERR)
    return "ERR";
  return "IDLE";
}
