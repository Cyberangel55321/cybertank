#include "drivers/display_driver.h"

#include <LovyanGFX.hpp>
#include "board_config.h"

static lgfx::LGFX_Device g_lcd;
static lgfx::Bus_SPI g_bus;
static lgfx::Panel_ST7789 g_panel;
static lgfx::Light_PWM g_light;
static lgfx::LGFX_Sprite g_canvas(&g_lcd);
static bool g_mirror_enabled = false;

static void init_spi_bus(void)
{
  lgfx::Bus_SPI::config_t cfg = g_bus.config();
  cfg.spi_host = TFT_SPI_HOST;
  cfg.spi_mode = TFT_SPI_MODE;
  cfg.freq_write = TFT_SPI_FREQ_WRITE;
  cfg.freq_read = TFT_SPI_FREQ_READ;
  cfg.spi_3wire = false;
  cfg.use_lock = true;
  cfg.dma_channel = TFT_SPI_DMA_CHANNEL;
  cfg.pin_sclk = PIN_TFT_SCK;
  cfg.pin_mosi = PIN_TFT_MOSI;
  cfg.pin_miso = PIN_TFT_MISO;
  cfg.pin_dc = PIN_TFT_DC;
  g_bus.config(cfg);
  g_panel.setBus(&g_bus);
}

static void init_st7789_panel(void)
{
  lgfx::Panel_Device::config_t cfg = g_panel.config();
  cfg.pin_cs = PIN_TFT_CS;
  cfg.pin_rst = PIN_TFT_RST;
  cfg.pin_busy = -1;
  cfg.panel_width = SCREEN_WIDTH;
  cfg.panel_height = SCREEN_HEIGHT;
  cfg.memory_width = TFT_MEMORY_WIDTH;
  cfg.memory_height = TFT_MEMORY_HEIGHT;
  cfg.offset_x = TFT_OFFSET_X;
  cfg.offset_y = TFT_OFFSET_Y;
  cfg.offset_rotation = 0;
  cfg.readable = false;
  cfg.invert = (TFT_INVERT_COLORS != 0);
  cfg.rgb_order = (TFT_RGB_ORDER != 0);
  cfg.dlen_16bit = false;
  cfg.bus_shared = false;
  g_panel.config(cfg);
}

static void init_backlight_pwm(void)
{
  lgfx::Light_PWM::config_t cfg = g_light.config();
  cfg.pin_bl = PIN_TFT_BLK;
  cfg.invert = (TFT_BL_INVERT != 0);
  cfg.freq = TFT_BL_PWM_FREQ;
  cfg.pwm_channel = TFT_BL_PWM_CHANNEL;
  g_light.config(cfg);
  g_panel.setLight(&g_light);
}

static bool init_canvas_buffer(void)
{
  g_canvas.setColorDepth(16);
  g_canvas.setPsram(false);
  if (g_canvas.createSprite(SCREEN_WIDTH, SCREEN_HEIGHT) != NULL)
    return true;

  g_canvas.setPsram(true);
  return (g_canvas.createSprite(SCREEN_WIDTH, SCREEN_HEIGHT) != NULL);
}

bool display_init(void)
{
  init_spi_bus();
  init_st7789_panel();
  init_backlight_pwm();
  g_lcd.setPanel(&g_panel);

  if (!g_lcd.init())
    return false;

  g_lcd.setColorDepth(16);
  g_lcd.setBrightness(TFT_BL_DEFAULT_BRIGHTNESS);
  display_set_mirror(TFT_DEFAULT_MIRROR != 0);

  if (!init_canvas_buffer())
    return false;

  display_clear(COLOR_BLACK);
  display_flush();
  return true;
}

void display_set_brightness(uint8_t level)
{
  g_lcd.setBrightness(level);
}

void display_set_mirror(bool enable)
{
  uint8_t rot = (uint8_t)(TFT_DEFAULT_ROTATION & 3);
  g_mirror_enabled = enable;
  if (enable)
    rot = (uint8_t)(rot + 4);
  g_lcd.setRotation(rot);
}

bool display_get_mirror(void)
{
  return g_mirror_enabled;
}

uint16_t display_rgb565(uint8_t r, uint8_t g, uint8_t b)
{
  return (uint16_t)(((r & 0xF8U) << 8) | ((g & 0xFCU) << 3) | (b >> 3));
}

void display_clear(uint16_t color565)
{
  g_canvas.fillScreen(color565);
}

void display_draw_pixel(int x, int y, uint16_t color565)
{
  if (x < 0 || x >= SCREEN_WIDTH || y < 0 || y >= SCREEN_HEIGHT)
    return;
  g_canvas.drawPixel(x, y, color565);
}

void display_fill_rect(int x, int y, int w, int h, uint16_t color565)
{
  g_canvas.fillRect(x, y, w, h, color565);
}

void display_fill_round_rect(int x, int y, int w, int h, int r, uint16_t color565)
{
  g_canvas.fillRoundRect(x, y, w, h, r, color565);
}

void display_draw_round_rect(int x, int y, int w, int h, int r, uint16_t color565)
{
  g_canvas.drawRoundRect(x, y, w, h, r, color565);
}

void display_fill_circle(int x, int y, int r, uint16_t color565)
{
  g_canvas.fillCircle(x, y, r, color565);
}

void display_fill_triangle(int x0, int y0, int x1, int y1, int x2, int y2, uint16_t color565)
{
  g_canvas.fillTriangle(x0, y0, x1, y1, x2, y2, color565);
}

void display_draw_line(int x0, int y0, int x1, int y1, uint16_t color565)
{
  g_canvas.drawLine(x0, y0, x1, y1, color565);
}

void display_draw_safe_area(uint16_t border_color565)
{
  const int m = PRISM_SAFE_MARGIN_PX;
  const int safe_w = SCREEN_WIDTH - m * 2;
  const int safe_h = SCREEN_HEIGHT - m * 2;

  g_canvas.drawRect(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, COLOR_BLUE);
  g_canvas.drawRect(m, m, safe_w, safe_h, border_color565);
  g_canvas.drawRect(m + 1, m + 1, safe_w - 2, safe_h - 2, border_color565);

  g_canvas.setTextDatum(lgfx::top_center);
  g_canvas.setTextSize(2);
  g_canvas.setTextColor(COLOR_YELLOW, COLOR_BLACK);
  g_canvas.drawString("UP ^", SCREEN_WIDTH / 2, m + 6);
}

void display_draw_centered_text(const char *line1,
                                const char *line2,
                                uint16_t text_color565,
                                uint16_t bg_color565)
{
  g_canvas.setTextDatum(lgfx::middle_center);
  g_canvas.setTextColor(text_color565, bg_color565);
  g_canvas.setTextSize(2);
  g_canvas.drawString(line1, SCREEN_WIDTH / 2, SCREEN_HEIGHT / 2 - 14);
  if (line2 != NULL && line2[0] != '\0')
    g_canvas.drawString(line2, SCREEN_WIDTH / 2, SCREEN_HEIGHT / 2 + 16);
}

void display_draw_small_text(int x, int y, const char *text, uint16_t text_color565)
{
  g_canvas.setFont(&fonts::Font0);
  g_canvas.setTextDatum(lgfx::top_left);
  g_canvas.setTextColor(text_color565);
  g_canvas.setTextSize(1);
  g_canvas.drawString(text, x, y);
}

void display_draw_utf8_text(int x,
                            int y,
                            const char *utf8,
                            uint16_t text_color565,
                            int clip_x,
                            int clip_y,
                            int clip_w,
                            int clip_h)
{
  if (utf8 == NULL || utf8[0] == '\0')
    return;

  if (clip_w > 0 && clip_h > 0)
    g_canvas.setClipRect(clip_x, clip_y, clip_w, clip_h);
  else
    g_canvas.clearClipRect();

  g_canvas.setFont(&fonts::efontCN_16);
  g_canvas.setTextDatum(lgfx::top_left);
  g_canvas.setTextColor(text_color565);
  g_canvas.setTextSize(1);
  g_canvas.drawString(utf8, x, y);
  g_canvas.clearClipRect();
}

int display_measure_utf8_width(const char *utf8)
{
  if (utf8 == NULL || utf8[0] == '\0')
    return 0;

  g_canvas.setFont(&fonts::efontCN_16);
  g_canvas.setTextSize(1);
  return (int)g_canvas.textWidth(utf8);
}

void display_flush(void)
{
  g_lcd.startWrite();
  g_canvas.pushSprite(0, 0);
  g_lcd.endWrite();
}

uint16_t *display_get_framebuffer(void)
{
  return (uint16_t *)g_canvas.getBuffer();
}

void display_enter_direct_mode(void)
{
  g_canvas.deleteSprite();
}

bool display_exit_direct_mode(void)
{
  if (g_canvas.getBuffer() != NULL)
    return true;
  return init_canvas_buffer();
}

static void draw_lcd_centered_utf8(int y, const char *text, uint16_t col)
{
  int safe_l = PRISM_SAFE_MARGIN_PX;
  int safe_size = SCREEN_WIDTH - PRISM_SAFE_MARGIN_PX * 2;
  int w;
  int x;

  if (text == NULL || text[0] == '\0')
    return;

  g_lcd.setFont(&fonts::efontCN_16);
  g_lcd.setTextSize(1);
  w = (int)g_lcd.textWidth(text);
  x = safe_l + (safe_size - w) / 2;
  if (x < safe_l + 4)
    x = safe_l + 4;

  g_lcd.setClipRect(safe_l + 2, y - 2, safe_size - 4, 22);
  g_lcd.setTextDatum(lgfx::top_left);
  g_lcd.setTextColor(col, COLOR_BLACK);
  g_lcd.drawString(text, x, y);
  g_lcd.clearClipRect();
}

void display_draw_ota_direct(uint8_t percent,
                             const char *title,
                             const char *sub,
                             const char *ver,
                             uint8_t tone)
{
  int safe_l = PRISM_SAFE_MARGIN_PX;
  int safe_t = PRISM_SAFE_MARGIN_PX;
  int safe_size = SCREEN_WIDTH - PRISM_SAFE_MARGIN_PX * 2;
  uint16_t accent = display_rgb565(56, 189, 248);
  uint16_t ok_col = display_rgb565(45, 212, 191);
  uint16_t err_col = display_rgb565(251, 113, 133);
  uint16_t dim = display_rgb565(28, 46, 68);
  uint16_t track = display_rgb565(20, 30, 44);
  uint16_t white = display_rgb565(242, 248, 255);
  uint16_t muted = display_rgb565(132, 154, 180);
  uint16_t bar_col = accent;
  int bar_x = safe_l + 24;
  int bar_y = 116;
  int bar_w = safe_size - 48;
  int bar_h = 14;
  int fill_w;

  if (tone == 1)
    bar_col = ok_col;
  else if (tone == 2)
    bar_col = err_col;

  g_lcd.startWrite();
  g_lcd.fillScreen(COLOR_BLACK);
  g_lcd.drawRoundRect(safe_l + 4, safe_t + 4, safe_size - 8, safe_size - 8, 12, dim);

  draw_lcd_centered_utf8(82, title, white);

  g_lcd.fillRoundRect(bar_x, bar_y, bar_w, bar_h, 7, track);
  g_lcd.drawRoundRect(bar_x, bar_y, bar_w, bar_h, 7, dim);
  fill_w = (int)((uint32_t)(bar_w - 4) * (uint32_t)percent / 100U);
  if (fill_w < 6 && percent > 0)
    fill_w = 6;
  if (fill_w > 0)
    g_lcd.fillRoundRect(bar_x + 2, bar_y + 2, fill_w, bar_h - 4, 5, bar_col);

  draw_lcd_centered_utf8(146, sub, (tone == 2) ? err_col : accent);
  draw_lcd_centered_utf8(184, ver, muted);
  g_lcd.endWrite();
}
