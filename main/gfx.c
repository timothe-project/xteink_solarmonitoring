#include "gfx.h"
#include "epd.h"
#include "font5x7.h"

#include <string.h>

static uint8_t s_fb[EPD_FB_SIZE];

uint8_t *gfx_fb(void)
{
    return s_fb;
}

void gfx_fill(bool color)
{
    memset(s_fb, color ? 0xFF : 0x00, sizeof(s_fb));
}

void gfx_pixel(int x, int y, bool color)
{
    if (x < 0 || x >= EPD_WIDTH || y < 0 || y >= EPD_HEIGHT) {
        return;
    }
    uint8_t *b = &s_fb[y * EPD_FB_STRIDE + x / 8];
    uint8_t mask = 0x80 >> (x % 8);
    if (color) {
        *b |= mask;
    } else {
        *b &= ~mask;
    }
}

void gfx_rect_fill(int x, int y, int w, int h, bool color)
{
    for (int row = 0; row < h; row++) {
        for (int col = 0; col < w; col++) {
            gfx_pixel(x + col, y + row, color);
        }
    }
}

void gfx_rect_outline(int x, int y, int w, int h, bool color)
{
    for (int col = 0; col < w; col++) {
        gfx_pixel(x + col, y, color);
        gfx_pixel(x + col, y + h - 1, color);
    }
    for (int row = 0; row < h; row++) {
        gfx_pixel(x, y + row, color);
        gfx_pixel(x + w - 1, y + row, color);
    }
}

int gfx_text(int x, int y, int scale, bool color, const char *text)
{
    if (scale < 1) {
        scale = 1;
    }
    int cx = x;
    for (const char *p = text; *p != '\0'; p++) {
        const uint8_t *glyph = font5x7_glyph(*p);
        if (glyph == NULL) {
            glyph = font5x7_glyph('?');
        }
        for (int col = 0; col < FONT5X7_WIDTH; col++) {
            uint8_t bits = glyph[col];
            for (int row = 0; row < FONT5X7_HEIGHT; row++) {
                if (bits & (0x01 << row)) {
                    gfx_rect_fill(cx + col * scale, y + row * scale,
                                   scale, scale, color);
                }
            }
        }
        cx += FONT5X7_ADVANCE * scale;
    }
    return cx;
}

void gfx_text_bounds(int scale, size_t len, int *w, int *h)
{
    if (scale < 1) {
        scale = 1;
    }
    if (w != NULL) {
        *w = (int)len * FONT5X7_ADVANCE * scale;
    }
    if (h != NULL) {
        *h = FONT5X7_HEIGHT * scale;
    }
}
