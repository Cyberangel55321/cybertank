#include "scenes/scene_fish_tank.h"

#include <math.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <esp_heap_caps.h>
#include "board_config.h"
#include "core/app_state.h"
#include "drivers/display_driver.h"
#include "scenes/fish_sprites.h"

#define FISH_PI          3.14159265f
#define FISH_TWO_PI      6.28318530f
#define TANK_CX          120.0f
#define TANK_CY          120.0f
#define TANK_FOCAL       185.0f
#define FRAME_BYTES      (SCREEN_WIDTH * SCREEN_HEIGHT * 2U)
#define PRISM_MIN_X      PRISM_SAFE_MARGIN_PX
#define PRISM_MAX_X      (SCREEN_WIDTH - PRISM_SAFE_MARGIN_PX - 1)
#define PRISM_MIN_Y      PRISM_SAFE_MARGIN_PX
#define PRISM_MAX_Y      (SCREEN_HEIGHT - PRISM_SAFE_MARGIN_PX - 1)
#define PIX_GRID_W       ((PRISM_MAX_X - PRISM_MIN_X + 1) / 2)
#define PIX_GRID_H       ((PRISM_MAX_Y - PRISM_MIN_Y + 1) / 2)

#define SEAWEED_COUNT    7
#define BUBBLE_COUNT     14
#define MAX_FOOD         12
#define MAX_SPARKLES     36
#define SIN_LUT_SIZE     256

typedef enum
{
  MOVE_SWIM_FREE = 0,
  MOVE_JELLY     = 1,
  MOVE_SEAHORSE  = 2,
  MOVE_WALK_SWIM = 3,
  MOVE_CLAM_SLOW = 4
} MoveStyle;

typedef struct
{
  uint8_t species_id;
  MoveStyle style;
  const PixelSprite *sprite;
  float x;
  float y;
  float z;
  float vx;
  float vy;
  float vz;
  float base_y;
  float base_scale;
  float phase;
  float speed;
  float dir;
  float tilt;
  float state_timer;
  float food_timer;
  uint8_t sub_state;
  bool can_eat_food;
  bool wants_food;
} SeaCreature;

typedef struct
{
  MoveStyle style;
  const PixelSprite *sprite;
  float base_y;
  float base_scale;
  float speed;
  bool can_eat_food;
} SpeciesTemplate;

typedef struct
{
  float root_x;
  float height;
  float z;
  float phase;
  float base_width;
} SeaweedBlade;

typedef struct
{
  float x;
  float y;
  float z;
  float vy;
  float radius;
  float phase;
} Bubble;

typedef struct
{
  float x;
  float y;
  float z;
  float phase;
  float bottom_timer;
  bool on_bottom;
  bool active;
} FoodPellet;

typedef struct
{
  float x;
  float y;
  float vx;
  float vy;
  float life;
  uint8_t color_id;
} FeedSparkle;

static const SeaweedBlade k_seaweed[SEAWEED_COUNT] =
{
  { 26.0f, 44.0f, -12.0f, 0.2f, 2.3f},
  { 40.0f, 32.0f,  18.0f, 1.5f, 1.9f},
  { 52.0f, 24.0f,  24.0f, 2.7f, 1.7f},
  {148.0f, 30.0f,  20.0f, 0.8f, 1.9f},
  {162.0f, 24.0f,  26.0f, 2.1f, 1.7f},
  {186.0f, 46.0f, -10.0f, 1.1f, 2.4f},
  {200.0f, 36.0f, -16.0f, 2.5f, 2.2f}
};

static const SpeciesTemplate k_templates[FISH_SPECIES_COUNT] =
{
  {MOVE_SWIM_FREE, &k_sprite_clownfish,    12.0f, 1.95f, 19.0f, true},
  {MOVE_SWIM_FREE, &k_sprite_goldfish,    -44.0f, 1.95f, 17.0f, true},
  {MOVE_SWIM_FREE, &k_sprite_betta,        -6.0f, 2.00f, 20.0f, true},
  {MOVE_SWIM_FREE, &k_sprite_blue_tang,    32.0f, 1.90f, 18.0f, true},
  {MOVE_SWIM_FREE, &k_sprite_turtle,      -26.0f, 2.00f, 12.0f, true},
  {MOVE_JELLY,     &k_sprite_jellyfish,    14.0f, 1.80f,  7.0f, false},
  {MOVE_SEAHORSE,  &k_sprite_seahorse,     30.0f, 1.75f,  6.0f, false},
  {MOVE_WALK_SWIM, &k_sprite_lobster,      76.0f, 1.85f, 14.0f, true},
  {MOVE_WALK_SWIM, &k_sprite_crab,         80.0f, 1.80f, 13.0f, true},
  {MOVE_CLAM_SLOW, &k_sprite_clam_closed,  84.0f, 1.80f,  0.6f, false}
};

static SeaCreature g_creatures[FISH_MAX_TOTAL];
static uint8_t g_active_count = 0;
static uint8_t g_species_counts[FISH_SPECIES_COUNT] = {1, 1, 1, 1, 1, 1, 1, 1, 1, 1};
static Bubble g_bubbles[BUBBLE_COUNT];
static FoodPellet g_food[MAX_FOOD];
static FeedSparkle g_sparkles[MAX_SPARKLES];
static float g_sin_lut[SIN_LUT_SIZE];
static uint16_t *g_tank_bg = NULL;

static uint8_t g_bg_theme = 0;
static uint32_t g_rng = 0x5E21B8C3UL;
static float g_time = 0.0f;
static bool g_initialized = false;
static bool g_bg_baked = false;

static float rand_unit(void)
{
  g_rng = g_rng * 1664525UL + 1013904223UL;
  return (float)((g_rng >> 8) & 0xFFFFUL) / 65535.0f;
}

static void init_sin_lut(void)
{
  int i;
  for (i = 0; i < SIN_LUT_SIZE; i++)
    g_sin_lut[i] = sinf((float)i * (FISH_TWO_PI / (float)SIN_LUT_SIZE));
}

static inline float fast_sin(float rad)
{
  int idx = (int)(rad * ((float)SIN_LUT_SIZE / FISH_TWO_PI)) & (SIN_LUT_SIZE - 1);
  return g_sin_lut[idx];
}

static inline float fast_cos(float rad)
{
  int idx = ((int)(rad * ((float)SIN_LUT_SIZE / FISH_TWO_PI)) + (SIN_LUT_SIZE / 4)) & (SIN_LUT_SIZE - 1);
  return g_sin_lut[idx];
}

static inline float clampf(float v, float lo, float hi)
{
  if (v < lo)
    return lo;
  if (v > hi)
    return hi;
  return v;
}

static inline bool in_prism_box(int x, int y)
{
  return (x >= PRISM_MIN_X && x <= PRISM_MAX_X && y >= PRISM_MIN_Y && y <= PRISM_MAX_Y);
}

static inline uint16_t pack_be565_u8(int r, int g, int b)
{
  uint16_t le;

  if (r < 0)
    r = 0;
  else if (r > 255)
    r = 255;

  if (g < 0)
    g = 0;
  else if (g > 255)
    g = 255;

  if (b < 0)
    b = 0;
  else if (b > 255)
    b = 255;

  le = (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
  return __builtin_bswap16(le);
}

static inline void set_px_be(uint16_t *fb, int x, int y, uint16_t be_color)
{
  if (!in_prism_box(x, y))
    return;
  fb[y * SCREEN_WIDTH + x] = be_color;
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

  fb[y * SCREEN_WIDTH + x] = pack_be565_u8(r, g, b);
}

static void set_block2(uint16_t *fb, int gx, int gy, int r, int g, int b)
{
  int px = PRISM_MIN_X + gx * 2;
  int py = PRISM_MIN_Y + gy * 2;
  uint16_t col = pack_be565_u8(r, g, b);

  if (gx < 0 || gx >= PIX_GRID_W || gy < 0 || gy >= PIX_GRID_H)
    return;

  set_px_be(fb, px,     py,     col);
  set_px_be(fb, px + 1, py,     col);
  set_px_be(fb, px,     py + 1, col);
  set_px_be(fb, px + 1, py + 1, col);
}

static void add_block2(uint16_t *fb, int gx, int gy, int ar, int ag, int ab)
{
  int px = PRISM_MIN_X + gx * 2;
  int py = PRISM_MIN_Y + gy * 2;

  if (gx < 0 || gx >= PIX_GRID_W || gy < 0 || gy >= PIX_GRID_H)
    return;

  add_px_u8(fb, px,     py,     ar, ag, ab);
  add_px_u8(fb, px + 1, py,     ar, ag, ab);
  add_px_u8(fb, px,     py + 1, ar, ag, ab);
  add_px_u8(fb, px + 1, py + 1, ar, ag, ab);
}

static void draw_bg_staghorn_coral(uint16_t *fb, int rx, int ry, int h,
                                   int r0, int g0, int b0,
                                   int r1, int g1, int b1,
                                   int r2, int g2, int b2)
{
  int y;
  int b_idx;
  static const int k_branch_dx[3] = {-5, 0, 5};
  static const int k_branch_h[3]  = {12, 16, 11};

  for (y = 0; y < 7; y++)
  {
    set_block2(fb, rx - 1, ry - y, r2, g2, b2);
    set_block2(fb, rx,     ry - y, r1, g1, b1);
    set_block2(fb, rx + 1, ry - y, r0, g0, b0);
  }

  for (b_idx = 0; b_idx < 3; b_idx++)
  {
    int bh = (k_branch_h[b_idx] * h) / 16;
    int target_dx = k_branch_dx[b_idx];
    for (y = 0; y < bh; y++)
    {
      float u = (float)y / (float)bh;
      int bx = rx + (int)roundf((float)target_dx * sinf(u * FISH_PI * 0.65f));
      int by = ry - 5 - y;
      set_block2(fb, bx, by, r1, g1, b1);
      if (y < bh - 2)
        set_block2(fb, bx + 1, by, r0, g0, b0);
      if (y > bh - 4 || (y & 1) == 0)
        set_block2(fb, bx - 1, by, r2, g2, b2);
    }
  }
}

static void draw_bg_brain_coral(uint16_t *fb, int cx, int cy, int rx, int ry,
                                int r0, int g0, int b0,
                                int r1, int g1, int b1,
                                int r2, int g2, int b2)
{
  int dx;
  int dy;

  for (dy = -ry; dy <= 1; dy++)
  {
    for (dx = -rx; dx <= rx; dx++)
    {
      float nx = (float)dx / (float)rx;
      float ny = (float)dy / (float)ry;
      float d2 = nx * nx + ny * ny;
      if (d2 > 1.0f)
        continue;

      if (d2 > 0.72f || dy > 0)
        set_block2(fb, cx + dx, cy + dy, r0, g0, b0);
      else if (((dx + dy * 2) & 3) == 0 && dy < -1)
        set_block2(fb, cx + dx, cy + dy, r2, g2, b2);
      else
        set_block2(fb, cx + dx, cy + dy, r1, g1, b1);
    }
  }
}

static void draw_bg_reef_rock(uint16_t *fb, int cx, int base_y, int rx, int ry, bool mossy)
{
  int dx;
  int dy;

  for (dy = -ry; dy <= 2; dy++)
  {
    for (dx = -rx; dx <= rx; dx++)
    {
      float nx = (float)dx / (float)rx;
      float ny = (float)dy / (float)ry;
      float bump = sinf((float)dx * 0.55f) * 0.08f;
      float d2 = nx * nx + ny * ny + bump;
      if (d2 > 1.0f)
        continue;

      if (mossy && dy < -ry + 2 && dx > -rx + 2 && dx < rx - 2)
        set_block2(fb, cx + dx, base_y + dy, 54, 152, 92);
      else if (dy < -ry + 3 && dx < rx / 2)
        set_block2(fb, cx + dx, base_y + dy, 128, 164, 180);
      else if (dx > rx / 3 || dy > 0)
        set_block2(fb, cx + dx, base_y + dy, 48, 74, 96);
      else
        set_block2(fb, cx + dx, base_y + dy, 82, 114, 134);
    }
  }
}

static void draw_bg_starfish(uint16_t *fb, int cx, int cy)
{
  static const int8_t k_arms[5][2] =
  {
    { 0, -3}, { 3, -1}, { 2, 2}, {-2, 2}, {-3, -1}
  };
  int i;

  set_block2(fb, cx, cy, 255, 176, 98);
  for (i = 0; i < 5; i++)
  {
    int ax = k_arms[i][0];
    int ay = k_arms[i][1];
    set_block2(fb, cx + ax / 2, cy + ay / 2, 255, 118, 66);
    set_block2(fb, cx + ax,     cy + ay,     216,  68, 42);
  }
}

static void draw_bg_conch(uint16_t *fb, int cx, int cy)
{
  set_block2(fb, cx - 2, cy,     232, 142,  96);
  set_block2(fb, cx - 1, cy - 1, 255, 204, 152);
  set_block2(fb, cx,     cy - 1, 255, 234, 194);
  set_block2(fb, cx + 1, cy - 1, 244, 176, 128);
  set_block2(fb, cx - 1, cy,     252, 192, 138);
  set_block2(fb, cx,     cy,     224, 138,  92);
  set_block2(fb, cx + 1, cy,     192,  98,  66);
  set_block2(fb, cx + 2, cy,     158,  72,  48);
}

static void draw_bg_small_shell(uint16_t *fb, int cx, int cy)
{
  set_block2(fb, cx - 1, cy - 1, 255, 212, 224);
  set_block2(fb, cx,     cy - 1, 255, 238, 244);
  set_block2(fb, cx + 1, cy - 1, 242, 184, 206);
  set_block2(fb, cx - 1, cy,     214, 132, 164);
  set_block2(fb, cx,     cy,     238, 166, 194);
  set_block2(fb, cx + 1, cy,     196, 112, 146);
}

static void bake_tropical_bg(uint8_t theme_id)
{
  static const SpriteRgb k_water[5] =
  {
    { 46, 198, 224},
    { 28, 152, 204},
    { 20, 112, 174},
    { 15,  80, 142},
    { 11,  54, 108}
  };
  static const uint8_t k_bayer[4] = {0, 2, 3, 1};
  int gx;
  int gy;
  int i;

  (void)theme_id;
  if (g_tank_bg == NULL)
    g_tank_bg = (uint16_t *)heap_caps_malloc(FRAME_BYTES, MALLOC_CAP_SPIRAM);
  if (g_tank_bg == NULL)
    return;

  memset(g_tank_bg, 0, FRAME_BYTES);

  for (gy = 0; gy < PIX_GRID_H; gy++)
  {
    float fy = (float)gy / (float)(PIX_GRID_H - 18) * 4.0f;
    int band = (int)floorf(clampf(fy, 0.0f, 3.99f));
    float frac = clampf(fy - (float)band, 0.0f, 1.0f);

    for (gx = 0; gx < PIX_GRID_W; gx++)
    {
      int dither = k_bayer[((gy & 1) << 1) | (gx & 1)];
      int pick = (frac * 4.0f > (float)dither) ? (band + 1) : band;
      const SpriteRgb *c;

      if (pick > 4)
        pick = 4;
      c = &k_water[pick];
      set_block2(g_tank_bg, gx, gy, c->r, c->g, c->b);
    }
  }

  for (gx = 0; gx < PIX_GRID_W; gx++)
  {
    int wave = (int)roundf(sinf((float)gx * 0.24f) * 1.3f);
    set_block2(g_tank_bg, gx, 0, 146, 246, 248);
    set_block2(g_tank_bg, gx, 1, 98,  228, 240);
    if (wave >= 0)
      set_block2(g_tank_bg, gx, 2, 74, 214, 232);
    if ((gx % 9) < 3)
      set_block2(g_tank_bg, gx, 0, 208, 254, 255);
  }

  for (gy = 2; gy < 82; gy++)
  {
    float fade = 1.0f - (float)gy / 82.0f;
    for (gx = 0; gx < PIX_GRID_W; gx++)
    {
      float skew = (float)gx - (float)gy * 0.48f;
      float r1 = expf(-powf((skew - 14.0f) / 7.0f, 2.0f));
      float r2 = expf(-powf((skew - 46.0f) / 9.0f, 2.0f));
      float r3 = expf(-powf((skew - 78.0f) / 6.5f, 2.0f));
      float beam = (r1 * 0.9f + r2 * 1.0f + r3 * 0.75f) * fade;
      if (beam > 0.16f)
        add_block2(g_tank_bg, gx, gy,
                   (int)(26.0f * beam), (int)(56.0f * beam), (int)(54.0f * beam));
    }
  }

  for (gx = 0; gx < PIX_GRID_W; gx++)
  {
    int far_y = 76 + (int)roundf(sinf((float)gx * 0.085f + 0.5f) * 7.0f +
                                 cosf((float)gx * 0.19f) * 3.5f);
    for (gy = far_y; gy < PIX_GRID_H; gy++)
    {
      if (gy == far_y)
        set_block2(g_tank_bg, gx, gy, 24, 96, 142);
      else
        set_block2(g_tank_bg, gx, gy, 14, 68, 114);
    }
  }

  draw_bg_reef_rock(g_tank_bg, 76, 94, 15, 11, true);
  draw_bg_reef_rock(g_tank_bg, 22, 95, 12, 8,  true);
  draw_bg_reef_rock(g_tank_bg, 52, 95,  8, 5,  false);

  for (gx = 0; gx < PIX_GRID_W; gx++)
  {
    int sand_back = 89 + (int)roundf(sinf((float)gx * 0.07f - 0.8f) * 3.5f);
    for (gy = sand_back; gy < PIX_GRID_H; gy++)
    {
      if (gy == sand_back)
        set_block2(g_tank_bg, gx, gy, 218, 174, 102);
      else
        set_block2(g_tank_bg, gx, gy, 178, 132, 72);
    }
  }

  draw_bg_staghorn_coral(g_tank_bg, 15, 93, 16, 172, 34, 78, 248, 84, 126, 255, 158, 184);
  draw_bg_brain_coral(g_tank_bg, 32, 95, 7, 5, 102, 34, 156, 172, 76, 224, 226, 148, 255);
  draw_bg_staghorn_coral(g_tank_bg, 78, 86, 14, 186, 84, 14, 255, 152, 36, 255, 218, 96);
  draw_bg_staghorn_coral(g_tank_bg, 94, 93, 15, 34, 112, 136, 62, 198, 206, 144, 246, 238);

  for (gx = 0; gx < PIX_GRID_W; gx++)
  {
    int sand_y = 95 + (int)roundf(sinf((float)gx * 0.09f + 1.4f) * 3.2f +
                                  cosf((float)gx * 0.21f) * 1.2f);
    for (gy = sand_y; gy < PIX_GRID_H; gy++)
    {
      int d = gy - sand_y;
      if (d == 0)
        set_block2(g_tank_bg, gx, gy, 252, 226, 148);
      else if (d <= 2)
        set_block2(g_tank_bg, gx, gy, 238, 196, 112);
      else if (d <= 6)
        set_block2(g_tank_bg, gx, gy, 214, 164, 86);
      else
        set_block2(g_tank_bg, gx, gy, 182, 132, 66);

      if (d >= 2 && d <= 5 && (((gx + gy * 3) % 11) == 0))
        set_block2(g_tank_bg, gx, gy, 252, 234, 166);
      else if (d >= 4 && (((gx * 7 + gy * 13) % 19) == 0))
        set_block2(g_tank_bg, gx, gy, 148, 102, 50);
    }
  }

  draw_bg_reef_rock(g_tank_bg, 10, 102, 7, 4, false);
  draw_bg_reef_rock(g_tank_bg, 89, 102, 8, 4, true);
  draw_bg_starfish(g_tank_bg, 38, 101);
  draw_bg_conch(g_tank_bg, 61, 102);
  draw_bg_small_shell(g_tank_bg, 23, 103);
  draw_bg_small_shell(g_tank_bg, 77, 103);

  for (i = 0; i < 14; i++)
  {
    int px = 8 + (i * 11) % (PIX_GRID_W - 16);
    int py = 99 + (i * 5) % 8;
    set_block2(g_tank_bg, px, py, 124, 108, 92);
    set_block2(g_tank_bg, px + 1, py, 164, 148, 126);
  }

  g_bg_baked = true;
}

static void project_3d(float x, float y, float z, float *sx, float *sy, float *scale, float *bright)
{
  float s = TANK_FOCAL / fmaxf(65.0f, TANK_FOCAL + z);
  *sx = TANK_CX + x * s;
  *sy = TANK_CY + y * s;
  *scale = s;
  *bright = clampf(1.10f - (z + 45.0f) * 0.0040f, 0.58f, 1.12f);
}

static void draw_bubble_ring(uint16_t *fb, float cx, float cy, float rad, float bright)
{
  int ir = (int)(rad + 0.5f);
  int icx = (int)(cx + 0.5f);
  int icy = (int)(cy + 0.5f);
  int r_in2;
  int r_out2;
  int x;
  int y;
  int r = (int)(110.0f * bright);
  int g = (int)(220.0f * bright);
  int b = (int)(255.0f * bright);

  if (ir < 2)
    ir = 2;

  r_in2 = (ir - 1) * (ir - 1);
  r_out2 = ir * ir + ir;

  for (y = -ir; y <= ir; y++)
  {
    for (x = -ir; x <= ir; x++)
    {
      int d2 = x * x + y * y;
      if (d2 >= r_in2 && d2 <= r_out2)
        add_px_u8(fb, icx + x, icy + y, r, g, b);
    }
  }
  add_px_u8(fb, icx - ir / 2, icy - ir / 2, 235, 250, 255);
}

static void draw_pixel_seaweed(uint16_t *fb, bool front_layer)
{
  int i;

  for (i = 0; i < SEAWEED_COUNT; i++)
  {
    const SeaweedBlade *b = &k_seaweed[i];
    bool is_front = (b->z < 0.0f);
    float bright;
    int y_step;
    int max_h;

    if (is_front != front_layer)
      continue;

    bright = clampf(1.08f - (b->z + 45.0f) * 0.0052f, 0.48f, 1.10f);
    max_h = (int)b->height;

    for (y_step = 0; y_step < max_h; y_step++)
    {
      float u = (float)y_step / b->height;
      float sway = fast_sin(g_time * 2.1f + b->phase - u * 3.8f) * (6.2f * u * u) +
                   fast_sin(g_time * 1.1f + b->phase * 1.7f - u * 1.9f) * (2.6f * u);
      int cx = (int)(b->root_x + sway + 0.5f);
      int py = PRISM_MAX_Y - 4 - y_step;
      int half_w = (int)(b->base_width * (1.0f - u * 0.72f) + 0.5f);
      int dx;

      if (half_w < 0)
        half_w = 0;

      for (dx = -half_w; dx <= half_w; dx++)
      {
        int cr;
        int cg;
        int cb;
        float tip_lit = 0.78f + 0.28f * u;

        if (dx == -half_w && half_w > 0)
        {
          cr = (int)(110.0f * bright * tip_lit);
          cg = (int)(255.0f * bright * tip_lit);
          cb = (int)(92.0f * bright * tip_lit);
        }
        else if (dx == half_w && half_w > 0)
        {
          cr = (int)(12.0f * bright * tip_lit);
          cg = (int)(145.0f * bright * tip_lit);
          cb = (int)(34.0f * bright * tip_lit);
        }
        else
        {
          cr = (int)(26.0f * bright * tip_lit);
          cg = (int)(226.0f * bright * tip_lit);
          cb = (int)(54.0f * bright * tip_lit);
        }

        set_px_be(fb, cx + dx, py, pack_be565_u8(cr, cg, cb));
      }
    }
  }
}

static void draw_pixel_creature(uint16_t *fb, const SeaCreature *c)
{
  const PixelSprite *sp = c->sprite;
  float cx;
  float cy;
  float pscale;
  float bright;
  float scale;
  float half_w;
  float half_h;
  float ct;
  float st;
  int block_sz;
  uint16_t pal_be[9];
  float col_wag[24];
  int u;
  int v;

  if (c->species_id == FISH_ID_CLAM)
    sp = (c->sub_state == 1) ? &k_sprite_clam_open : &k_sprite_clam_closed;

  project_3d(c->x, c->y, c->z, &cx, &cy, &pscale, &bright);
  scale = c->base_scale * pscale;
  block_sz = (int)(scale + 0.65f);
  if (block_sz < 1)
    block_sz = 1;
  else if (block_sz > 4)
    block_sz = 4;

  half_w = (float)sp->width * 0.5f;
  half_h = (float)sp->height * 0.5f;
  ct = fast_cos(c->tilt);
  st = fast_sin(c->tilt);

  for (u = 1; u <= 8; u++)
  {
    const SpriteRgb *col = &sp->palette[u];
    pal_be[u] = pack_be565_u8((int)((float)col->r * bright),
                              (int)((float)col->g * bright),
                              (int)((float)col->b * bright));
  }

  for (u = 0; u < (int)sp->width && u < 24; u++)
  {
    float tail_f = clampf((half_w * 1.15f - (float)u) / half_w, 0.0f, 1.0f);
    col_wag[u] = fast_sin(c->phase * 2.1f - tail_f * 2.6f) * (1.35f * tail_f * tail_f);
  }

  for (v = 0; v < (int)sp->height; v++)
  {
    const char *row = sp->rows[v];
    float jelly_wave = 0.0f;
    float jelly_pulse = 1.0f;

    if (c->species_id == FISH_ID_JELLYFISH)
    {
      jelly_pulse = 1.0f + 0.14f * fast_sin(c->phase);
      if (v >= 8)
      {
        float tent_t = (float)(v - 7) / 9.0f;
        jelly_wave = fast_sin(c->phase * 1.5f - tent_t * 3.8f) * (1.5f * tent_t);
      }
    }

    for (u = 0; u < (int)sp->width; u++)
    {
      char ch = row[u];
      int idx;
      float lx;
      float ly;
      float rx;
      float ry;
      int px;
      int py;
      int by;
      int bx;

      if (ch == '.')
        continue;

      idx = (int)(ch - '0');
      if (idx <= 0 || idx > 8)
        continue;

      lx = ((float)u - half_w) * c->dir;
      ly = (float)v - half_h;

      if (c->species_id == FISH_ID_JELLYFISH)
      {
        lx = ((float)u - half_w);
        if (v < 8)
        {
          lx *= jelly_pulse;
          ly *= (0.94f + 0.08f * jelly_pulse);
        }
        else
          lx += jelly_wave;
      }
      else if (c->species_id == FISH_ID_TURTLE)
      {
        if (v >= 7)
        {
          float pad = fast_sin(c->phase * 1.3f) * 1.1f;
          lx += pad * 0.4f * c->dir;
          ly += pad * 0.6f;
        }
      }
      else if (c->species_id == FISH_ID_SEAHORSE)
      {
        if (v >= 12)
          lx += fast_sin(c->phase * 1.6f - (float)v * 0.35f) * 0.7f;
      }
      else if (c->species_id == FISH_ID_CRAB || c->species_id == FISH_ID_LOBSTER)
      {
        if (v >= 7)
        {
          float scuttle = fast_sin(c->phase * 3.2f + (float)u * 0.9f) * 0.85f;
          ly += scuttle;
        }
        else if (v <= 2)
          ly += fast_sin(c->phase * 1.8f) * 0.45f;
      }
      else if (c->species_id != FISH_ID_CLAM)
      {
        ly += col_wag[u];
      }

      rx = lx * ct - ly * st;
      ry = lx * st + ly * ct;
      px = (int)(cx + rx * scale);
      py = (int)(cy + ry * scale);

      for (by = 0; by < block_sz; by++)
      {
        for (bx = 0; bx < block_sz; bx++)
          set_px_be(fb, px + bx, py + by, pal_be[idx]);
      }
    }
  }
}

static void spawn_bubble_at(float x, float y, float z)
{
  static int next_idx = 0;
  g_bubbles[next_idx].x = x;
  g_bubbles[next_idx].y = y;
  g_bubbles[next_idx].z = z;
  g_bubbles[next_idx].vy = 13.0f + rand_unit() * 9.0f;
  g_bubbles[next_idx].radius = 2.0f + rand_unit() * 1.4f;
  next_idx = (next_idx + 1) % BUBBLE_COUNT;
}

static void spawn_creature_instance(uint8_t species_id, SeaCreature *out)
{
  const SpeciesTemplate *tpl = &k_templates[species_id];
  float dir = (rand_unit() < 0.5f) ? 1.0f : -1.0f;
  float spd_var = 0.86f + rand_unit() * 0.28f;
  float scl_var = 0.92f + rand_unit() * 0.14f;

  out->species_id = species_id;
  out->style = tpl->style;
  out->sprite = tpl->sprite;
  out->x = -46.0f + rand_unit() * 92.0f;
  out->z = -24.0f + rand_unit() * 54.0f;
  out->base_y = tpl->base_y;
  if (tpl->style == MOVE_SWIM_FREE)
    out->base_y = clampf(tpl->base_y + (rand_unit() - 0.5f) * 26.0f, -52.0f, 44.0f);
  out->y = out->base_y;
  out->base_scale = tpl->base_scale * scl_var;
  out->phase = rand_unit() * FISH_TWO_PI;
  out->speed = tpl->speed * spd_var;
  out->dir = dir;
  out->vx = dir * out->speed * ((tpl->style == MOVE_CLAM_SLOW) ? 1.0f : 0.78f);
  out->vy = (tpl->style == MOVE_SWIM_FREE) ? ((rand_unit() - 0.5f) * 4.0f) : 0.0f;
  out->vz = (tpl->style == MOVE_CLAM_SLOW) ? 0.0f : ((rand_unit() - 0.5f) * 7.0f);
  out->tilt = 0.0f;
  out->state_timer = 2.5f + rand_unit() * 4.5f;
  out->food_timer = 0.0f;
  out->sub_state = 0;
  out->can_eat_food = tpl->can_eat_food;
  out->wants_food = false;
}

static void sync_creatures_to_counts(void)
{
  SeaCreature next_list[FISH_MAX_TOTAL];
  uint8_t next_cnt = 0;
  uint8_t sid;
  int i;

  for (sid = 0; sid < FISH_SPECIES_COUNT; sid++)
  {
    uint8_t want = g_species_counts[sid];
    uint8_t kept = 0;

    for (i = 0; i < (int)g_active_count && kept < want && next_cnt < FISH_MAX_TOTAL; i++)
    {
      if (g_creatures[i].species_id == sid)
      {
        next_list[next_cnt++] = g_creatures[i];
        kept++;
      }
    }

    while (kept < want && next_cnt < FISH_MAX_TOTAL)
    {
      spawn_creature_instance(sid, &next_list[next_cnt++]);
      kept++;
    }
  }

  for (i = 0; i < (int)next_cnt; i++)
    g_creatures[i] = next_list[i];
  g_active_count = next_cnt;
}

static void init_tank_entities(void)
{
  int i;

  init_sin_lut();
  g_active_count = 0;
  sync_creatures_to_counts();

  for (i = 0; i < BUBBLE_COUNT; i++)
  {
    g_bubbles[i].x = -76.0f + rand_unit() * 152.0f;
    g_bubbles[i].y = -74.0f + rand_unit() * 152.0f;
    g_bubbles[i].z = -34.0f + rand_unit() * 82.0f;
    g_bubbles[i].vy = 11.0f + rand_unit() * 13.0f;
    g_bubbles[i].radius = 2.0f + rand_unit() * 2.0f;
    g_bubbles[i].phase = rand_unit() * FISH_TWO_PI;
  }

  for (i = 0; i < MAX_FOOD; i++)
  {
    g_food[i].active = false;
    g_food[i].on_bottom = false;
    g_food[i].bottom_timer = 0.0f;
  }

  for (i = 0; i < MAX_SPARKLES; i++)
    g_sparkles[i].life = 0.0f;

  g_initialized = true;
}

static void spawn_feed_burst(float sx, float sy)
{
  int spawned = 0;
  int i;

  for (i = 0; i < MAX_SPARKLES && spawned < 12; i++)
  {
    if (g_sparkles[i].life <= 0.0f)
    {
      float a = ((float)spawned / 12.0f) * FISH_TWO_PI + (rand_unit() - 0.5f) * 0.35f;
      float spd = 28.0f + rand_unit() * 34.0f;
      g_sparkles[i].x = sx;
      g_sparkles[i].y = sy;
      g_sparkles[i].vx = fast_cos(a) * spd;
      g_sparkles[i].vy = fast_sin(a) * spd;
      g_sparkles[i].life = 0.65f;
      g_sparkles[i].color_id = (uint8_t)(spawned % 3);
      spawned++;
    }
  }
}

uint8_t scene_fish_tank_get_total_count(void)
{
  uint8_t total = 0;
  int i;

  for (i = 0; i < FISH_SPECIES_COUNT; i++)
    total = (uint8_t)(total + g_species_counts[i]);
  return total;
}

void scene_fish_tank_set_species_count(uint8_t species_id, uint8_t count)
{
  uint8_t other_total = 0;
  int i;

  if (species_id >= FISH_SPECIES_COUNT)
    return;

  if (count > FISH_MAX_PER_SPECIES)
    count = FISH_MAX_PER_SPECIES;

  for (i = 0; i < FISH_SPECIES_COUNT; i++)
  {
    if (i != (int)species_id)
      other_total = (uint8_t)(other_total + g_species_counts[i]);
  }

  if ((uint8_t)(other_total + count) > FISH_MAX_TOTAL)
    count = (other_total < FISH_MAX_TOTAL) ? (uint8_t)(FISH_MAX_TOTAL - other_total) : 0;

  g_species_counts[species_id] = count;
  if (g_initialized)
    sync_creatures_to_counts();
}

uint8_t scene_fish_tank_get_species_count(uint8_t species_id)
{
  if (species_id >= FISH_SPECIES_COUNT)
    return 0;
  return g_species_counts[species_id];
}

void scene_fish_tank_set_all_counts(const uint8_t counts[FISH_SPECIES_COUNT])
{
  uint8_t total = 0;
  int i;

  if (counts == NULL)
    return;

  for (i = 0; i < FISH_SPECIES_COUNT; i++)
  {
    uint8_t c = counts[i];
    if (c > FISH_MAX_PER_SPECIES)
      c = FISH_MAX_PER_SPECIES;
    if ((uint8_t)(total + c) > FISH_MAX_TOTAL)
      c = (total < FISH_MAX_TOTAL) ? (uint8_t)(FISH_MAX_TOTAL - total) : 0;
    g_species_counts[i] = c;
    total = (uint8_t)(total + c);
  }

  if (g_initialized)
    sync_creatures_to_counts();
}

void scene_fish_tank_clear_all(void)
{
  int i;

  for (i = 0; i < FISH_SPECIES_COUNT; i++)
    g_species_counts[i] = 0;

  if (g_initialized)
    sync_creatures_to_counts();
}

void scene_fish_tank_reset_default_counts(void)
{
  int i;

  for (i = 0; i < FISH_SPECIES_COUNT; i++)
    g_species_counts[i] = 1;

  if (g_initialized)
    sync_creatures_to_counts();
}

void scene_fish_tank_set_species_mask(uint32_t mask)
{
  uint8_t counts[FISH_SPECIES_COUNT];
  int i;

  for (i = 0; i < FISH_SPECIES_COUNT; i++)
    counts[i] = ((mask & (1U << i)) != 0U) ? 1U : 0U;

  scene_fish_tank_set_all_counts(counts);
}

uint32_t scene_fish_tank_get_species_mask(void)
{
  uint32_t mask = 0;
  int i;

  for (i = 0; i < FISH_SPECIES_COUNT; i++)
  {
    if (g_species_counts[i] > 0)
      mask |= (1U << i);
  }
  return mask;
}

void scene_fish_tank_set_bg_theme(uint8_t theme_id)
{
  if (g_bg_theme != theme_id)
  {
    g_bg_theme = theme_id;
    g_bg_baked = false;
    bake_tropical_bg(g_bg_theme);
  }
}

uint8_t scene_fish_tank_get_bg_theme(void)
{
  return g_bg_theme;
}

void scene_fish_tank_enter(void)
{
  display_set_mirror(TFT_DEFAULT_MIRROR != 0);
  if (!g_initialized)
    init_tank_entities();
  if (!g_bg_baked)
    bake_tropical_bg(g_bg_theme);
}

static void select_random_hungry_creatures(uint8_t amount)
{
  int eligible[FISH_MAX_TOTAL];
  int eligible_cnt = 0;
  int want_cnt;
  int i;

  for (i = 0; i < (int)g_active_count; i++)
  {
    if (!g_creatures[i].can_eat_food)
      continue;
    eligible[eligible_cnt++] = i;
  }

  if (eligible_cnt <= 0)
    return;

  for (i = eligible_cnt - 1; i > 0; i--)
  {
    int j = (int)(rand_unit() * (float)(i + 1));
    int tmp;
    if (j > i)
      j = i;
    tmp = eligible[i];
    eligible[i] = eligible[j];
    eligible[j] = tmp;
  }

  want_cnt = 1 + (int)(rand_unit() * (float)(amount + 1));
  if (want_cnt > 3)
    want_cnt = 3;
  if (want_cnt > eligible_cnt)
    want_cnt = eligible_cnt;

  for (i = 0; i < want_cnt; i++)
  {
    int idx = eligible[i];
    g_creatures[idx].wants_food = true;
    g_creatures[idx].food_timer = 7.0f + rand_unit() * 4.5f;
  }
}

void scene_fish_tank_feed(uint8_t amount)
{
  AppState *state = app_state_get();
  int to_drop = (int)amount * 2;
  int i;

  state->feed_count += amount;

  for (i = 0; i < MAX_FOOD && to_drop > 0; i++)
  {
    if (!g_food[i].active)
    {
      g_food[i].x = -46.0f + rand_unit() * 92.0f;
      g_food[i].y = -72.0f - rand_unit() * 10.0f;
      g_food[i].z = -20.0f + rand_unit() * 44.0f;
      g_food[i].phase = rand_unit() * FISH_TWO_PI;
      g_food[i].bottom_timer = 0.0f;
      g_food[i].on_bottom = false;
      g_food[i].active = true;
      to_drop--;
    }
  }

  select_random_hungry_creatures(amount);
}

static void update_single_creature(SeaCreature *c, int idx, float dt)
{
  int target_food = -1;
  float best_d2 = 9500.0f;
  int f;

  c->phase += dt * ((c->style == MOVE_JELLY) ? 2.4f : 3.2f);
  if (c->phase > 62.83185f)
    c->phase -= 62.83185f;

  if (c->style == MOVE_CLAM_SLOW)
  {
    c->state_timer -= dt;
    if (c->state_timer <= 0.0f)
    {
      c->sub_state = (c->sub_state == 0) ? 1 : 0;
      if (c->sub_state == 1)
      {
        c->state_timer = 2.8f + rand_unit() * 2.0f;
        spawn_bubble_at(c->x, c->y - 8.0f, c->z);
      }
      else
        c->state_timer = 4.0f + rand_unit() * 3.5f;
    }

    if (c->sub_state == 0)
      c->x += c->vx * dt;

    if (c->x > 54.0f)
    {
      c->x = 54.0f;
      c->vx = -0.6f;
    }
    else if (c->x < -54.0f)
    {
      c->x = -54.0f;
      c->vx = 0.6f;
    }
    c->y = c->base_y;
    c->tilt = 0.0f;
    return;
  }

  if (c->wants_food)
  {
    c->food_timer -= dt;
    if (c->food_timer <= 0.0f)
      c->wants_food = false;
  }

  if (c->can_eat_food && c->wants_food)
  {
    for (f = 0; f < MAX_FOOD; f++)
    {
      float dx;
      float dy;
      float dz;
      float d2;
      if (!g_food[f].active)
        continue;
      if (c->style == MOVE_WALK_SWIM && g_food[f].y < 8.0f)
        continue;
      dx = g_food[f].x - c->x;
      dy = g_food[f].y - c->y;
      dz = g_food[f].z - c->z;
      d2 = dx * dx + dy * dy + dz * dz;
      if (d2 < best_d2)
      {
        best_d2 = d2;
        target_food = f;
      }
    }
  }

  if (c->style == MOVE_WALK_SWIM)
  {
    c->state_timer -= dt;
    if (target_food >= 0 && g_food[target_food].y > 10.0f)
    {
      c->sub_state = 1;
      c->state_timer = 3.5f;
    }
    else if (c->state_timer <= 0.0f)
    {
      if (c->sub_state == 0)
      {
        c->sub_state = 1;
        c->state_timer = 3.2f + rand_unit() * 2.8f;
        c->vy = -14.0f - rand_unit() * 6.0f;
      }
      else
      {
        c->sub_state = 0;
        c->state_timer = 5.0f + rand_unit() * 4.5f;
      }
    }

    if (c->sub_state == 0)
    {
      float floor_y = c->base_y + fast_sin(c->x * 0.05f) * 3.0f;
      c->vy += ((floor_y - c->y) * 3.5f - c->vy) * clampf(dt * 4.0f, 0.0f, 1.0f);
      if (fabsf(c->vx) < 7.0f)
        c->vx = (c->dir >= 0.0f) ? 10.0f : -10.0f;
      c->vz *= (1.0f - clampf(dt * 2.0f, 0.0f, 1.0f));
      c->tilt *= (1.0f - clampf(dt * 5.0f, 0.0f, 1.0f));
    }
    else if (target_food >= 0)
    {
      float dx = g_food[target_food].x - c->x;
      float dy = g_food[target_food].y - c->y;
      float dz = g_food[target_food].z - c->z;
      float dist = sqrtf(dx * dx + dy * dy + dz * dz);
      if (dx * dx + dy * dy < 256.0f && fabsf(dz) < 22.0f)
      {
        float sx;
        float sy;
        float sc;
        float br;
        project_3d(g_food[target_food].x, g_food[target_food].y, g_food[target_food].z, &sx, &sy, &sc, &br);
        spawn_feed_burst(sx, sy);
        g_food[target_food].active = false;
        g_food[target_food].on_bottom = false;
        c->wants_food = false;
      }
      else
      {
        c->vx += ((dx / dist) * c->speed * 1.3f - c->vx) * clampf(dt * 3.2f, 0.0f, 1.0f);
        c->vy += ((dy / dist) * c->speed * 1.3f - c->vy) * clampf(dt * 3.2f, 0.0f, 1.0f);
        c->vz += ((dz / dist) * c->speed * 1.3f - c->vz) * clampf(dt * 3.2f, 0.0f, 1.0f);
      }
    }
    else
    {
      float hover_y = 32.0f + fast_sin(g_time * 1.1f + (float)idx) * 14.0f;
      c->vy += ((hover_y - c->y) * 1.2f - c->vy) * clampf(dt * 2.2f, 0.0f, 1.0f);
    }
  }
  else if (target_food >= 0)
  {
    float dx = g_food[target_food].x - c->x;
    float dy = g_food[target_food].y - c->y;
    float dz = g_food[target_food].z - c->z;
    float dist = sqrtf(dx * dx + dy * dy + dz * dz);

    if (dx * dx + dy * dy < 256.0f && fabsf(dz) < 22.0f)
    {
      float sx;
      float sy;
      float sc;
      float br;
      project_3d(g_food[target_food].x, g_food[target_food].y, g_food[target_food].z, &sx, &sy, &sc, &br);
      spawn_feed_burst(sx, sy);
      g_food[target_food].active = false;
      g_food[target_food].on_bottom = false;
      c->wants_food = false;
    }
    else
    {
      float chase = c->speed * 1.45f;
      c->vx += ((dx / dist) * chase - c->vx) * clampf(dt * 3.5f, 0.0f, 1.0f);
      c->vy += ((dy / dist) * chase - c->vy) * clampf(dt * 3.5f, 0.0f, 1.0f);
      c->vz += ((dz / dist) * chase - c->vz) * clampf(dt * 3.5f, 0.0f, 1.0f);
    }
  }
  else if (c->style == MOVE_JELLY)
  {
    c->vy = -fast_sin(c->phase) * 8.0f;
    c->vx = fast_cos(g_time * 0.45f + 1.0f) * 4.5f;
    c->vz = fast_sin(g_time * 0.35f) * 3.5f;
  }
  else if (c->style == MOVE_SEAHORSE)
  {
    float bob_y = c->base_y + fast_sin(g_time * 1.4f + 0.6f) * 12.0f;
    c->vy += ((bob_y - c->y) * 1.2f - c->vy) * clampf(dt * 2.5f, 0.0f, 1.0f);
    c->vz = fast_sin(g_time * 0.4f + 2.0f) * 2.5f;
  }
  else
  {
    float target_y = c->base_y + fast_sin(g_time * 0.72f + (float)idx * 1.5f) * 14.0f;
    c->vy += ((target_y - c->y) * 0.8f - c->vy) * clampf(dt * 2.0f, 0.0f, 1.0f);
  }

  c->x += c->vx * dt;
  c->y += c->vy * dt;
  c->z += c->vz * dt;

  if (c->x > 58.0f)
  {
    c->x = 58.0f;
    c->vx = -fabsf(c->vx);
  }
  else if (c->x < -58.0f)
  {
    c->x = -58.0f;
    c->vx = fabsf(c->vx);
  }

  if (c->style == MOVE_WALK_SWIM)
  {
    if (c->y > c->base_y + 4.0f)
    {
      c->y = c->base_y + 4.0f;
      c->vy = 0.0f;
    }
    else if (c->y < 6.0f)
    {
      c->y = 6.0f;
      c->vy = fabsf(c->vy) * 0.4f;
    }
  }
  else
  {
    if (c->y > 54.0f)
    {
      c->y = 54.0f;
      c->vy = -fabsf(c->vy) * 0.5f;
    }
    else if (c->y < -62.0f)
    {
      c->y = -62.0f;
      c->vy = fabsf(c->vy) * 0.5f;
    }
  }

  if (c->z > 40.0f)
  {
    c->z = 40.0f;
    c->vz = -fabsf(c->vz);
  }
  else if (c->z < -30.0f)
  {
    c->z = -30.0f;
    c->vz = fabsf(c->vz);
  }

  if (fabsf(c->vx) > 1.5f)
    c->dir = (c->vx >= 0.0f) ? 1.0f : -1.0f;

  if (c->style == MOVE_JELLY || c->style == MOVE_SEAHORSE)
    c->tilt = clampf(c->vx * 0.018f, -0.15f, 0.15f);
  else if (c->style == MOVE_WALK_SWIM && c->sub_state == 0)
    c->tilt = 0.0f;
  else
    c->tilt = clampf(c->vy / fmaxf(12.0f, fabsf(c->vx) + 14.0f), -0.35f, 0.35f);
}

void scene_fish_tank_update(float dt)
{
  int i;

  g_time += dt;
  if (g_time > 6283.185f)
    g_time -= 6283.185f;

  for (i = 0; i < BUBBLE_COUNT; i++)
  {
    g_bubbles[i].y -= g_bubbles[i].vy * dt;
    g_bubbles[i].x += fast_sin(g_time * 2.2f + g_bubbles[i].phase) * 4.5f * dt;
    if (g_bubbles[i].y < -82.0f)
    {
      g_bubbles[i].y = 82.0f;
      g_bubbles[i].x = -76.0f + rand_unit() * 152.0f;
      g_bubbles[i].z = -34.0f + rand_unit() * 82.0f;
    }
  }

  for (i = 0; i < MAX_FOOD; i++)
  {
    if (!g_food[i].active)
      continue;
    if (!g_food[i].on_bottom)
    {
      g_food[i].y += 15.0f * dt;
      g_food[i].x += fast_sin(g_time * 2.5f + g_food[i].phase) * 3.8f * dt;
      if (g_food[i].y >= 80.0f)
      {
        g_food[i].y = 80.0f;
        g_food[i].on_bottom = true;
        g_food[i].bottom_timer = 3.0f;
      }
    }
    else
    {
      g_food[i].bottom_timer -= dt;
      if (g_food[i].bottom_timer <= 0.0f)
      {
        g_food[i].active = false;
        g_food[i].on_bottom = false;
      }
    }
  }

  for (i = 0; i < MAX_SPARKLES; i++)
  {
    if (g_sparkles[i].life <= 0.0f)
      continue;
    g_sparkles[i].x += g_sparkles[i].vx * dt;
    g_sparkles[i].y += g_sparkles[i].vy * dt;
    g_sparkles[i].life -= dt;
  }

  for (i = 0; i < (int)g_active_count; i++)
    update_single_creature(&g_creatures[i], i, dt);
}

static void draw_food_pellet(uint16_t *fb, int cx, int cy, float br)
{
  uint16_t c_out = pack_be565_u8((int)(138 * br), (int)(62 * br),  (int)(10 * br));
  uint16_t c_mid = pack_be565_u8((int)(248 * br), (int)(172 * br), (int)(32 * br));
  uint16_t c_hi  = pack_be565_u8((int)(255 * br), (int)(244 * br), (int)(156 * br));
  int dx;
  int dy;

  for (dy = -3; dy <= 3; dy++)
  {
    for (dx = -3; dx <= 3; dx++)
    {
      int d2 = dx * dx + dy * dy;
      if (d2 > 10)
        continue;
      if (d2 >= 8)
        set_px_be(fb, cx + dx, cy + dy, c_out);
      else if (dx <= 0 && dy <= 0 && d2 <= 2)
        set_px_be(fb, cx + dx, cy + dy, c_hi);
      else
        set_px_be(fb, cx + dx, cy + dy, c_mid);
    }
  }
}

void scene_fish_tank_render(void)
{
  uint16_t *fb = display_get_framebuffer();
  int order[FISH_MAX_TOTAL];
  int i;
  int j;

  if (fb == NULL)
    return;

  if (g_tank_bg != NULL)
    memcpy(fb, g_tank_bg, FRAME_BYTES);
  else
    display_clear(COLOR_BLACK);

  for (i = 0; i < 8; i++)
  {
    int gx = (int)fmodf((float)i * 14.0f + g_time * 6.5f, (float)PIX_GRID_W);
    add_block2(fb, gx, 0, 48, 62, 58);
    add_block2(fb, (gx + 1) % PIX_GRID_W, 1, 28, 44, 46);
  }

  for (i = 0; i < BUBBLE_COUNT; i++)
  {
    float sx;
    float sy;
    float sc;
    float br;
    if (g_bubbles[i].z <= 8.0f)
      continue;
    project_3d(g_bubbles[i].x, g_bubbles[i].y, g_bubbles[i].z, &sx, &sy, &sc, &br);
    draw_bubble_ring(fb, sx, sy, g_bubbles[i].radius * sc, br);
  }

  draw_pixel_seaweed(fb, false);

  for (i = 0; i < (int)g_active_count; i++)
    order[i] = i;

  for (i = 0; i < (int)g_active_count - 1; i++)
  {
    for (j = i + 1; j < (int)g_active_count; j++)
    {
      if (g_creatures[order[j]].z > g_creatures[order[i]].z)
      {
        int tmp = order[i];
        order[i] = order[j];
        order[j] = tmp;
      }
    }
  }

  for (i = 0; i < (int)g_active_count; i++)
    draw_pixel_creature(fb, &g_creatures[order[i]]);

  for (i = 0; i < MAX_FOOD; i++)
  {
    float sx;
    float sy;
    float sc;
    float br;
    if (!g_food[i].active)
      continue;
    project_3d(g_food[i].x, g_food[i].y, g_food[i].z, &sx, &sy, &sc, &br);
    draw_food_pellet(fb, (int)(sx + 0.5f), (int)(sy + 0.5f), br);
  }

  for (i = 0; i < MAX_SPARKLES; i++)
  {
    float k;
    int px;
    int py;
    int cr;
    int cg;
    int cb;
    uint16_t core;
    if (g_sparkles[i].life <= 0.0f)
      continue;
    k = g_sparkles[i].life / 0.65f;
    px = (int)(g_sparkles[i].x + 0.5f);
    py = (int)(g_sparkles[i].y + 0.5f);

    if (g_sparkles[i].color_id == 0)
    {
      cr = 255;
      cg = 248;
      cb = 165;
    }
    else if (g_sparkles[i].color_id == 1)
    {
      cr = 255;
      cg = 186;
      cb = 52;
    }
    else
    {
      cr = 185;
      cg = 250;
      cb = 255;
    }

    core = pack_be565_u8((int)(cr * k), (int)(cg * k), (int)(cb * k));
    set_px_be(fb, px, py, core);
    if (k > 0.35f)
    {
      set_px_be(fb, px + 1, py, core);
      set_px_be(fb, px, py + 1, core);
      set_px_be(fb, px + 1, py + 1, core);
    }
    if (k > 0.60f)
    {
      add_px_u8(fb, px - 1, py,     (int)(cr * k * 0.6f), (int)(cg * k * 0.6f), (int)(cb * k * 0.6f));
      add_px_u8(fb, px + 2, py,     (int)(cr * k * 0.6f), (int)(cg * k * 0.6f), (int)(cb * k * 0.6f));
      add_px_u8(fb, px,     py - 1, (int)(cr * k * 0.6f), (int)(cg * k * 0.6f), (int)(cb * k * 0.6f));
      add_px_u8(fb, px,     py + 2, (int)(cr * k * 0.6f), (int)(cg * k * 0.6f), (int)(cb * k * 0.6f));
    }
  }

  draw_pixel_seaweed(fb, true);

  for (i = 0; i < BUBBLE_COUNT; i++)
  {
    float sx;
    float sy;
    float sc;
    float br;
    if (g_bubbles[i].z > 8.0f)
      continue;
    project_3d(g_bubbles[i].x, g_bubbles[i].y, g_bubbles[i].z, &sx, &sy, &sc, &br);
    draw_bubble_ring(fb, sx, sy, g_bubbles[i].radius * sc, br);
  }
}
