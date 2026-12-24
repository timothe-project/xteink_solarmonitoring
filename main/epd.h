// Pilote e-ink multi-controleurs pour Xteink X4 v2 Classic (800x480).
//
// Le lot de production determine le controleur : SSD1677, UC8179 ou
// UC8279. La detection est automatique au boot (probe 3 octets, cf.
// epd_bus.c). Le framebuffer utilisateur reste 1bpp 800x480, 1 = blanc,
// ligne 0 = haut de l'ecran ; la conversion vers l'espace du controleur
// est faite par chaque pilote.
#ifndef EPD_H
#define EPD_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#define EPD_WIDTH  800
#define EPD_HEIGHT 480
#define EPD_FB_STRIDE (EPD_WIDTH / 8)
#define EPD_FB_SIZE   (EPD_FB_STRIDE * EPD_HEIGHT)

typedef enum {
    EPD_CTRL_SSD1677 = 0,
    EPD_CTRL_UC8179,
    EPD_CTRL_UC8279,
} epd_controller_t;

// Initialisation : probe du controleur, bus SPI, sequence d'init.
// Renvoie 0 si OK.
int epd_init(void);

// Controleur detecte (nom affichable) - apres epd_init.
const char *epd_controller_name(void);

// Rafraichissement complet (~1-2 s) : ecrit fb dans les plans precedent
// et courant puis declenche l'update complet (efface les artefacts).
int epd_full_refresh(const uint8_t *fb);

// Rafraichissement rapide : differentiel (UC8xxx : tout l'ecran avec
// LUT rapide ; SSD1677 : rectangle seulement). Le premier rafraichissement
// apres l'init retombe sur un rafraichissement complet.
int epd_partial_refresh(const uint8_t *fb, int x, int y, int w, int h);

// Coupe les tensions panel + deep sleep du controleur (~1 uA).
void epd_sleep(void);

#endif // EPD_H
