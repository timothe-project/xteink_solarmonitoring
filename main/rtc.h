// RTC BM8563 (I2C 0x51), clone du PCF8563.
// Registres : 0x00 statut1, 0x01 statut2, 0x02 secondes ... 0x08 annee.
#ifndef RTC_H
#define RTC_H

#include <stdint.h>
#include <time.h>

// Initialise la RTC (bus I2C + mise a l'arret du timer interne).
// Renvoie 0 si le chip repond.
int bm8563_init(void);

// Lit l'heure. Renvoie 0 si la lecture est valide et fiable
// (bit VL a 0 : horloge alimentee et reglee).
int bm8563_get_time(struct tm *out);

// Regle l'heure. Renvoie 0 si OK.
int bm8563_set_time(const struct tm *t);

#endif // RTC_H
