#ifndef DISPLAY_DRIVER_H
#define DISPLAY_DRIVER_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define COLOR_BLACK   0x0000U
#define COLOR_WHITE   0xFFFFU
#define COLOR_RED     0xF800U
#define COLOR_GREEN   0x07E0U
#define COLOR_BLUE    0x001FU
#define COLOR_CYAN    0x07FFU
#define COLOR_YELLOW  0xFFE0U

bool display_init(void);
void display_set_brightness(uint8_t level);
void display_set_mirror(bool enable);
bool display_get_mirror(void);

uint16_t display_rgb565(uint8_t r, uint8_t g, uint8_t b);
void display_clear(uint16_t color565);
void display_draw_pixel(int x, int y, uint16_t color565);
void display_fill_rect(int x, int y, int w, int h, uint16_t color565);
void display_fill_round_rect(int x, int y, int w, int h, int r, uint16_t color565);
void display_draw_round_rect(int x, int y, int w, int h, int r, uint16_t color565);
void display_fill_circle(int x, int y, int r, uint16_t color565);
void display_fill_triangle(int x0, int y0, int x1, int y1, int x2, int y2, uint16_t color565);
void display_draw_line(int x0, int y0, int x1, int y1, uint16_t color565);
void display_draw_safe_area(uint16_t border_color565);
void display_draw_centered_text(const char *line1,
                                const char *line2,
                                uint16_t text_color565,
                                uint16_t bg_color565);
void display_draw_small_text(int x, int y, const char *text, uint16_t text_color565);
void display_draw_utf8_text(int x,
                            int y,
                            const char *utf8,
                            uint16_t text_color565,
                            int clip_x,
                            int clip_y,
                            int clip_w,
                            int clip_h);
int display_measure_utf8_width(const char *utf8);
void display_flush(void);
uint16_t *display_get_framebuffer(void);
void display_enter_direct_mode(void);
bool display_exit_direct_mode(void);
void display_draw_ota_direct(uint8_t percent,
                             const char *title,
                             const char *sub,
                             const char *ver,
                             uint8_t tone);

#ifdef __cplusplus
}
#endif

#endif
