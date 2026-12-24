// Gestion d'alimentation X4C : power latch, deep sleep, extinction.
#ifndef POWER_H
#define POWER_H

#include <stdbool.h>

// Broches X4C
#define POWER_PIN_LATCH 1  // latch d'alimentation, actif HAUT
#define POWER_PIN_BTN   3  // bouton power, actif bas
#define EPD_PIN_RST     10 // RST ecran : maintenu HAUT pendant le sommeil
#define SD_PIN_PWR       6 // rail microSD, actif BAS : maintenu HAUT (off)

// A appeler EN PREMIER au boot : monte le latch sinon la carte se coupe
// des qu'on est sur batterie.
void power_latch_init(void);

// Le boot vient-il d'un reveil deep sleep (bouton power) ?
bool power_woken_from_deep_sleep(void);

// Retourne au deep sleep sans redemarrer. Maintient le latch GPIO1 et RST
// ecran GPIO10 a l'etat haut, reveil sur appui bouton power (GPIO3 bas).
void power_deep_sleep(void);

// Extinction reelle : relache le latch (coupure batterie). Si la carte est
// alimentee par USB et reste active, entre en deep sleep par securite.
void power_shutdown(void);

#endif // POWER_H
