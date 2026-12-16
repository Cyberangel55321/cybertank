#include "scenes/scene_3d_tree.h"

#include <math.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <esp_heap_caps.h>
#include "board_config.h"
#include "drivers/display_driver.h"

#define STATIC_ONLY             0
#define PRISM_MIRROR_MODE       TFT_DEFAULT_MIRROR
#define BG_STAR_COUNT           48
#define DRIFT_SNOW_COUNT        24
#define BREATH_AMP              0.15f

#define TREE_PI                 3.14159265f
#define TREE_TWO_PI             6.28318530f
#define TREE_CX                 120.0f
#define TIER_COUNT              6
#define ORNAMENT_COUNT          14
#define FRAME_BYTES             (SCREEN_WIDTH * SCREEN_HEIGHT * 2U)
#define SIN_LUT_SIZE            256
#define GLOW_LUT_SIZE           64
#define PRISM_MIN_X             PRISM_SAFE_MARGIN_PX
#define PRISM_MAX_X             (SCREEN_WIDTH - PRISM_SAFE_MARGIN_PX - 1)
#define PRISM_MIN_Y             PRISM_SAFE_MARGIN_PX
#define PRISM_MAX_Y             (SCREEN_HEIGHT - PRISM_SAFE_MARGIN_PX - 1)

typedef struct
{
  float top_y;
  float bot_y;
  float top_hw;
  float bot_hw;
  float lobes;
  float lobe_amp;
  float snow_depth;
} TierSpec;

typedef struct
{
  float x;
  float y;
  float radius;
  float r;
  float g;
  float b;
  float phase;
} OrnamentSpec;

typedef struct
{
  float x;
  float y;
  float speed;
  float phase;
  float radius;
  float angle;
  float spin;
  float bright;
  uint8_t kind;
} DriftSnow;

static const TierSpec k_tiers[TIER_COUNT] =
{
  { 38.0f,  65.0f,  0.0f, 22.0f,  7.0f, 2.6f, 0.34f},
  { 55.0f,  86.0f,  9.0f, 34.0f,  9.0f, 3.2f, 0.33f},
  { 74.0f, 108.0f, 16.0f, 45.0f, 11.0f, 3.8f, 0.31f},
  { 95.0f, 130.0f, 22.0f, 56.0f, 12.0f, 4.3f, 0.29f},
  {117.0f, 152.0f, 28.0f, 66.0f, 13.0f, 4.8f, 0.27f},
  {139.0f, 174.0f, 35.0f, 76.0f, 15.0f, 5.2f, 0.26f},
};

static const OrnamentSpec k_ornaments[ORNAMENT_COUNT] =
{
  {111.0f,  60.0f, 3.2f, 255.0f,  90.0f, 110.0f, 0.2f},
  {128.0f,  68.0f, 3.3f, 255.0f, 209.0f, 102.0f, 1.3f},
  {103.0f,  81.0f, 3.5f,  51.0f, 181.0f, 255.0f, 2.4f},
  {134.0f,  85.0f, 3.4f, 255.0f,  90.0f, 110.0f, 3.5f},
  { 95.0f, 102.0f, 3.7f, 255.0f, 209.0f, 102.0f, 0.8f},
  {120.0f, 105.0f, 3.6f,  51.0f, 181.0f, 255.0f, 1.9f},
  {145.0f, 104.0f, 3.7f, 255.0f,  90.0f, 110.0f, 3.0f},
  { 86.0f, 125.0f, 3.9f,  51.0f, 181.0f, 255.0f, 4.1f},
  {112.0f, 127.0f, 3.8f, 255.0f, 209.0f, 102.0f, 5.2f},
  {151.0f, 126.0f, 3.9f, 255.0f,  90.0f, 110.0f, 0.5f},
  { 76.0f, 148.0f, 4.1f, 255.0f,  90.0f, 110.0f, 1.6f},
  {126.0f, 149.0f, 4.0f, 255.0f, 209.0f, 102.0f, 2.7f},
  {161.0f, 147.0f, 4.1f,  51.0f, 181.0f, 255.0f, 3.8f},
  { 96.0f, 165.0f, 4.2f,  51.0f, 181.0f, 255.0f, 4.9f},
};

static int16_t g_tree_left[SCREEN_HEIGHT];
static int16_t g_tree_right[SCREEN_HEIGHT];
static uint16_t *g_baked_bg = NULL;
static DriftSnow g_drift[DRIFT_SNOW_COUNT];
static float g_sin_lut[SIN_LUT_SIZE];
static uint8_t g_glow_lut[GLOW_LUT_SIZE];

static float g_time = 0.0f;
static uint32_t g_rng = 0x7A3C91E5UL;
static bool g_baked = false;

static void init_runtime_luts(void)
{
  int i;
  for (i = 0; i < SIN_LUT_SIZE; i++)
    g_sin_lut[i] = sinf((float)i * (TREE_TWO_PI / (float)SIN_LUT_SIZE));

  for (i = 0; i < GLOW_LUT_SIZE; i++)
  {
    float d2 = (float)i / (float)(GLOW_LUT_SIZE - 1);
    float w = expf(-d2 * 3.2f) * (1.0f - d2);
    int v = (int)(w * 255.0f + 0.5f);
    if (v < 0)
      v = 0;
    else if (v > 255)
      v = 255;
    g_glow_lut[i] = (uint8_t)v;
  }
}

static inline float fast_sin(float rad)
{
  int idx = (int)(rad * ((float)SIN_LUT_SIZE / TREE_TWO_PI)) & (SIN_LUT_SIZE - 1);
  return g_sin_lut[idx];
}

static inline float fast_cos(float rad)
{
  int idx = ((int)(rad * ((float)SIN_LUT_SIZE / TREE_TWO_PI)) + (SIN_LUT_SIZE / 4)) & (SIN_LUT_SIZE - 1);
  return g_sin_lut[idx];
}

static float rand_unit(void)
{
  g_rng = g_rng * 1664525UL + 1013904223UL;
  return (float)((g_rng >> 8) & 0xFFFFUL) / 65535.0f;
}

static inline float clampf(float v, float lo, float hi)
{
  if (v < lo)
    return lo;
  if (v > hi)
    return hi;
  return v;
}

static inline float smoothstep(float e0, float e1, float x)
{
  float t = clampf((x - e0) / (e1 - e0), 0.0f, 1.0f);
  return t * t * (3.0f - 2.0f * t);
}

static inline uint16_t pack_be565(float r, float g, float b)
{
  uint8_t ir = (uint8_t)clampf(r + 0.5f, 0.0f, 255.0f);
  uint8_t ig = (uint8_t)clampf(g + 0.5f, 0.0f, 255.0f);
  uint8_t ib = (uint8_t)clampf(b + 0.5f, 0.0f, 255.0f);
  uint16_t le = (uint16_t)(((ir & 0xF8U) << 8) | ((ig & 0xFCU) << 3) | (ib >> 3));
  return __builtin_bswap16(le);
}

static inline void unpack_be565(uint16_t be, float *r, float *g, float *b)
{
  uint16_t le = __builtin_bswap16(be);
  *r = (float)((le >> 8) & 0xF8U);
  *g = (float)((le >> 3) & 0xFCU);
  *b = (float)((le << 3) & 0xF8U);
}

static inline bool in_prism_box(int x, int y)
{
  return (x >= PRISM_MIN_X && x <= PRISM_MAX_X && y >= PRISM_MIN_Y && y <= PRISM_MAX_Y);
}

static inline void set_px(uint16_t *fb, int x, int y, float r, float g, float b)
{
  if (!in_prism_box(x, y))
    return;
  fb[y * SCREEN_WIDTH + x] = pack_be565(r, g, b);
}

static inline void add_px_u8(uint16_t *fb, int x, int y, int ar, int ag, int ab)
{
  uint16_t le;
  int r;
  int g;
  int b;

  if (!in_prism_box(x, y))
    return;

  le = __builtin_bswap16(fb[y * SCREEN_WIDTH + x]);
  r = ((le >> 8) & 0xF8) + ar;
  g = ((le >> 3) & 0xFC) + ag;
  b = ((le << 3) & 0xF8) + ab;

  if (r > 255)
    r = 255;
  if (g > 255)
    g = 255;
  if (b > 255)
    b = 255;

  le = (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
  fb[y * SCREEN_WIDTH + x] = __builtin_bswap16(le);
}

static void draw_fast_glow_add(uint16_t *fb, int cx, int cy, int rad,
                               int r, int g, int b, int strength_256)
{
  int r2;
  int x;
  int y;
  int sr;
  int sg;
  int sb;

  if (rad <= 0 || strength_256 <= 1)
    return;

  r2 = rad * rad;
  sr = (r * strength_256) >> 8;
  sg = (g * strength_256) >> 8;
  sb = (b * strength_256) >> 8;

  for (y = -rad; y <= rad; y++)
  {
    int py = cy + y;
    int y2;
    if (py < PRISM_MIN_Y || py > PRISM_MAX_Y)
      continue;
    y2 = y * y;
    for (x = -rad; x <= rad; x++)
    {
      int d2 = x * x + y2;
      int lut_idx;
      int w;
      if (d2 >= r2)
        continue;
      lut_idx = (d2 * (GLOW_LUT_SIZE - 1)) / r2;
      w = g_glow_lut[lut_idx];
      if (w == 0)
        continue;
      add_px_u8(fb, cx + x, py, (sr * w) >> 8, (sg * w) >> 8, (sb * w) >> 8);
    }
  }
}

static inline void add_px(uint16_t *fb, int x, int y, float ar, float ag, float ab)
{
  float br;
  float bg;
  float bb;

  if (!in_prism_box(x, y))
    return;

  unpack_be565(fb[y * SCREEN_WIDTH + x], &br, &bg, &bb);
  fb[y * SCREEN_WIDTH + x] = pack_be565(br + ar, bg + ag, bb + ab);
}

static inline void alpha_px(uint16_t *fb, int x, int y, float sr, float sg, float sb, float a)
{
  float br;
  float bg;
  float bb;
  float inv;

  if (!in_prism_box(x, y) || a <= 0.002f)
    return;

  if (a >= 0.998f)
  {
    fb[y * SCREEN_WIDTH + x] = pack_be565(sr, sg, sb);
    return;
  }

  inv = 1.0f - a;
  unpack_be565(fb[y * SCREEN_WIDTH + x], &br, &bg, &bb);
  fb[y * SCREEN_WIDTH + x] = pack_be565(sr * a + br * inv, sg * a + bg * inv, sb * a + bb * inv);
}

static void draw_soft_dot_add(uint16_t *fb, float cx, float cy, float radius,
                              float r, float g, float b, float strength)
{
  int x0 = (int)floorf(cx - radius - 1.0f);
  int x1 = (int)ceilf(cx + radius + 1.0f);
  int y0 = (int)floorf(cy - radius - 1.0f);
  int y1 = (int)ceilf(cy + radius + 1.0f);
  int x;
  int y;

  for (y = y0; y <= y1; y++)
  {
    if ((unsigned int)y >= SCREEN_HEIGHT)
      continue;
    for (x = x0; x <= x1; x++)
    {
      float dx;
      float dy;
      float d2;
      float w;
      if ((unsigned int)x >= SCREEN_WIDTH)
        continue;

      dx = ((float)x + 0.5f - cx) / radius;
      dy = ((float)y + 0.5f - cy) / radius;
      d2 = dx * dx + dy * dy;
      if (d2 >= 1.0f)
        continue;

      w = expf(-d2 * 3.2f) * (1.0f - d2) * strength;
      add_px(fb, x, y, r * w, g * w, b * w);
    }
  }
}

static float eval_tier_bottom_y(const TierSpec *t, float x)
{
  float dx = x - TREE_CX;
  float u = clampf(fabsf(dx) / fmaxf(1.0f, t->bot_hw), 0.0f, 1.0f);
  float arch = (1.0f - u * u) * 3.8f;
  float scallop = fabsf(sinf(u * t->lobes * TREE_PI * 0.5f)) * t->lobe_amp;
  float y = t->bot_y - arch + scallop - t->lobe_amp * 0.65f;
  if (y > 175.0f)
    y = 175.0f;
  return y;
}

static bool eval_tree_sample(float x, float y, float *out_r, float *out_g, float *out_b)
{
  int i;
  int hit = -1;
  float hit_u = 0.0f;
  float hit_v = 0.0f;
  float hit_bot_y = 0.0f;

  if (y < 38.0f || y > 175.0f)
    return false;

  for (i = 0; i < TIER_COUNT; i++)
  {
    const TierSpec *t = &k_tiers[i];
    float bot_y;
    float v;
    float hw;
    float edge_wave;

    if (y < t->top_y || y > t->bot_y + t->lobe_amp)
      continue;

    bot_y = eval_tier_bottom_y(t, x);
    if (y > bot_y)
      continue;

    v = clampf((y - t->top_y) / fmaxf(1.0f, bot_y - t->top_y), 0.0f, 1.0f);
    hw = t->top_hw + (t->bot_hw - t->top_hw) * powf(v, 0.92f);
    edge_wave = sinf(v * 9.0f + (float)i * 1.1f) * 1.1f;

    if (fabsf(x - TREE_CX) <= (hw + edge_wave))
    {
      hit = i;
      hit_u = (hw > 0.5f) ? ((x - TREE_CX) / hw) : 0.0f;
      hit_v = v;
      hit_bot_y = bot_y;
      break;
    }
  }

  if (hit < 0)
    return false;

  {
    float nx = clampf(hit_u, -1.0f, 1.0f);
    float nz = sqrtf(fmaxf(0.05f, 1.0f - nx * nx * 0.78f));
    float light_dir = clampf(nz * 0.85f - nx * 0.24f + 0.16f, 0.18f, 1.12f);
    float ao = 1.0f;
    float chevron;
    float r;
    float g;
    float b;

    if (hit > 0)
    {
      float prev_bot = eval_tier_bottom_y(&k_tiers[hit - 1], x);
      float dist_below = y - prev_bot;
      if (dist_below >= 0.0f && dist_below < 9.0f)
        ao = 0.28f + 0.72f * smoothstep(0.0f, 9.0f, dist_below);
    }

    chevron = 0.91f + 0.09f * sinf(fabsf(x - TREE_CX) * 0.85f + y * 0.72f + (float)hit * 1.3f);
    {
      float lit = clampf(light_dir * ao * chevron * (0.82f + 0.26f * hit_v), 0.12f, 1.10f);
      if (lit < 0.55f)
      {
        float k = smoothstep(0.12f, 0.55f, lit);
        r = 3.0f + k * (10.0f - 3.0f);
        g = 56.0f + k * (120.0f - 56.0f);
        b = 54.0f + k * (107.0f - 54.0f);
      }
      else
      {
        float k = smoothstep(0.55f, 1.08f, lit);
        r = 10.0f + k * (63.0f - 10.0f);
        g = 120.0f + k * (240.0f - 120.0f);
        b = 107.0f + k * (196.0f - 107.0f);
      }
    }

    {
      const TierSpec *t = &k_tiers[hit];
      float dist_to_bot = hit_bot_y - y;
      float snow_wave = 0.55f + 0.45f * sinf(nx * 5.2f + (float)hit * 1.7f) * cosf(nx * 2.6f - (float)hit);
      float outer_bias = 0.58f + 0.42f * fabsf(nx);
      float snow_h = (t->bot_y - t->top_y) * t->snow_depth * snow_wave * outer_bias;
      float snow_dist = snow_h - dist_to_bot;

      if (snow_dist > -2.6f && ao > 0.45f)
      {
        if (snow_dist < 0.0f)
        {
          float sh = smoothstep(-2.6f, 0.0f, snow_dist) * 0.65f;
          r = r * (1.0f - sh) + 105.0f * sh;
          g = g * (1.0f - sh) + 178.0f * sh;
          b = b * (1.0f - sh) + 217.0f * sh;
        }
        else
        {
          float cap_t = clampf(snow_dist / fmaxf(1.5f, snow_h), 0.0f, 1.0f);
          float snow_lit = 0.74f + 0.26f * light_dir;
          float sr = (105.0f + cap_t * (201.0f - 105.0f)) * snow_lit;
          float sg = (178.0f + cap_t * (236.0f - 178.0f)) * snow_lit;
          float sb = (217.0f + cap_t * (255.0f - 217.0f)) * snow_lit;
          float edge_aa = smoothstep(0.0f, 1.2f, snow_dist);

          if (cap_t > 0.68f)
          {
            float hi = smoothstep(0.68f, 1.0f, cap_t) * 0.55f;
            sr += (242.0f - sr) * hi;
            sg += (250.0f - sg) * hi;
            sb += (255.0f - sb) * hi;
          }

          r = r * (1.0f - edge_aa) + sr * edge_aa;
          g = g * (1.0f - edge_aa) + sg * edge_aa;
          b = b * (1.0f - edge_aa) + sb * edge_aa;
        }
      }
    }

    *out_r = r;
    *out_g = g;
    *out_b = b;
    return true;
  }
}

static float eval_back_hill_y(float x)
{
  float u = (x - TREE_CX) / 120.0f;
  float dip = expf(-u * u * 3.2f) * 5.0f;
  return 183.0f + dip + sinf(x * 0.026f + 0.6f) * 6.5f + cosf(x * 0.058f - 0.9f) * 2.8f;
}

static float eval_mid_hill_y(float x)
{
  return 194.0f + sinf(x * 0.034f - 1.1f) * 4.5f + cosf(x * 0.072f + 0.5f) * 2.2f;
}

static float eval_front_hill_y(float x)
{
  return 204.0f + sinf(x * 0.041f + 2.0f) * 5.5f + cosf(x * 0.085f - 0.6f) * 2.4f;
}

static void bake_layer1_polar_night(uint16_t *fb)
{
  int x;
  int y;
  int i;

  display_clear(COLOR_BLACK);

  for (y = PRISM_MIN_Y; y <= PRISM_MAX_Y; y++)
  {
    float ty = (float)(y - PRISM_MIN_Y) / 180.0f;
    float grad = clampf(ty, 0.0f, 1.0f);
    float curve = grad * grad;
    float base_r = 1.0f + curve * 8.0f;
    float base_g = 3.0f + curve * 18.0f;
    float base_b = 11.0f + curve * 36.0f;

    for (x = PRISM_MIN_X; x <= PRISM_MAX_X; x++)
    {
      float dx = ((float)x - TREE_CX) / 108.0f;
      float horizon_glow = expf(-dx * dx * 1.4f) * smoothstep(0.35f, 1.0f, grad) * 0.65f;
      float r = base_r + horizon_glow * 4.0f;
      float g = base_g + horizon_glow * 12.0f;
      float b = base_b + horizon_glow * 20.0f;
      set_px(fb, x, y, r, g, b);
    }
  }

  for (i = 0; i < BG_STAR_COUNT; i++)
  {
    float sx = (float)(PRISM_MIN_X + 4) + rand_unit() * (float)(PRISM_MAX_X - PRISM_MIN_X - 8);
    float sy = (float)(PRISM_MIN_Y + 4) + rand_unit() * 160.0f;
    float br = 0.30f + rand_unit() * 0.55f;
    float tint = rand_unit();
    float sr = (tint < 0.25f) ? 255.0f : ((tint < 0.70f) ? 210.0f : 175.0f);
    float sg = (tint < 0.25f) ? 240.0f : ((tint < 0.70f) ? 234.0f : 215.0f);
    float sb = (tint < 0.25f) ? 205.0f : 255.0f;

    if (i < 9)
      draw_soft_dot_add(fb, sx, sy, 1.4f + rand_unit() * 0.5f, sr, sg, sb, br * 0.75f);
    else
      add_px(fb, (int)sx, (int)sy, sr * br, sg * br, sb * br);
  }
}

static void bake_back_snow_ridge(uint16_t *fb)
{
  int x;
  int y;

  for (x = PRISM_MIN_X; x <= PRISM_MAX_X; x++)
  {
    float hy = eval_back_hill_y((float)x);
    float slope = (eval_back_hill_y((float)x + 1.0f) - eval_back_hill_y((float)x - 1.0f)) * 0.5f;
    float lit = clampf(0.84f - slope * 0.45f, 0.52f, 1.08f);
    int y0 = (int)floorf(hy) - 1;

    if (y0 < 174)
      y0 = 174;

    for (y = y0; y <= PRISM_MAX_Y; y++)
    {
      float dy = (float)y + 0.5f - hy;
      float aa;
      float depth;
      float r;
      float g;
      float b;

      if (dy <= -0.5f)
        continue;

      aa = smoothstep(-0.5f, 0.9f, dy);
      depth = clampf(dy / 26.0f, 0.0f, 1.0f);
      r = (145.0f - depth * 92.0f) * lit;
      g = (192.0f - depth * 98.0f) * lit;
      b = (228.0f - depth * 86.0f) * lit;
      if (dy < 2.2f)
      {
        float rim = (1.0f - dy / 2.2f) * 0.35f;
        r += (220.0f - r) * rim;
        g += (240.0f - g) * rim;
        b += (255.0f - b) * rim;
      }
      alpha_px(fb, x, y, r, g, b, aa);
    }
  }
}

static void bake_layer2_trunk(uint16_t *fb)
{
  int y;
  int x;

  for (y = 172; y <= 195; y++)
  {
    float top_ao = smoothstep(172.0f, 179.0f, (float)y);
    for (x = 113; x <= 127; x++)
    {
      float u = ((float)x - 120.0f) / 7.0f;
      float cyl = clampf(1.0f - fabsf(u + 0.18f) * 0.72f, 0.25f, 1.0f);
      float lit = cyl * (0.32f + 0.68f * top_ao);
      float r = 92.0f + (201.0f - 92.0f) * lit;
      float g = 61.0f + (151.0f - 61.0f) * lit;
      float b = 36.0f + (104.0f - 36.0f) * lit;
      set_px(fb, x, y, r, g, b);
    }
  }
}

static void bake_layer3_tree_ssaa(uint16_t *fb)
{
  static const float k_off[2] = {0.25f, 0.75f};
  int y;
  int x;

  for (y = 0; y < SCREEN_HEIGHT; y++)
  {
    g_tree_left[y] = SCREEN_WIDTH;
    g_tree_right[y] = -1;
  }

  for (y = 38; y <= 175; y++)
  {
    for (x = 36; x <= 204; x++)
    {
      float sum_r = 0.0f;
      float sum_g = 0.0f;
      float sum_b = 0.0f;
      int hits = 0;
      int sy;
      int sx;

      for (sy = 0; sy < 2; sy++)
      {
        for (sx = 0; sx < 2; sx++)
        {
          float sr;
          float sg;
          float sb;
          if (eval_tree_sample((float)x + k_off[sx], (float)y + k_off[sy], &sr, &sg, &sb))
          {
            sum_r += sr;
            sum_g += sg;
            sum_b += sb;
            hits++;
          }
        }
      }

      if (hits > 0)
      {
        float cov = (float)hits * 0.25f;
        alpha_px(fb, x, y, sum_r / (float)hits, sum_g / (float)hits, sum_b / (float)hits, cov);
        if (hits >= 2)
        {
          if (x < g_tree_left[y])
            g_tree_left[y] = (int16_t)x;
          if (x > g_tree_right[y])
            g_tree_right[y] = (int16_t)x;
        }
      }
    }
  }
}

static void bake_layer4_garlands(uint16_t *fb)
{
  static const float k_y0[4] = { 62.0f,  88.0f, 116.0f, 144.0f};
  static const float k_y1[4] = { 78.0f, 107.0f, 136.0f, 162.0f};
  int b_idx;
  int y;
  int x;

  for (b_idx = 0; b_idx < 4; b_idx++)
  {
    int min_y = (int)k_y0[b_idx] - 9;
    int max_y = (int)k_y1[b_idx] + 13;

    if (min_y < 46)
      min_y = 46;
    if (max_y > 166)
      max_y = 166;

    for (y = min_y; y <= max_y; y++)
    {
      int lx = g_tree_left[y];
      int rx = g_tree_right[y];
      float span;

      if (lx >= rx)
        continue;

      span = (float)(rx - lx);
      for (x = lx; x <= rx; x++)
      {
        float u = ((float)x - (float)lx) / fmaxf(1.0f, span);
        float curve_y = k_y0[b_idx] + u * (k_y1[b_idx] - k_y0[b_idx]) + sinf(u * TREE_PI) * 5.2f;
        float dist = fabsf((float)y - curve_y);
        float edge_fade = smoothstep(0.0f, 10.0f, (float)(x - lx)) *
                          smoothstep(0.0f, 10.0f, (float)(rx - x));

        if (dist < 7.5f && edge_fade > 0.01f)
        {
          float glow = expf(-dist * dist * 0.075f) * edge_fade;
          float core = expf(-dist * dist * 0.95f) * edge_fade;
          float bead = powf(0.5f + 0.5f * sinf(u * 26.0f + (float)b_idx * 1.5f), 6.0f) *
                       expf(-dist * dist * 0.5f) * edge_fade;

          add_px(fb, x, y,
                 217.0f * glow * 0.32f + 255.0f * core * 0.85f + 255.0f * bead * 0.45f,
                 126.0f * glow * 0.30f + 216.0f * core * 0.82f + 245.0f * bead * 0.42f,
                  20.0f * glow * 0.25f +  89.0f * core * 0.70f + 190.0f * bead * 0.35f);
        }
      }
    }
  }
}

static void bake_layer5_ornaments(uint16_t *fb)
{
  int i;
  for (i = 0; i < ORNAMENT_COUNT; i++)
  {
    const OrnamentSpec *o = &k_ornaments[i];
    int x0 = (int)floorf(o->x - o->radius - 1.0f);
    int x1 = (int)ceilf(o->x + o->radius + 1.0f);
    int y0 = (int)floorf(o->y - o->radius - 1.0f);
    int y1 = (int)ceilf(o->y + o->radius + 1.0f);
    int x;
    int y;

    draw_soft_dot_add(fb, o->x, o->y, o->radius * 2.7f, o->r, o->g, o->b, 0.42f);

    for (y = y0; y <= y1; y++)
    {
      for (x = x0; x <= x1; x++)
      {
        float dx = ((float)x + 0.5f - o->x) / o->radius;
        float dy = ((float)y + 0.5f - o->y) / o->radius;
        float d = sqrtf(dx * dx + dy * dy);
        if (d > 1.08f)
          continue;

        {
          float aa = 1.0f - smoothstep(0.86f, 1.06f, d);
          float hdx = dx + 0.35f;
          float hdy = dy + 0.35f;
          float spec = expf(-(hdx * hdx + hdy * hdy) * 7.5f);
          float body = 0.42f + 0.58f * sqrtf(fmaxf(0.0f, 1.0f - d * d));
          float rr = o->r * body + 255.0f * spec * 0.85f;
          float gg = o->g * body + 255.0f * spec * 0.85f;
          float bb = o->b * body + 255.0f * spec * 0.85f;
          alpha_px(fb, x, y, rr, gg, bb, aa);
        }
      }
    }
  }
}

static bool point_in_tri(float px, float py, float ax, float ay, float bx, float by, float cx, float cy)
{
  float d1 = (px - bx) * (ay - by) - (ax - bx) * (py - by);
  float d2 = (px - cx) * (by - cy) - (bx - cx) * (py - cy);
  float d3 = (px - ax) * (cy - ay) - (cx - ax) * (py - ay);
  bool has_neg = (d1 < 0.0f) || (d2 < 0.0f) || (d3 < 0.0f);
  bool has_pos = (d1 > 0.0f) || (d2 > 0.0f) || (d3 > 0.0f);
  return !(has_neg && has_pos);
}

static void bake_layer6_star(uint16_t *fb)
{
  const float cx = TREE_CX;
  const float cy = 26.0f;
  const float r_out = 14.0f;
  const float r_in = 5.5f;
  float vx[10];
  float vy[10];
  int i;
  int x;
  int y;

  draw_soft_dot_add(fb, cx, cy, 24.0f, 255.0f, 210.0f, 95.0f, 0.52f);

  for (x = (int)cx - 22; x <= (int)cx + 22; x++)
  {
    float d = fabsf((float)x - cx) / 22.0f;
    float w = expf(-d * d * 4.5f) * 0.65f;
    add_px(fb, x, (int)cy, 255.0f * w, 244.0f * w, 200.0f * w);
  }
  for (y = (int)cy - 18; y <= (int)cy + 18; y++)
  {
    float d = fabsf((float)y - cy) / 18.0f;
    float w = expf(-d * d * 4.5f) * 0.65f;
    add_px(fb, (int)cx, y, 255.0f * w, 244.0f * w, 200.0f * w);
  }

  for (i = 0; i < 10; i++)
  {
    float a = -TREE_PI * 0.5f + (float)i * (TREE_PI / 5.0f);
    float rad = ((i & 1) == 0) ? r_out : r_in;
    vx[i] = cx + cosf(a) * rad;
    vy[i] = cy + sinf(a) * rad;
  }

  for (y = 11; y <= 41; y++)
  {
    for (x = 104; x <= 136; x++)
    {
      float sum_r = 0.0f;
      float sum_g = 0.0f;
      float sum_b = 0.0f;
      int hits = 0;
      int sy;
      int sx;

      for (sy = 0; sy < 2; sy++)
      {
        for (sx = 0; sx < 2; sx++)
        {
          float px = (float)x + (sx ? 0.75f : 0.25f);
          float py = (float)y + (sy ? 0.75f : 0.25f);
          for (i = 0; i < 10; i++)
          {
            int next = (i + 1) % 10;
            if (point_in_tri(px, py, cx, cy, vx[i], vy[i], vx[next], vy[next]))
            {
              float d = sqrtf((px - cx) * (px - cx) + (py - cy) * (py - cy)) / r_out;
              float center_w = smoothstep(0.42f, 0.0f, d);
              float fr = ((i & 1) == 0) ? 255.0f : 201.0f;
              float fg = ((i & 1) == 0) ? 229.0f : 138.0f;
              float fb_c = ((i & 1) == 0) ? 143.0f : 44.0f;
              sum_r += fr + (255.0f - fr) * center_w;
              sum_g += fg + (255.0f - fg) * center_w;
              sum_b += fb_c + (255.0f - fb_c) * center_w;
              hits++;
              break;
            }
          }
        }
      }

      if (hits > 0)
        alpha_px(fb, x, y, sum_r / (float)hits, sum_g / (float)hits, sum_b / (float)hits, (float)hits * 0.25f);
    }
  }
}

static void draw_gift_refined(uint16_t *fb, int x0, int y0, int x1, int y1,
                              float r, float g, float b)
{
  int w = x1 - x0 + 1;
  int mid_x = (x0 + x1) / 2;
  int mid_y = (y0 + y1) / 2;
  int x;
  int y;

  draw_soft_dot_add(fb, (float)mid_x, (float)mid_y, (float)w * 0.85f, r, g, b, 0.24f);

  for (y = y0; y <= y1; y++)
  {
    float vy = (float)(y - y0) / (float)(y1 - y0 + 1);
    for (x = x0; x <= x1; x++)
    {
      float ux = (float)(x - x0) / (float)w;
      float shade = (0.72f + 0.34f * (1.0f - ux)) * (0.85f + 0.15f * (1.0f - vy));
      if (y <= y0 + 2)
        shade *= 1.12f;
      set_px(fb, x, y, r * shade, g * shade, b * shade);
    }
  }

  for (y = y0; y <= y1; y++)
  {
    set_px(fb, mid_x - 1, y, 255.0f, 220.0f, 95.0f);
    set_px(fb, mid_x, y, 255.0f, 236.0f, 140.0f);
    set_px(fb, mid_x + 1, y, 224.0f, 168.0f, 52.0f);
  }
  for (x = x0; x <= x1; x++)
  {
    set_px(fb, x, mid_y, 255.0f, 225.0f, 105.0f);
    set_px(fb, x, mid_y + 1, 215.0f, 158.0f, 48.0f);
  }

  for (x = x0; x <= x1; x++)
  {
    float u = (float)(x - x0) / (float)w;
    float mound = sinf(u * TREE_PI) * 1.6f;
    int top_s = y0 - (int)roundf(mound);
    set_px(fb, x, top_s, 238.0f, 248.0f, 255.0f);
    set_px(fb, x, top_s + 1, 201.0f, 236.0f, 255.0f);
    set_px(fb, x, top_s + 2, 105.0f, 178.0f, 217.0f);
  }

  display_draw_line(mid_x, y0 - 2, mid_x - 4, y0 - 5, display_rgb565(255, 225, 105));
  display_draw_line(mid_x, y0 - 2, mid_x + 4, y0 - 5, display_rgb565(255, 225, 105));
  display_draw_line(mid_x - 4, y0 - 5, mid_x - 1, y0 - 5, display_rgb565(255, 238, 155));
  display_draw_line(mid_x + 4, y0 - 5, mid_x + 1, y0 - 5, display_rgb565(255, 238, 155));
}

static void bake_layer7_gifts(uint16_t *fb)
{
  draw_gift_refined(fb, 92, 183, 109, 195, 38.0f, 128.0f, 255.0f);
  draw_gift_refined(fb, 129, 180, 151, 195, 255.0f, 77.0f, 106.0f);
}

static void bake_layer8_snowdrifts(uint16_t *fb)
{
  int x;
  int y;
  int i;

  for (x = PRISM_MIN_X; x <= PRISM_MAX_X; x++)
  {
    float hy = eval_mid_hill_y((float)x);
    float slope = (eval_mid_hill_y((float)x + 1.0f) - eval_mid_hill_y((float)x - 1.0f)) * 0.5f;
    float lit = clampf(0.88f - slope * 0.55f, 0.58f, 1.10f);
    int y0 = (int)floorf(hy) - 1;

    for (y = y0; y <= PRISM_MAX_Y; y++)
    {
      float dy = (float)y + 0.5f - hy;
      float aa;
      float depth;
      float r;
      float g;
      float b;

      if (dy <= -0.5f)
        continue;

      aa = smoothstep(-0.5f, 1.0f, dy);
      depth = clampf(dy / 22.0f, 0.0f, 1.0f);
      r = (212.0f - depth * 120.0f) * lit;
      g = (236.0f - depth * 92.0f) * lit;
      b = (252.0f - depth * 64.0f) * lit;

      if (dy < 2.6f)
      {
        float crest = (1.0f - dy / 2.6f) * 0.50f;
        r += (246.0f - r) * crest;
        g += (252.0f - g) * crest;
        b += (255.0f - b) * crest;
      }

      {
        float d_blue = ((float)x - 100.5f) / 13.0f;
        float d_red = ((float)x - 140.0f) / 16.0f;
        float d_trunk = ((float)x - 120.0f) / 10.0f;
        float contact_y = smoothstep(7.0f, 0.0f, fabsf((float)y - 196.0f));
        float shadow = (expf(-d_blue * d_blue * 1.6f) +
                        expf(-d_red * d_red * 1.6f) +
                        expf(-d_trunk * d_trunk * 1.8f)) * contact_y * 0.34f;
        if (shadow > 0.42f)
          shadow = 0.42f;
        r *= (1.0f - shadow);
        g *= (1.0f - shadow * 0.85f);
        b *= (1.0f - shadow * 0.65f);
      }

      alpha_px(fb, x, y, r, g, b, aa);
    }
  }

  for (x = PRISM_MIN_X; x <= PRISM_MAX_X; x++)
  {
    float hy = eval_front_hill_y((float)x);
    float slope = (eval_front_hill_y((float)x + 1.0f) - eval_front_hill_y((float)x - 1.0f)) * 0.5f;
    float lit = clampf(0.90f - slope * 0.60f, 0.56f, 1.12f);
    int y0 = (int)floorf(hy) - 1;

    for (y = y0; y <= PRISM_MAX_Y; y++)
    {
      float dy = (float)y + 0.5f - hy;
      float aa;
      float depth;
      float r;
      float g;
      float b;
      float ripple;

      if (dy <= -0.5f)
        continue;

      aa = smoothstep(-0.5f, 1.0f, dy);
      depth = clampf(dy / 34.0f, 0.0f, 1.0f);
      ripple = 0.94f + 0.06f * sinf((float)x * 0.09f + dy * 0.14f);
      r = (224.0f - depth * 145.0f) * lit * ripple;
      g = (242.0f - depth * 114.0f) * lit * ripple;
      b = (255.0f - depth * 82.0f) * lit * ripple;

      if (dy < 3.0f)
      {
        float crest = (1.0f - dy / 3.0f) * 0.55f;
        r += (248.0f - r) * crest;
        g += (253.0f - g) * crest;
        b += (255.0f - b) * crest;
      }

      alpha_px(fb, x, y, r, g, b, aa);
    }
  }

  draw_soft_dot_add(fb, 100.5f, 198.0f, 14.0f, 38.0f, 128.0f, 255.0f, 0.18f);
  draw_soft_dot_add(fb, 140.0f, 198.0f, 16.0f, 255.0f, 77.0f, 106.0f, 0.18f);

  for (i = 0; i < 28; i++)
  {
    float sx = (float)(PRISM_MIN_X + 4) + rand_unit() * (float)(PRISM_MAX_X - PRISM_MIN_X - 8);
    float base_y = eval_mid_hill_y(sx) + 2.0f;
    float sy = base_y + rand_unit() * fmaxf(4.0f, (float)(PRISM_MAX_Y - 3) - base_y);
    float br = 0.35f + rand_unit() * 0.45f;
    add_px(fb, (int)sx, (int)sy, 220.0f * br, 242.0f * br, 255.0f * br);
  }
}

static void draw_crystal_segment(uint16_t *fb, float x0, float y0, float x1, float y1,
                                 int r, int g, int b)
{
  float dx = x1 - x0;
  float dy = y1 - y0;
  float dist = fmaxf(fabsf(dx), fabsf(dy));
  int steps = (int)(dist + 0.5f);
  int i;
  int hr = r >> 2;
  int hg = g >> 2;
  int hb = b >> 2;

  if (steps < 1)
  {
    add_px_u8(fb, (int)(x0 + 0.5f), (int)(y0 + 0.5f), r, g, b);
    return;
  }

  for (i = 0; i <= steps; i++)
  {
    float t = (float)i / (float)steps;
    int px = (int)(x0 + dx * t + 0.5f);
    int py = (int)(y0 + dy * t + 0.5f);
    add_px_u8(fb, px,     py,     r,  g,  b);
    add_px_u8(fb, px + 1, py,     hr, hg, hb);
    add_px_u8(fb, px,     py + 1, hr, hg, hb);
  }
}

static void draw_ice_crystal(uint16_t *fb, const DriftSnow *s)
{
  int k;
  float fade = smoothstep(196.0f, 174.0f, s->y);
  float br = s->bright * fade;
  int r;
  int g;
  int b;
  int br_r;
  int br_g;
  int br_b;
  int icx;
  int icy;

  if (br <= 0.03f)
    return;

  r = (int)(195.0f * br);
  g = (int)(236.0f * br);
  b = (int)(255.0f * br);
  icx = (int)(s->x + 0.5f);
  icy = (int)(s->y + 0.5f);

  if (s->kind == 0)
  {
    for (k = 0; k < 2; k++)
    {
      float a = s->angle + (float)k * (TREE_PI * 0.5f);
      float ca = fast_cos(a) * s->radius;
      float sa = fast_sin(a) * s->radius;
      draw_crystal_segment(fb, s->x - ca, s->y - sa, s->x + ca, s->y + sa,
                           (r * 3) >> 2, (g * 3) >> 2, (b * 3) >> 2);
    }
    add_px_u8(fb, icx, icy, (int)(245.0f * br), (int)(252.0f * br), (int)(255.0f * br));
    return;
  }

  if (s->kind == 1)
  {
    draw_fast_glow_add(fb, icx, icy, (int)(s->radius * 0.9f), 120, 200, 255, (int)(br * 64.0f));
    for (k = 0; k < 3; k++)
    {
      float a = s->angle + (float)k * (TREE_PI / 3.0f);
      float ca = fast_cos(a) * s->radius;
      float sa = fast_sin(a) * s->radius;
      draw_crystal_segment(fb, s->x - ca, s->y - sa, s->x + ca, s->y + sa,
                           (r * 3) >> 2, (g * 3) >> 2, (b * 3) >> 2);
    }
    add_px_u8(fb, icx, icy, (int)(255.0f * br), (int)(255.0f * br), (int)(255.0f * br));
    return;
  }

  br_r = (int)(160.0f * br);
  br_g = (int)(210.0f * br);
  br_b = (int)(240.0f * br);
  draw_fast_glow_add(fb, icx, icy, (int)(s->radius * 1.15f), 110, 195, 255, (int)(br * 68.0f));
  for (k = 0; k < 6; k++)
  {
    float a = s->angle + (float)k * (TREE_PI / 3.0f);
    float ca = fast_cos(a);
    float sa = fast_sin(a);
    float tip_x = s->x + ca * s->radius;
    float tip_y = s->y + sa * s->radius;
    float mid_x = s->x + ca * (s->radius * 0.60f);
    float mid_y = s->y + sa * (s->radius * 0.60f);
    float br_len = s->radius * 0.38f;
    float a_l = a + 0.72f;
    float a_r = a - 0.72f;

    draw_crystal_segment(fb, s->x, s->y, tip_x, tip_y, r, g, b);
    draw_crystal_segment(fb, mid_x, mid_y,
                         mid_x + fast_cos(a_l) * br_len, mid_y + fast_sin(a_l) * br_len,
                         br_r, br_g, br_b);
    draw_crystal_segment(fb, mid_x, mid_y,
                         mid_x + fast_cos(a_r) * br_len, mid_y + fast_sin(a_r) * br_len,
                         br_r, br_g, br_b);
  }
  add_px_u8(fb, icx, icy, (int)(255.0f * br), (int)(255.0f * br), (int)(255.0f * br));
}

static void init_drift_snow(void)
{
  int i;
  for (i = 0; i < DRIFT_SNOW_COUNT; i++)
  {
    g_drift[i].x = (float)(PRISM_MIN_X + 4) + rand_unit() * (float)(PRISM_MAX_X - PRISM_MIN_X - 8);
    g_drift[i].y = (float)(PRISM_MIN_Y + 4) + rand_unit() * 170.0f;
    g_drift[i].phase = rand_unit() * 6.28f;
    g_drift[i].angle = rand_unit() * 6.28f;

    if (i < 6)
    {
      g_drift[i].kind = 2;
      g_drift[i].radius = 4.8f + rand_unit() * 1.4f;
      g_drift[i].speed = 7.5f + rand_unit() * 4.5f;
      g_drift[i].spin = (rand_unit() - 0.5f) * 1.4f;
      g_drift[i].bright = 0.72f + rand_unit() * 0.24f;
    }
    else if (i < 14)
    {
      g_drift[i].kind = 1;
      g_drift[i].radius = 3.0f + rand_unit() * 0.9f;
      g_drift[i].speed = 6.0f + rand_unit() * 4.5f;
      g_drift[i].spin = (rand_unit() - 0.5f) * 1.8f;
      g_drift[i].bright = 0.60f + rand_unit() * 0.28f;
    }
    else
    {
      g_drift[i].kind = 0;
      g_drift[i].radius = 1.7f + rand_unit() * 0.6f;
      g_drift[i].speed = 4.5f + rand_unit() * 4.0f;
      g_drift[i].spin = (rand_unit() - 0.5f) * 2.2f;
      g_drift[i].bright = 0.48f + rand_unit() * 0.30f;
    }
  }
}

static void bake_full_scene(void)
{
  uint16_t *fb = display_get_framebuffer();
  if (fb == NULL)
    return;

  init_runtime_luts();
  g_rng = 0x7A3C91E5UL;
  bake_layer1_polar_night(fb);
  bake_back_snow_ridge(fb);
  bake_layer2_trunk(fb);
  bake_layer3_tree_ssaa(fb);
  bake_layer4_garlands(fb);
  bake_layer5_ornaments(fb);
  bake_layer6_star(fb);
  bake_layer7_gifts(fb);
  bake_layer8_snowdrifts(fb);

#if !STATIC_ONLY
  if (g_baked_bg == NULL)
    g_baked_bg = (uint16_t *)heap_caps_malloc(FRAME_BYTES, MALLOC_CAP_SPIRAM);
  if (g_baked_bg != NULL)
    memcpy(g_baked_bg, fb, FRAME_BYTES);
#endif

  init_drift_snow();
  g_baked = true;
}

void scene_3d_tree_enter(void)
{
  display_set_mirror(PRISM_MIRROR_MODE != 0);
  if (!g_baked)
    bake_full_scene();
}

void scene_3d_tree_feed(uint8_t amount)
{
  (void)amount;
  g_time += 0.8f;
}

void scene_3d_tree_update(float dt)
{
#if !STATIC_ONLY
  int i;
  g_time += dt;
  if (g_time > 6283.185f)
    g_time -= 6283.185f;

  for (i = 0; i < DRIFT_SNOW_COUNT; i++)
  {
    g_drift[i].y += g_drift[i].speed * dt;
    g_drift[i].x += fast_sin(g_time * 0.8f + g_drift[i].phase) * 4.2f * dt;
    g_drift[i].angle += g_drift[i].spin * dt;
    if (g_drift[i].angle > TREE_TWO_PI)
      g_drift[i].angle -= TREE_TWO_PI;
    else if (g_drift[i].angle < 0.0f)
      g_drift[i].angle += TREE_TWO_PI;
    if (g_drift[i].y > 196.0f)
    {
      g_drift[i].y = (float)(PRISM_MIN_Y + 2);
      g_drift[i].x = (float)(PRISM_MIN_X + 4) + rand_unit() * (float)(PRISM_MAX_X - PRISM_MIN_X - 8);
    }
  }
#else
  (void)dt;
#endif
}

void scene_3d_tree_render(void)
{
#if !STATIC_ONLY
  uint16_t *fb = display_get_framebuffer();
  int i;

  if (fb == NULL || g_baked_bg == NULL)
    return;

  memcpy(fb, g_baked_bg, FRAME_BYTES);

  for (i = 0; i < ORNAMENT_COUNT; i++)
  {
    const OrnamentSpec *o = &k_ornaments[i];
    float pulse = (0.5f + 0.5f * fast_sin(g_time * 2.2f + o->phase)) * BREATH_AMP;
    draw_fast_glow_add(fb, (int)o->x, (int)o->y, (int)(o->radius * 2.4f),
                       (int)o->r, (int)o->g, (int)o->b, (int)(pulse * 256.0f));
  }

  {
    float star_pulse = (0.5f + 0.5f * fast_sin(g_time * 2.6f)) * BREATH_AMP;
    draw_fast_glow_add(fb, (int)TREE_CX, 26, 20, 255, 220, 115, (int)(star_pulse * 256.0f));
  }

  for (i = 0; i < DRIFT_SNOW_COUNT; i++)
  {
    int sx = (int)g_drift[i].x;
    int sy = (int)g_drift[i].y;
    int pad = (int)g_drift[i].radius + 2;
    if ((unsigned int)sy < SCREEN_HEIGHT && sx >= g_tree_left[sy] - pad && sx <= g_tree_right[sy] + pad)
      continue;

    draw_ice_crystal(fb, &g_drift[i]);
  }
#endif
}
