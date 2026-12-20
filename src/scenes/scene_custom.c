#include "scenes/scene_custom.h"

#include <esp_heap_caps.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "board_config.h"
#include "core/app_state.h"
#include "core/fs_storage.h"
#include "core/storage.h"
#include "drivers/display_driver.h"

#define SAFE_L      PRISM_SAFE_MARGIN_PX
#define SAFE_T      PRISM_SAFE_MARGIN_PX
#define SAFE_SIZE   (SCREEN_WIDTH - PRISM_SAFE_MARGIN_PX * 2)

typedef struct
{
  char magic[4];
  uint16_t width;
  uint16_t height;
  uint16_t frame_count;
  uint16_t fps;
  uint32_t reserved;
} CtanHeader;

static uint8_t *g_ctan_buf = NULL;
static size_t g_ctan_size = 0;
static CtanHeader g_hdr;
static bool g_loaded = false;
static char g_loaded_name[CTAN_NAME_MAX_LEN];
static uint16_t g_frame_idx = 0;
static float g_frame_accum = 0.0f;
static float g_idle_t = 0.0f;

static void unload_ctan(void)
{
  if (g_ctan_buf != NULL)
  {
    heap_caps_free(g_ctan_buf);
    g_ctan_buf = NULL;
  }
  g_ctan_size = 0;
  g_loaded = false;
  g_loaded_name[0] = '\0';
  g_frame_idx = 0;
  g_frame_accum = 0.0f;
  memset(&g_hdr, 0, sizeof(g_hdr));
}

static bool load_ctan_file(const char *name)
{
  size_t file_sz;
  uint8_t *buf;
  size_t got = 0;
  CtanHeader hdr;
  size_t need_bytes;

  unload_ctan();
  if (name == NULL || name[0] == '\0' || !fs_storage_is_ready())
    return false;

  file_sz = fs_storage_get_ctan_size(name);
  if (file_sz <= sizeof(CtanHeader) || file_sz > CTAN_MAX_BYTES)
    return false;

  buf = (uint8_t *)heap_caps_malloc(file_sz, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (buf == NULL)
    return false;

  if (!fs_storage_read_ctan(name, buf, file_sz, &got) || got < sizeof(CtanHeader))
  {
    heap_caps_free(buf);
    return false;
  }

  memcpy(&hdr, buf, sizeof(CtanHeader));
  if (memcmp(hdr.magic, "CTAN", 4) != 0 ||
      hdr.width == 0 || hdr.width > 240 ||
      hdr.height == 0 || hdr.height > 240 ||
      hdr.frame_count == 0)
  {
    heap_caps_free(buf);
    return false;
  }

  if (hdr.fps == 0 || hdr.fps > 60)
    hdr.fps = 15;

  need_bytes = sizeof(CtanHeader) + (size_t)hdr.width * (size_t)hdr.height * 2U * (size_t)hdr.frame_count;
  if (got < need_bytes)
  {
    heap_caps_free(buf);
    return false;
  }

  g_ctan_buf = buf;
  g_ctan_size = got;
  g_hdr = hdr;
  g_loaded = true;
  snprintf(g_loaded_name, sizeof(g_loaded_name), "%s", name);
  g_frame_idx = 0;
  g_frame_accum = 0.0f;
  return true;
}

static void auto_pick_and_load(void)
{
  AppState *state = app_state_get();
  FsFileEntry list[CTAN_MAX_FILES];
  int count;

  if (state->custom_name[0] != '\0' && load_ctan_file(state->custom_name))
    return;

  count = fs_storage_list_ctan(list, CTAN_MAX_FILES);
  if (count > 0 && load_ctan_file(list[0].name))
  {
    snprintf(state->custom_name, sizeof(state->custom_name), "%s", list[0].name);
    storage_save_state(state);
  }
}

void scene_custom_enter(void)
{
  g_idle_t = 0.0f;
  if (!g_loaded)
    auto_pick_and_load();
}

void scene_custom_reload(void)
{
  unload_ctan();
  auto_pick_and_load();
}

void scene_custom_release_buffer(void)
{
  unload_ctan();
}

bool scene_custom_select_file(const char *name)
{
  AppState *state = app_state_get();

  if (!load_ctan_file(name))
    return false;

  snprintf(state->custom_name, sizeof(state->custom_name), "%s", name);
  storage_save_state(state);
  return true;
}

const char *scene_custom_current_file(void)
{
  return g_loaded ? g_loaded_name : "";
}

void scene_custom_update(float dt)
{
  g_idle_t += dt;
  if (g_idle_t > 628.3185f)
    g_idle_t -= 628.3185f;

  if (!g_loaded || g_hdr.frame_count <= 1)
    return;

  g_frame_accum += dt * (float)g_hdr.fps;
  if (g_frame_accum >= 1.0f)
  {
    uint32_t step = (uint32_t)g_frame_accum;
    g_frame_accum -= (float)step;
    g_frame_idx = (uint16_t)((g_frame_idx + step) % g_hdr.frame_count);
  }
}

void scene_custom_feed(uint8_t amount)
{
  FsFileEntry list[CTAN_MAX_FILES];
  int count = fs_storage_list_ctan(list, CTAN_MAX_FILES);
  int cur = -1;
  int i;
  int next_idx;

  if (count <= 0)
    return;

  for (i = 0; i < count; i++)
  {
    if (strcmp(list[i].name, g_loaded_name) == 0)
    {
      cur = i;
      break;
    }
  }

  next_idx = (cur < 0) ? 0 : ((cur + (int)amount) % count);
  scene_custom_select_file(list[next_idx].name);
}

static void render_empty_placeholder(void)
{
  uint32_t tot_kb = 0;
  uint32_t used_kb = 0;
  uint32_t free_kb = 0;
  char cap_buf[32];
  int bob = (int)(sinf(g_idle_t * 2.4f) * 4.0f);
  uint16_t cyan = display_rgb565(56, 189, 248);
  uint16_t dim = display_rgb565(28, 52, 76);
  uint16_t white = display_rgb565(240, 246, 255);
  uint16_t muted = display_rgb565(136, 158, 184);
  int cx = SCREEN_WIDTH / 2;
  int cy = 84 + bob;

  display_clear(COLOR_BLACK);
  display_draw_round_rect(SAFE_L + 4, SAFE_T + 4, SAFE_SIZE - 8, SAFE_SIZE - 8, 12, dim);

  display_draw_round_rect(cx - 24, cy - 22, 48, 44, 10, cyan);
  display_fill_triangle(cx - 8, cy - 10, cx - 8, cy + 10, cx + 12, cy, cyan);

  display_draw_utf8_text(72, 126, "画廊", white, SAFE_L, 120, SAFE_SIZE, 22);
  display_draw_utf8_text(44, 150, "网页上传 图片/GIF/MP4", cyan, SAFE_L, 146, SAFE_SIZE, 22);

  fs_storage_get_stats(&tot_kb, &used_kb, &free_kb);
  if (fs_storage_is_ready())
    snprintf(cap_buf, sizeof(cap_buf), "FFat %.1fMB 可用", (float)free_kb / 1024.0f);
  else
    snprintf(cap_buf, sizeof(cap_buf), "FFat 未挂载");
  display_draw_utf8_text(54, 178, cap_buf, muted, SAFE_L, 174, SAFE_SIZE, 22);
}

void scene_custom_render(void)
{
  uint16_t *fb;
  const uint16_t *src;
  int w;
  int h;
  int scale;
  int dst_w;
  int dst_h;
  int ox;
  int oy;
  int y;
  int x;

  if (!g_loaded || g_ctan_buf == NULL)
  {
    render_empty_placeholder();
    return;
  }

  display_clear(COLOR_BLACK);
  fb = display_get_framebuffer();
  w = (int)g_hdr.width;
  h = (int)g_hdr.height;
  src = (const uint16_t *)(g_ctan_buf + sizeof(CtanHeader) +
                           (size_t)g_frame_idx * (size_t)w * (size_t)h * 2U);

  scale = (w * 2 <= SAFE_SIZE && h * 2 <= SAFE_SIZE) ? 2 : 1;
  dst_w = w * scale;
  dst_h = h * scale;
  ox = SAFE_L + (SAFE_SIZE - dst_w) / 2;
  oy = SAFE_T + (SAFE_SIZE - dst_h) / 2;

  if (scale == 2)
  {
    for (y = 0; y < h; y++)
    {
      int dy = oy + y * 2;
      const uint16_t *srow = src + y * w;
      uint16_t *drow0;
      uint16_t *drow1;

      if (dy < SAFE_T || (dy + 1) >= (SAFE_T + SAFE_SIZE))
        continue;

      drow0 = fb + dy * SCREEN_WIDTH + ox;
      drow1 = drow0 + SCREEN_WIDTH;
      for (x = 0; x < w; x++)
      {
        int dx = ox + x * 2;
        uint16_t px;
        if (dx < SAFE_L || (dx + 1) >= (SAFE_L + SAFE_SIZE))
          continue;
        px = srow[x];
        drow0[x * 2] = px;
        drow0[x * 2 + 1] = px;
        drow1[x * 2] = px;
        drow1[x * 2 + 1] = px;
      }
    }
    return;
  }

  for (y = 0; y < h; y++)
  {
    int dy = oy + y;
    const uint16_t *srow = src + y * w;
    uint16_t *drow;

    if (dy < SAFE_T || dy >= (SAFE_T + SAFE_SIZE))
      continue;

    drow = fb + dy * SCREEN_WIDTH;
    for (x = 0; x < w; x++)
    {
      int dx = ox + x;
      if (dx < SAFE_L || dx >= (SAFE_L + SAFE_SIZE))
        continue;
      drow[dx] = srow[x];
    }
  }
}
