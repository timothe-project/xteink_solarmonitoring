// Dessin minimaliste dans un framebuffer 1bpp 800x480.
#ifndef GFX_H
#define GFX_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#define GFX_WHITE true
#define GFX_BLACK false

// Framebuffer statique partage (1 = blanc, 0 = noir), EPD_FB_SIZE octets.
uint8_t *gfx_fb(void);

void gfx_fill(bool color);
void gfx_pixel(int x, int y, bool color);
void gfx_rect_fill(int x, int y, int w, int h, bool color);
void gfx_rect_outline(int x, int y, int w, int h, bool color);
// Texte 5x7, facteur d'echelle entier. Renvoie x avance.
int gfx_text(int x, int y, int scale, bool color, const char *text);
// Rectangle englobant exact de la chaine (utile pour le refresh partiel).
void gfx_text_bounds(int scale, size_t len, int *w, int *h);

#endif // GFX_H
