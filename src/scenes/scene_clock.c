#include "scenes/scene_clock.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include "board_config.h"
#include "core/app_state.h"
#include "core/storage.h"
#include "drivers/display_driver.h"
#include "net/time_weather.h"
#include "net/wifi_driver.h"

#define SAFE_L          PRISM_SAFE_MARGIN_PX
#define SAFE_T          PRISM_SAFE_MARGIN_PX
#define SAFE_R          (SCREEN_WIDTH - PRISM_SAFE_MARGIN_PX - 1)
#define SAFE_B          (SCREEN_HEIGHT - PRISM_SAFE_MARGIN_PX - 1)

#define MARQUEE_X       18
#define MARQUEE_Y       45
#define MARQUEE_W       136
#define MARQUEE_H       20
#define MARQUEE_SPEED   24.0f

typedef enum
{
  PET_EVENT_NONE = 0,
  PET_EVENT_STACK_RIDE,
  PET_EVENT_GROUP_JUMP,
  PET_EVENT_LOVE_BURST,
  PET_EVENT_WAVE_HOP,
  PET_EVENT_SPLASH_NOTE
} PetEventKind;

typedef struct
{
  uint16_t hour_col;
  uint16_t min_col;
  uint16_t sec_col;
  uint16_t accent_col;
  uint16_t dim_col;
  uint16_t pill_bg;
  bool rainbow;
} ClockPalette;

static float g_anim_t = 0.0f;
static float g_scroll_x = 0.0f;
static char g_marquee_buf[128];
static int g_marquee_w = 0;

static uint32_t g_rng_state = 0x5A3C19E7UL;
static PetEventKind g_pet_event = PET_EVENT_NONE;
static float g_pet_event_t = 0.0f;
static float g_pet_event_dur = 2.0f;
static float g_pet_cooldown = 4.5f;

static uint32_t next_rand(void)
{
  g_rng_state = g_rng_state * 1664525UL + 1013904223UL;
  return g_rng_state;
}

static uint16_t rgb(uint8_t r, uint8_t g, uint8_t b)
{
  return display_rgb565(r, g, b);
}

static uint16_t scale_col(uint16_t c, uint8_t pct)
{
  uint32_t r = ((c >> 11) & 0x1FU) * pct / 100U;
  uint32_t g = ((c >> 5) & 0x3FU) * pct / 100U;
  uint32_t b = (c & 0x1FU) * pct / 100U;
  return (uint16_t)((r << 11) | (g << 5) | b);
}

static uint16_t hsv_rgb565(float deg, uint8_t sat_pct, uint8_t val_pct)
{
  float h = fmodf(deg, 360.0f);
  float s = (float)sat_pct / 100.0f;
  float v = (float)val_pct / 100.0f;
  float c;
  float x;
  float m;
  float r = 0.0f;
  float g = 0.0f;
  float b = 0.0f;

  if (h < 0.0f)
    h += 360.0f;

  c = v * s;
  x = c * (1.0f - fabsf(fmodf(h / 60.0f, 2.0f) - 1.0f));
  m = v - c;

  if (h < 60.0f)
  {
    r = c;
    g = x;
  }
  else if (h < 120.0f)
  {
    r = x;
    g = c;
  }
  else if (h < 180.0f)
  {
    g = c;
    b = x;
  }
  else if (h < 240.0f)
  {
    g = x;
    b = c;
  }
  else if (h < 300.0f)
  {
    r = x;
    b = c;
  }
  else
  {
    r = c;
    b = x;
  }

  return rgb((uint8_t)((r + m) * 255.0f),
             (uint8_t)((g + m) * 255.0f),
             (uint8_t)((b + m) * 255.0f));
}

static ClockPalette get_palette(uint8_t theme)
{
  ClockPalette p;
  p.rainbow = false;

  if (theme == 1)
  {
    p.hour_col = rgb(255, 245, 236);
    p.min_col = rgb(255, 146, 98);
    p.sec_col = rgb(255, 198, 128);
    p.accent_col = rgb(255, 134, 108);
    p.dim_col = rgb(64, 40, 34);
    p.pill_bg = rgb(26, 18, 18);
    return p;
  }

  if (theme == 2)
  {
    p.hour_col = rgb(240, 248, 255);
    p.min_col = rgb(44, 224, 244);
    p.sec_col = rgb(232, 122, 248);
    p.accent_col = rgb(186, 104, 255);
    p.dim_col = rgb(44, 28, 66);
    p.pill_bg = rgb(20, 14, 30);
    return p;
  }

  if (theme == 3)
  {
    p.hour_col = rgb(240, 255, 248);
    p.min_col = rgb(52, 218, 158);
    p.sec_col = rgb(120, 244, 216);
    p.accent_col = rgb(45, 212, 168);
    p.dim_col = rgb(22, 54, 46);
    p.pill_bg = rgb(12, 24, 22);
    return p;
  }

  if (theme == 4)
  {
    p.hour_col = rgb(255, 242, 247);
    p.min_col = rgb(255, 133, 179);
    p.sec_col = rgb(255, 186, 214);
    p.accent_col = rgb(255, 148, 192);
    p.dim_col = rgb(72, 34, 52);
    p.pill_bg = rgb(30, 16, 24);
    return p;
  }

  if (theme == 5)
  {
    float base_h = g_anim_t * 28.0f;
    p.rainbow = true;
    p.hour_col = hsv_rgb565(base_h, 74, 100);
    p.min_col = hsv_rgb565(base_h + 75.0f, 74, 100);
    p.sec_col = hsv_rgb565(base_h + 160.0f, 74, 100);
    p.accent_col = hsv_rgb565(base_h + 210.0f, 72, 100);
    p.dim_col = rgb(38, 42, 58);
    p.pill_bg = rgb(16, 18, 28);
    return p;
  }

  p.hour_col = rgb(242, 248, 255);
  p.min_col = rgb(56, 194, 250);
  p.sec_col = rgb(72, 224, 200);
  p.accent_col = rgb(56, 189, 248);
  p.dim_col = rgb(26, 46, 68);
  p.pill_bg = rgb(14, 22, 34);
  return p;
}

static const char *weekday_cn(uint8_t wday)
{
  static const char *k_days[7] =
  {
    "周日", "周一", "周二", "周三", "周四", "周五", "周六"
  };
  return k_days[wday % 7U];
}

static const char *day_phase_cn(DayPhase phase)
{
  if (phase == DAY_PHASE_MIDNIGHT)
    return "午夜";
  if (phase == DAY_PHASE_DAWN)
    return "黎明";
  if (phase == DAY_PHASE_DAY)
    return "白天";
  if (phase == DAY_PHASE_DUSK)
    return "黄昏";
  return "夜间";
}

static const char *weather_cn(WeatherKind kind)
{
  if (kind == WEATHER_CLEAR)
    return "晴";
  if (kind == WEATHER_PARTLY_CLOUDY)
    return "多云";
  if (kind == WEATHER_OVERCAST)
    return "阴";
  if (kind == WEATHER_FOG)
    return "雾";
  if (kind == WEATHER_DRIZZLE)
    return "小雨";
  if (kind == WEATHER_RAIN)
    return "雨";
  if (kind == WEATHER_SNOW)
    return "雪";
  return "雷雨";
}

static void draw_seg_digit(int x, int y, int w, int h, int t, uint8_t digit, uint16_t col)
{
  static const uint8_t k_mask[10] =
  {
    0x3FU, 0x06U, 0x5BU, 0x4FU, 0x66U,
    0x6DU, 0x7DU, 0x07U, 0x7FU, 0x6FU
  };
  uint8_t m = k_mask[digit % 10U];
  int r = t / 2;
  int mid_y = y + (h - t) / 2;
  int vh = (h - t * 3) / 2;
  int hw = w - t * 2;
  int g = 1;

  if (hw < 4)
    hw = 4;
  if (vh < 4)
    vh = 4;

  if (m & 0x01U)
    display_fill_round_rect(x + t, y, hw, t, r, col);
  if (m & 0x02U)
    display_fill_round_rect(x + w - t, y + t + g, t, vh, r, col);
  if (m & 0x04U)
    display_fill_round_rect(x + w - t, mid_y + t + g, t, vh, r, col);
  if (m & 0x08U)
    display_fill_round_rect(x + t, y + h - t, hw, t, r, col);
  if (m & 0x10U)
    display_fill_round_rect(x, mid_y + t + g, t, vh, r, col);
  if (m & 0x20U)
    display_fill_round_rect(x, y + t + g, t, vh, r, col);
  if (m & 0x40U)
    display_fill_round_rect(x + t, mid_y, hw, t, r, col);
}

static void draw_corner_hud(uint16_t col)
{
  int len = 7;

  display_draw_line(SAFE_L + 1, SAFE_T + 1, SAFE_L + len, SAFE_T + 1, col);
  display_draw_line(SAFE_L + 1, SAFE_T + 1, SAFE_L + 1, SAFE_T + len, col);

  display_draw_line(SAFE_R - len, SAFE_T + 1, SAFE_R - 1, SAFE_T + 1, col);
  display_draw_line(SAFE_R - 1, SAFE_T + 1, SAFE_R - 1, SAFE_T + len, col);

  display_draw_line(SAFE_L + 1, SAFE_B - 1, SAFE_L + len, SAFE_B - 1, col);
  display_draw_line(SAFE_L + 1, SAFE_B - len, SAFE_L + 1, SAFE_B - 1, col);

  display_draw_line(SAFE_R - len, SAFE_B - 1, SAFE_R - 1, SAFE_B - 1, col);
  display_draw_line(SAFE_R - 1, SAFE_B - len, SAFE_R - 1, SAFE_B - 1, col);
}

static void draw_ambient_stars(uint16_t col)
{
  static const int16_t k_pts[6][2] =
  {
    {22, 68}, {158, 22}, {220, 74}, {162, 152}, {220, 156}, {155, 214}
  };
  int i;

  for (i = 0; i < 6; i++)
  {
    float pulse = 0.5f + 0.5f * sinf(g_anim_t * 1.9f + (float)i * 1.1f);
    uint8_t pct = (uint8_t)(25.0f + pulse * 65.0f);
    display_draw_pixel(k_pts[i][0], k_pts[i][1], scale_col(col, pct));
  }
}

static void draw_pin_icon(int x, int y, uint16_t col)
{
  display_fill_circle(x + 4, y + 4, 3, col);
  display_fill_triangle(x + 1, y + 5, x + 7, y + 5, x + 4, y + 10, col);
  display_fill_circle(x + 4, y + 4, 1, COLOR_BLACK);
}

static void draw_sun(int cx, int cy, int r, uint16_t core, uint16_t ray_col, bool rotate)
{
  int i;
  float base = rotate ? (g_anim_t * 0.45f) : 0.0f;

  for (i = 0; i < 8; i++)
  {
    float a = base + (float)i * 0.785398f;
    float ca = cosf(a);
    float sa = sinf(a);
    int x0 = cx + (int)(ca * (float)(r + 3));
    int y0 = cy + (int)(sa * (float)(r + 3));
    int x1 = cx + (int)(ca * (float)(r + 7));
    int y1 = cy + (int)(sa * (float)(r + 7));
    display_draw_line(x0, y0, x1, y1, ray_col);
  }
  display_fill_circle(cx, cy, r, core);
  display_fill_circle(cx - r / 3, cy - r / 3, r / 3, rgb(255, 250, 220));
}

static void draw_dusk_sun(int cx, int cy, bool is_dawn)
{
  uint16_t sun_col = is_dawn ? rgb(255, 178, 128) : rgb(255, 118, 76);
  uint16_t glow_col = is_dawn ? rgb(255, 130, 165) : rgb(186, 86, 162);
  uint16_t band_col = is_dawn ? rgb(110, 170, 235) : rgb(118, 66, 152);

  display_fill_circle(cx, cy - 1, 13, sun_col);
  display_fill_rect(cx - 18, cy + 5, 36, 14, COLOR_BLACK);
  display_fill_round_rect(cx - 17, cy + 5, 34, 3, 1, glow_col);
  display_fill_round_rect(cx - 13, cy + 10, 26, 2, 1, band_col);
  display_fill_round_rect(cx - 8, cy + 14, 16, 2, 1, scale_col(glow_col, 70));
}

static void draw_moon(int cx, int cy, int r, bool midnight)
{
  uint16_t moon_col = midnight ? rgb(210, 228, 255) : rgb(255, 232, 156);
  uint16_t star_col = midnight ? rgb(130, 210, 255) : rgb(255, 240, 180);
  float tw = 0.5f + 0.5f * sinf(g_anim_t * 2.8f);
  uint16_t sc1 = scale_col(star_col, (uint8_t)(45.0f + tw * 55.0f));
  uint16_t sc2 = scale_col(star_col, (uint8_t)(100.0f - tw * 50.0f));

  display_fill_circle(cx, cy, r, moon_col);
  display_fill_circle(cx + r / 2, cy - r / 3, r - 1, COLOR_BLACK);

  display_draw_line(cx + 9, cy - 10, cx + 13, cy - 10, sc1);
  display_draw_line(cx + 11, cy - 12, cx + 11, cy - 8, sc1);

  display_draw_line(cx + 12, cy + 4, cx + 14, cy + 4, sc2);
  display_draw_line(cx + 13, cy + 3, cx + 13, cy + 5, sc2);
}

static void draw_cloud(int cx, int cy, uint16_t body, uint16_t hi)
{
  display_fill_circle(cx - 9, cy + 2, 7, body);
  display_fill_circle(cx, cy - 3, 9, body);
  display_fill_circle(cx + 10, cy + 2, 7, body);
  display_fill_round_rect(cx - 14, cy + 1, 29, 9, 4, body);
  display_fill_circle(cx - 2, cy - 5, 5, hi);
}

static void draw_weather_icon(int cx, int cy, WeatherKind kind, DayPhase phase)
{
  int drift = (int)(sinf(g_anim_t * 1.4f) * 2.0f);
  bool is_night = (phase == DAY_PHASE_NIGHT || phase == DAY_PHASE_MIDNIGHT);

  if (kind == WEATHER_CLEAR)
  {
    if (phase == DAY_PHASE_DUSK)
      draw_dusk_sun(cx, cy + 2, false);
    else if (phase == DAY_PHASE_DAWN)
      draw_dusk_sun(cx, cy + 2, true);
    else if (is_night)
      draw_moon(cx - 2, cy, 12, (phase == DAY_PHASE_MIDNIGHT));
    else
      draw_sun(cx, cy, 11, rgb(255, 206, 72), rgb(255, 168, 52), true);
    return;
  }

  if (kind == WEATHER_PARTLY_CLOUDY)
  {
    if (is_night)
      draw_moon(cx + 7, cy - 7, 8, (phase == DAY_PHASE_MIDNIGHT));
    else if (phase == DAY_PHASE_DUSK || phase == DAY_PHASE_DAWN)
      draw_sun(cx + 7, cy - 6, 7, rgb(255, 140, 88), rgb(220, 96, 130), false);
    else
      draw_sun(cx + 7, cy - 7, 7, rgb(255, 206, 72), rgb(255, 170, 60), true);
    draw_cloud(cx - 2 + drift, cy + 5, rgb(172, 198, 224), rgb(225, 240, 255));
    return;
  }

  if (kind == WEATHER_OVERCAST)
  {
    draw_cloud(cx + 5 - drift, cy - 3, rgb(104, 126, 152), rgb(138, 162, 188));
    draw_cloud(cx - 3 + drift, cy + 5, rgb(156, 182, 208), rgb(206, 224, 242));
    return;
  }

  if (kind == WEATHER_FOG)
  {
    int d1 = (int)(sinf(g_anim_t * 1.1f) * 3.0f);
    int d2 = (int)(sinf(g_anim_t * 1.1f + 2.0f) * 3.0f);
    int d3 = (int)(sinf(g_anim_t * 1.1f + 4.0f) * 3.0f);

    if (is_night)
      draw_moon(cx - 3, cy - 9, 7, (phase == DAY_PHASE_MIDNIGHT));
    else
      display_fill_circle(cx, cy - 9, 7, rgb(210, 218, 232));

    display_fill_round_rect(cx - 17 + d1, cy - 1, 34, 4, 2, rgb(146, 176, 204));
    display_fill_round_rect(cx - 14 + d2, cy + 6, 28, 4, 2, rgb(116, 148, 178));
    display_fill_round_rect(cx - 16 + d3, cy + 13, 30, 3, 1, rgb(84, 114, 144));
    return;
  }

  if (kind == WEATHER_DRIZZLE || kind == WEATHER_RAIN)
  {
    int count = (kind == WEATHER_RAIN) ? 4 : 3;
    int i;
    draw_cloud(cx, cy - 4, rgb(134, 164, 196), rgb(186, 212, 236));
    for (i = 0; i < count; i++)
    {
      float prog = fmodf(g_anim_t * 2.2f + (float)i * 0.31f, 1.0f);
      int rx = cx - 10 + i * 7 - (int)(prog * 3.0f);
      int ry = cy + 8 + (int)(prog * 11.0f);
      display_draw_line(rx, ry, rx - 2, ry + 4, rgb(66, 198, 255));
    }
    return;
  }

  if (kind == WEATHER_SNOW)
  {
    int i;
    draw_cloud(cx, cy - 4, rgb(172, 202, 228), rgb(232, 246, 255));
    for (i = 0; i < 4; i++)
    {
      float prog = fmodf(g_anim_t * 0.9f + (float)i * 0.27f, 1.0f);
      int sx = cx - 11 + i * 7 + (int)(sinf(g_anim_t * 2.5f + (float)i) * 2.0f);
      int sy = cy + 8 + (int)(prog * 12.0f);
      display_fill_circle(sx, sy, 1, rgb(230, 248, 255));
    }
    return;
  }

  draw_cloud(cx, cy - 5, rgb(92, 112, 144), rgb(138, 160, 194));
  if (fmodf(g_anim_t, 2.2f) < 0.45f)
  {
    uint16_t bolt = rgb(255, 224, 84);
    display_draw_line(cx + 1, cy + 5, cx - 4, cy + 12, bolt);
    display_draw_line(cx - 4, cy + 12, cx + 1, cy + 12, bolt);
    display_draw_line(cx + 1, cy + 12, cx - 3, cy + 20, bolt);
  }
  else
  {
    display_draw_line(cx - 7, cy + 9, cx - 9, cy + 14, rgb(74, 188, 255));
    display_draw_line(cx + 6, cy + 10, cx + 4, cy + 15, rgb(74, 188, 255));
  }
}

static void draw_thermometer_icon(int x, int y, uint16_t mercury_col)
{
  display_fill_round_rect(x + 3, y, 5, 11, 2, rgb(206, 222, 238));
  display_fill_circle(x + 5, y + 12, 4, rgb(206, 222, 238));
  display_fill_rect(x + 4, y + 3, 3, 8, mercury_col);
  display_fill_circle(x + 5, y + 12, 3, mercury_col);
  display_draw_pixel(x + 4, y + 11, rgb(255, 240, 240));
}

static void draw_droplet_icon(int x, int y)
{
  uint16_t drop = rgb(58, 196, 255);
  display_fill_triangle(x + 5, y + 1, x + 1, y + 9, x + 9, y + 9, drop);
  display_fill_circle(x + 5, y + 10, 4, drop);
  display_draw_pixel(x + 3, y + 9, rgb(225, 250, 255));
  display_draw_pixel(x + 4, y + 10, rgb(225, 250, 255));
}

static void draw_capsule_bar(int x, int y, int w, int h, float ratio, uint16_t fill_col)
{
  int r = h / 2;
  int fill_w;

  if (ratio < 0.0f)
    ratio = 0.0f;
  if (ratio > 1.0f)
    ratio = 1.0f;

  display_fill_round_rect(x, y, w, h, r, rgb(24, 34, 48));
  display_draw_round_rect(x, y, w, h, r, rgb(52, 70, 94));

  fill_w = (int)(ratio * (float)(w - 4));
  if (fill_w < 6 && ratio > 0.02f)
    fill_w = 6;
  if (fill_w > 0)
  {
    display_fill_round_rect(x + 2, y + 2, fill_w, h - 4, (h - 4) / 2, fill_col);
    if (fill_w > 8)
      display_draw_line(x + 5, y + 3, x + fill_w - 2, y + 3, rgb(235, 250, 255));
  }
}

static void draw_block(int bx, int by, int gx, int gy, int gw, int gh, int sc, uint16_t col)
{
  display_fill_rect(bx + gx * sc, by + gy * sc, gw * sc, gh * sc, col);
}

static void draw_mascot_claude(int x, int y, int sc, bool eyes_closed, int step_frame, bool squish)
{
  uint16_t body = rgb(217, 119, 87);
  uint16_t eye = rgb(16, 16, 22);
  int by = squish ? 1 : 0;
  int bh = squish ? 6 : 7;
  int la = (step_frame == 1) ? 1 : 0;
  int lb = (step_frame == 2) ? 1 : 0;

  draw_block(x, y, 0, by + bh - 3, 2, 2, sc, body);
  draw_block(x, y, 2, by + 2, 10, bh, sc, body);

  if (eyes_closed)
  {
    draw_block(x, y, 4, by + 5, 2, 1, sc, eye);
    draw_block(x, y, 9, by + 5, 2, 1, sc, eye);
  }
  else
  {
    draw_block(x, y, 4, by + 4, 1, 2, sc, eye);
    draw_block(x, y, 9, by + 4, 1, 2, sc, eye);
  }

  draw_block(x, y, 3, 9 - la, 1, 2, sc, body);
  draw_block(x, y, 5, 9 - lb, 1, 2, sc, body);
  draw_block(x, y, 8, 9 - la, 1, 2, sc, body);
  draw_block(x, y, 10, 9 - lb, 1, 2, sc, body);
}

static void draw_mascot_gemini(int x, int y, int sc, bool eyes_closed, int step_frame, bool squish)
{
  uint16_t body = rgb(155, 134, 232);
  uint16_t ear_hi = rgb(176, 158, 246);
  uint16_t eye = rgb(16, 16, 22);
  int by = squish ? 1 : 0;
  int bh = squish ? 6 : 7;
  int la = (step_frame == 1) ? 1 : 0;
  int lb = (step_frame == 2) ? 1 : 0;

  draw_block(x, y, 2, by, 1, 2, sc, ear_hi);
  draw_block(x, y, 3, by + 1, 1, 1, sc, body);
  draw_block(x, y, 11, by, 1, 2, sc, ear_hi);
  draw_block(x, y, 10, by + 1, 1, 1, sc, body);

  draw_block(x, y, 2, by + 2, 10, bh, sc, body);

  if (eyes_closed)
  {
    draw_block(x, y, 4, by + 5, 2, 1, sc, eye);
    draw_block(x, y, 9, by + 5, 2, 1, sc, eye);
  }
  else
  {
    draw_block(x, y, 4, by + 4, 1, 2, sc, eye);
    draw_block(x, y, 9, by + 4, 1, 2, sc, eye);
  }

  draw_block(x, y, 3, 9 - la, 1, 2, sc, body);
  draw_block(x, y, 5, 9 - lb, 1, 2, sc, body);
  draw_block(x, y, 8, 9 - la, 1, 2, sc, body);
  draw_block(x, y, 10, 9 - lb, 1, 2, sc, body);
}

static void draw_mascot_deepseek(int x, int y, int sc, bool eyes_closed, int step_frame, bool squish)
{
  uint16_t body = rgb(74, 124, 255);
  uint16_t belly = rgb(212, 232, 255);
  uint16_t belly_lo = rgb(156, 202, 255);
  uint16_t eye = rgb(18, 18, 28);
  int by = squish ? 1 : 0;
  int tail_dy = (step_frame == 1) ? -1 : 0;

  draw_block(x, y, 2, by + 2, 7, 1, sc, body);
  draw_block(x, y, 1, by + 3, 9, 6, sc, body);
  draw_block(x, y, 0, by + 7, 2, 1, sc, body);

  draw_block(x, y, 10, by + 6, 2, 2, sc, body);
  draw_block(x, y, 11, by + 4 + tail_dy, 2, 2, sc, body);
  draw_block(x, y, 10, by + 3 + tail_dy, 1, 1, sc, body);
  draw_block(x, y, 13, by + 3 + tail_dy, 1, 1, sc, body);

  draw_block(x, y, 2, by + 7, 6, 2, sc, belly);
  draw_block(x, y, 3, by + 9, 4, 1, sc, belly_lo);

  if (eyes_closed)
  {
    draw_block(x, y, 3, by + 5, 2, 1, sc, eye);
    draw_block(x, y, 7, by + 5, 2, 1, sc, eye);
  }
  else
  {
    draw_block(x, y, 3, by + 4, 1, 2, sc, eye);
    draw_block(x, y, 7, by + 4, 1, 2, sc, eye);
  }
}

static void draw_mascot_gpt(int x, int y, int sc, bool eyes_closed, int step_frame, bool squish)
{
  uint16_t body = rgb(230, 236, 248);
  uint16_t trim = rgb(174, 180, 212);
  uint16_t eye = rgb(28, 22, 46);
  int by = squish ? 1 : 0;
  int la = (step_frame == 1) ? 1 : 0;
  int lb = (step_frame == 2) ? 1 : 0;

  draw_block(x, y, 2, by, 1, 1, sc, trim);
  draw_block(x, y, 3, by + 1, 2, 1, sc, trim);
  draw_block(x, y, 10, by, 1, 1, sc, trim);
  draw_block(x, y, 8, by + 1, 2, 1, sc, trim);

  draw_block(x, y, 1, by + 3, 1, 2, sc, trim);
  draw_block(x, y, 11, by + 3, 1, 2, sc, trim);

  draw_block(x, y, 2, by + 2, 9, 7, sc, body);
  draw_block(x, y, 4, by + 7, 5, 1, sc, trim);

  draw_block(x, y, 11, by + 7, 2, 1, sc, body);
  draw_block(x, y, 12, by + 5, 1, 2, sc, trim);

  if (eyes_closed)
  {
    draw_block(x, y, 3, by + 5, 2, 1, sc, eye);
    draw_block(x, y, 8, by + 5, 2, 1, sc, eye);
  }
  else
  {
    draw_block(x, y, 4, by + 4, 1, 2, sc, eye);
    draw_block(x, y, 8, by + 4, 1, 2, sc, eye);
  }

  draw_block(x, y, 3, 9 - la, 2, 2, sc, body);
  draw_block(x, y, 8, 9 - lb, 2, 2, sc, body);
}

static void draw_mascot_by_id(uint8_t id, int x, int y, int sc, bool eyes_closed, int step_frame, bool squish)
{
  if (id == 0)
    draw_mascot_claude(x, y, sc, eyes_closed, step_frame, squish);
  else if (id == 1)
    draw_mascot_gemini(x, y, sc, eyes_closed, step_frame, squish);
  else if (id == 2)
    draw_mascot_deepseek(x, y, sc, eyes_closed, step_frame, squish);
  else
    draw_mascot_gpt(x, y, sc, eyes_closed, step_frame, squish);
}

static void draw_pixel_z(int x, int y, uint16_t col)
{
  display_fill_rect(x, y, 4, 1, col);
  display_draw_pixel(x + 2, y + 1, col);
  display_draw_pixel(x + 1, y + 2, col);
  display_fill_rect(x, y + 3, 4, 1, col);
}

static void draw_pixel_heart(int x, int y, uint16_t col)
{
  display_fill_rect(x + 1, y, 2, 1, col);
  display_fill_rect(x + 4, y, 2, 1, col);
  display_fill_rect(x, y + 1, 7, 2, col);
  display_fill_rect(x + 1, y + 3, 5, 1, col);
  display_fill_rect(x + 2, y + 4, 3, 1, col);
  display_draw_pixel(x + 3, y + 5, col);
}

static void draw_pixel_note(int x, int y, uint16_t col)
{
  display_fill_rect(x + 2, y, 3, 1, col);
  display_fill_rect(x + 2, y + 1, 1, 4, col);
  display_fill_rect(x, y + 4, 3, 2, col);
}

static void draw_pixel_star(int x, int y, uint16_t col)
{
  display_draw_pixel(x, y - 1, col);
  display_draw_pixel(x - 1, y, col);
  display_draw_pixel(x, y, col);
  display_draw_pixel(x + 1, y, col);
  display_draw_pixel(x, y + 1, col);
}

static void draw_mascots_stage(uint8_t hour)
{
  uint8_t mask = scene_clock_get_mascots();
  uint8_t ids[CLOCK_MASCOT_COUNT];
  uint8_t count = 0;
  uint8_t i;
  int sc;
  int px[CLOCK_MASCOT_COUNT];
  int py[CLOCK_MASCOT_COUNT];
  bool sleep_time = (hour >= 23 || hour <= 5);
  bool morning_time = (hour >= 6 && hour <= 8);
  bool dusk_time = (hour >= 17 && hour <= 19);
  bool evening_time = (hour >= 20 && hour <= 22);
  bool blink = (fmodf(g_anim_t, 3.8f) > 3.58f);
  float ev_p = (g_pet_event_dur > 0.1f) ? (g_pet_event_t / g_pet_event_dur) : 0.0f;
  int top_y = 186;
  bool has_whale = false;
  int whale_idx = -1;

  for (i = 0; i < CLOCK_MASCOT_COUNT; i++)
  {
    if (mask & (1U << i))
    {
      if (i == 2)
      {
        has_whale = true;
        whale_idx = (int)count;
      }
      ids[count++] = i;
    }
  }

  if (count == 0)
    return;

  if (count == 1)
  {
    sc = 3;
    px[0] = 170;
    py[0] = 186;
    top_y = 182;
  }
  else if (count == 2)
  {
    sc = 2;
    px[0] = 160;
    py[0] = 197;
    px[1] = 193;
    py[1] = 197;
    top_y = 192;

    if (!sleep_time && g_pet_event == PET_EVENT_STACK_RIDE)
    {
      float ride = sinf(ev_p * 3.14159f);
      float hold = (ev_p > 0.2f && ev_p < 0.8f) ? 1.0f : ride;
      int sway = (int)(sinf(g_anim_t * 6.0f) * 2.0f * hold);
      px[0] = 160 + (int)(17.0f * hold);
      px[1] = 193 - (int)(16.0f * hold) + sway;
      py[1] = 197 - (int)(20.0f * hold);
      top_y = py[1] - 4;
    }
  }
  else if (count == 3)
  {
    sc = 2;
    px[0] = 160;
    py[0] = 197;
    px[1] = 193;
    py[1] = 197;
    px[2] = 176;
    py[2] = 176;
    top_y = 172;
  }
  else
  {
    sc = 2;
    px[0] = 160;
    py[0] = 197;
    px[1] = 193;
    py[1] = 197;
    px[2] = 160;
    py[2] = 176;
    px[3] = 193;
    py[3] = 176;
    top_y = 172;
  }

  for (i = 0; i < count; i++)
  {
    int dx = 0;
    int dy = 0;
    int step = 0;
    bool squish = false;
    bool closed = sleep_time ? true : blink;

    if (sleep_time)
    {
      squish = (sinf(g_anim_t * 1.6f + (float)i * 1.4f) > 0.0f);
      if (g_pet_event == PET_EVENT_LOVE_BURST && i == 0)
        dx = (int)(sinf(g_anim_t * 14.0f) * 1.2f);
    }
    else if (g_pet_event == PET_EVENT_GROUP_JUMP)
    {
      dy = -(int)(fabsf(sinf(ev_p * 6.28318f)) * 5.0f);
      step = ((int)(g_anim_t * 8.0f) & 1) ? 1 : 2;
    }
    else if (g_pet_event == PET_EVENT_WAVE_HOP)
    {
      float phase = ev_p * 2.2f - (float)i * 0.25f;
      if (phase > 0.0f && phase < 1.0f)
        dy = -(int)(sinf(phase * 3.14159f) * 6.0f);
      step = 1;
    }
    else if (g_pet_event == PET_EVENT_STACK_RIDE && count >= 3)
    {
      if (i >= 2)
        dy = -(int)(fabsf(sinf(ev_p * 9.42477f)) * 4.0f);
      else
        squish = (sinf(ev_p * 9.42477f) > 0.3f);
    }
    else if (g_pet_event == PET_EVENT_LOVE_BURST)
    {
      dx = (int)(sinf(g_anim_t * 3.2f + (float)i) * 1.5f);
      closed = (ev_p > 0.25f && ev_p < 0.75f);
    }
    else if (morning_time)
    {
      if (fmodf(g_anim_t + (float)i * 0.9f, 2.6f) < 0.35f)
        dy = -2;
    }
    else if (dusk_time)
    {
      dx = (int)(sinf(g_anim_t * 1.8f) * 1.5f);
    }
    else if (evening_time)
    {
      int beat = ((int)(g_anim_t * 2.4f) + (int)i) & 1;
      squish = (beat != 0);
      step = beat ? 1 : 2;
    }
    else
    {
      float cyc = fmodf(g_anim_t + (float)i * 0.8f, 3.6f);
      if (cyc < 0.45f)
        dy = -(int)(sinf(cyc * 6.9813f) * 4.0f);
      step = (((int)(g_anim_t * 3.5f) + (int)i) & 1) ? 1 : 2;
    }

    draw_mascot_by_id(ids[i], px[i] + dx, py[i] + dy, sc, closed, step, squish);
  }

  if (sleep_time)
  {
    float z1 = fmodf(g_anim_t * 0.55f, 1.0f);
    float z2 = fmodf(g_anim_t * 0.55f + 0.5f, 1.0f);
    draw_pixel_z(176 + (int)(z1 * 4.0f), top_y - 4 - (int)(z1 * 10.0f),
                 scale_col(rgb(154, 212, 255), (uint8_t)(100.0f - z1 * 70.0f)));
    draw_pixel_z(202 + (int)(z2 * 4.0f), top_y - 5 - (int)(z2 * 10.0f),
                 scale_col(rgb(196, 178, 255), (uint8_t)(100.0f - z2 * 70.0f)));
    return;
  }

  if (g_pet_event == PET_EVENT_LOVE_BURST || dusk_time)
  {
    float hp = (g_pet_event == PET_EVENT_LOVE_BURST) ? ev_p : fmodf(g_anim_t * 0.65f, 1.0f);
    draw_pixel_heart(187, top_y - 4 - (int)(hp * 10.0f),
                     scale_col(rgb(255, 116, 168), (uint8_t)(100.0f - hp * 60.0f)));
    return;
  }

  if (g_pet_event == PET_EVENT_GROUP_JUMP)
  {
    draw_pixel_star(172, top_y - 5, rgb(255, 224, 110));
    draw_pixel_star(191, top_y - 9, rgb(120, 232, 255));
    draw_pixel_star(210, top_y - 5, rgb(255, 152, 198));
    return;
  }

  if (g_pet_event == PET_EVENT_SPLASH_NOTE)
  {
    if (has_whale && whale_idx >= 0)
    {
      int wx = px[whale_idx] + 5 * sc;
      int wy = py[whale_idx] - 2;
      int h = (int)(sinf(ev_p * 3.14159f) * 8.0f);
      if (h > 1)
      {
        display_draw_line(wx, wy, wx, wy - h, rgb(138, 226, 255));
        display_draw_pixel(wx - 2, wy - h + 1, rgb(206, 244, 255));
        display_draw_pixel(wx + 2, wy - h + 1, rgb(206, 244, 255));
      }
    }
    else
    {
      draw_pixel_note(188 + (int)(sinf(g_anim_t * 4.0f) * 3.0f),
                      top_y - 4 - (int)(ev_p * 10.0f),
                      rgb(122, 232, 255));
    }
    return;
  }

  if (morning_time)
  {
    float st = fmodf(g_anim_t * 0.9f, 1.0f);
    display_fill_rect(189 + (int)(st * 2.0f), top_y - 3 - (int)(st * 7.0f), 2, 2, rgb(156, 192, 224));
    display_fill_rect(193 - (int)(st * 2.0f), top_y - 6 - (int)(st * 6.0f), 2, 2, rgb(124, 164, 204));
  }
  else if (evening_time)
  {
    float np = fmodf(g_anim_t * 0.8f, 1.0f);
    draw_pixel_note(188 + (int)(sinf(g_anim_t * 3.0f) * 3.0f),
                    top_y - 4 - (int)(np * 10.0f),
                    scale_col(rgb(122, 232, 255), (uint8_t)(100.0f - np * 60.0f)));
  }
}

static void refresh_marquee_text(const ClockSnapshot *clk, const WeatherSnapshot *w)
{
  char next_buf[128];
  const WifiInfo *net = wifi_driver_get_info();
  const char *ip_str = (net->sta_status == WIFI_STA_CONNECTED) ? net->sta_ip : net->ap_ip;
  char wind_lvl[16];

  if (!w->weather_valid)
  {
    snprintf(next_buf, sizeof(next_buf), "正在同步天气与位置 · %s · IP %s",
             day_phase_cn(clk->day_phase), ip_str);
  }
  else
  {
    if (w->wind_level <= 3)
      snprintf(wind_lvl, sizeof(wind_lvl), "<=3级");
    else
      snprintf(wind_lvl, sizeof(wind_lvl), "%u级", (unsigned int)w->wind_level);

    snprintf(next_buf, sizeof(next_buf), "%s%s · %.1fkm/h · %s · IP %s",
             time_weather_wind_dir_name(w->wind_dir_index),
             wind_lvl,
             w->wind_kmh,
             day_phase_cn(clk->day_phase),
             ip_str);
  }

  if (strcmp(next_buf, g_marquee_buf) != 0)
  {
    snprintf(g_marquee_buf, sizeof(g_marquee_buf), "%s", next_buf);
    g_marquee_w = display_measure_utf8_width(g_marquee_buf);
  }
}

void scene_clock_enter(void)
{
  g_anim_t = 0.0f;
  g_scroll_x = 0.0f;
  g_marquee_buf[0] = '\0';
  g_marquee_w = 0;
  g_pet_event = PET_EVENT_NONE;
  g_pet_event_t = 0.0f;
  g_pet_cooldown = 3.5f;
}

void scene_clock_update(float dt)
{
  g_anim_t += dt;
  if (g_anim_t > 628.3185f)
    g_anim_t -= 628.3185f;

  g_scroll_x += dt * MARQUEE_SPEED;
  if (g_marquee_w > 0)
  {
    float loop_span = (float)(g_marquee_w + 36);
    if (g_scroll_x >= loop_span)
      g_scroll_x -= loop_span;
  }

  if (g_pet_event != PET_EVENT_NONE)
  {
    g_pet_event_t += dt;
    if (g_pet_event_t >= g_pet_event_dur)
    {
      g_pet_event = PET_EVENT_NONE;
      g_pet_event_t = 0.0f;
      g_pet_cooldown = 4.0f + (float)(next_rand() % 45U) * 0.1f;
    }
  }
  else
  {
    g_pet_cooldown -= dt;
    if (g_pet_cooldown <= 0.0f)
    {
      g_pet_event = (PetEventKind)(1U + (next_rand() % 5U));
      g_pet_event_t = 0.0f;
      g_pet_event_dur = 1.8f + (float)(next_rand() % 8U) * 0.1f;
    }
  }
}

void scene_clock_set_theme(uint8_t theme_id)
{
  AppState *state = app_state_get();
  state->clock_theme = (uint8_t)(theme_id % CLOCK_THEME_COUNT);
  storage_save_state(state);
}

uint8_t scene_clock_get_theme(void)
{
  return (uint8_t)(app_state_get()->clock_theme % CLOCK_THEME_COUNT);
}

void scene_clock_set_mascots(uint8_t mask)
{
  AppState *state = app_state_get();
  state->clock_mascots = (uint8_t)(mask & 0x0FU);
  storage_save_state(state);
}

uint8_t scene_clock_get_mascots(void)
{
  return (uint8_t)(app_state_get()->clock_mascots & 0x0FU);
}

void scene_clock_feed(uint8_t amount)
{
  AppState *state = app_state_get();
  state->clock_theme = (uint8_t)((state->clock_theme + amount) % CLOCK_THEME_COUNT);
  storage_save_state(state);
}

void scene_clock_render(void)
{
  ClockSnapshot clk;
  WeatherSnapshot w;
  ClockPalette pal;
  char date_buf[24];
  char year_buf[8];
  char temp_buf[16];
  char hum_buf[12];
  const char *w_label;
  int city_w;
  int pill_x;
  int pill_w;
  uint16_t temp_col;
  float temp_ratio;
  int bar_x;
  int sweep_x;
  uint16_t h1_col;
  uint16_t h2_col;
  uint16_t m1_col;
  uint16_t m2_col;
  uint16_t s1_col;
  uint16_t s2_col;

  time_weather_get_clock(&clk);
  time_weather_get_weather(&w);
  pal = get_palette(scene_clock_get_theme());
  refresh_marquee_text(&clk, &w);

  if (pal.rainbow)
  {
    float bh = g_anim_t * 28.0f;
    h1_col = hsv_rgb565(bh, 76, 100);
    h2_col = hsv_rgb565(bh + 32.0f, 76, 100);
    m1_col = hsv_rgb565(bh + 74.0f, 76, 100);
    m2_col = hsv_rgb565(bh + 106.0f, 76, 100);
    s1_col = hsv_rgb565(bh + 150.0f, 76, 100);
    s2_col = hsv_rgb565(bh + 182.0f, 76, 100);
  }
  else
  {
    h1_col = pal.hour_col;
    h2_col = pal.hour_col;
    m1_col = pal.min_col;
    m2_col = pal.min_col;
    s1_col = pal.sec_col;
    s2_col = pal.sec_col;
  }

  display_clear(COLOR_BLACK);
  draw_corner_hud(pal.dim_col);
  draw_ambient_stars(pal.accent_col);

  draw_pin_icon(18, 22, pal.accent_col);
  display_draw_utf8_text(30, 19, w.city, rgb(244, 248, 255), 30, 17, 74, 20);

  w_label = weather_cn(w.kind);
  city_w = display_measure_utf8_width(w.city);
  if (city_w > 66)
    city_w = 66;
  pill_x = 34 + city_w;
  pill_w = display_measure_utf8_width(w_label) + 12;
  if (pill_x + pill_w > 154)
    pill_x = 154 - pill_w;
  display_fill_round_rect(pill_x, 19, pill_w, 18, 9, pal.pill_bg);
  display_draw_round_rect(pill_x, 19, pill_w, 18, 9, scale_col(pal.accent_col, 70));
  display_draw_utf8_text(pill_x + 6, 20, w_label, pal.accent_col, pill_x + 2, 19, pill_w - 4, 18);

  display_fill_round_rect(MARQUEE_X, MARQUEE_Y, MARQUEE_W, MARQUEE_H, 10, pal.pill_bg);
  display_draw_round_rect(MARQUEE_X, MARQUEE_Y, MARQUEE_W, MARQUEE_H, 10, pal.dim_col);
  if (g_marquee_w > 0)
  {
    int tx = MARQUEE_X + 8 - (int)g_scroll_x;
    int span = g_marquee_w + 36;
    display_draw_utf8_text(tx, MARQUEE_Y + 2, g_marquee_buf, rgb(186, 206, 226),
                           MARQUEE_X + 6, MARQUEE_Y + 1, MARQUEE_W - 12, MARQUEE_H - 2);
    display_draw_utf8_text(tx + span, MARQUEE_Y + 2, g_marquee_buf, rgb(186, 206, 226),
                           MARQUEE_X + 6, MARQUEE_Y + 1, MARQUEE_W - 12, MARQUEE_H - 2);
  }

  draw_weather_icon(191, 41, w.kind, clk.day_phase);

  draw_seg_digit(16, 74, 29, 50, 6, (uint8_t)(clk.hour / 10U), h1_col);
  draw_seg_digit(49, 74, 29, 50, 6, (uint8_t)(clk.hour % 10U), h2_col);

  if (clk.millisecond < 500U)
  {
    display_fill_circle(86, 90, 3, pal.accent_col);
    display_fill_circle(86, 107, 3, pal.accent_col);
  }

  draw_seg_digit(95, 74, 29, 50, 6, (uint8_t)(clk.minute / 10U), m1_col);
  draw_seg_digit(128, 74, 29, 50, 6, (uint8_t)(clk.minute % 10U), m2_col);

  display_fill_round_rect(168, 74, 48, 18, 9, pal.pill_bg);
  display_draw_round_rect(168, 74, 48, 18, 9, scale_col(pal.sec_col, 65));
  display_draw_utf8_text(176, 75, day_phase_cn(clk.day_phase), pal.sec_col, 170, 74, 44, 18);

  draw_seg_digit(170, 96, 20, 28, 4, (uint8_t)(clk.second / 10U), s1_col);
  draw_seg_digit(194, 96, 20, 28, 4, (uint8_t)(clk.second % 10U), s2_col);

  bar_x = 18;
  display_fill_rect(bar_x, 132, 202, 2, pal.dim_col);
  sweep_x = bar_x + (int)((uint32_t)clk.millisecond * 176U / 1000U);
  display_fill_round_rect(sweep_x, 131, 26, 4, 2, pal.accent_col);

  snprintf(date_buf, sizeof(date_buf), "%02u月%02u日", (unsigned int)clk.month, (unsigned int)clk.day);
  snprintf(year_buf, sizeof(year_buf), "%04u", (unsigned int)clk.year);
  display_draw_utf8_text(20, 142, date_buf, rgb(236, 244, 252), 18, 140, 84, 20);
  display_draw_utf8_text(104, 142, weekday_cn(clk.weekday), pal.accent_col, 102, 140, 48, 20);
  display_draw_utf8_text(184, 142, year_buf, rgb(120, 142, 168), 180, 140, 44, 20);

  if (w.temp_c < 5.0f)
    temp_col = rgb(72, 198, 255);
  else if (w.temp_c < 26.0f)
    temp_col = rgb(255, 166, 86);
  else
    temp_col = rgb(255, 96, 104);

  temp_ratio = (w.temp_c + 10.0f) / 50.0f;
  draw_thermometer_icon(19, 171, temp_col);
  draw_capsule_bar(34, 173, 66, 11, temp_ratio, temp_col);
  if (w.weather_valid)
    snprintf(temp_buf, sizeof(temp_buf), "%.1f°C", w.temp_c);
  else
    snprintf(temp_buf, sizeof(temp_buf), "--°C");
  display_draw_utf8_text(105, 170, temp_buf, rgb(240, 246, 252), 104, 168, 52, 20);

  draw_droplet_icon(19, 197);
  draw_capsule_bar(34, 199, 66, 11, (float)w.humidity / 100.0f, rgb(56, 186, 255));
  if (w.weather_valid)
    snprintf(hum_buf, sizeof(hum_buf), "%u%%", (unsigned int)w.humidity);
  else
    snprintf(hum_buf, sizeof(hum_buf), "--%%");
  display_draw_utf8_text(105, 196, hum_buf, rgb(214, 236, 252), 104, 194, 50, 20);

  draw_mascots_stage(clk.hour);
}
