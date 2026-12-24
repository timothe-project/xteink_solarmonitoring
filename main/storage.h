// Carte microSD de la X4C : SDMMC 1 bit (CLK=41, CMD=42, DAT0=40),
// rail d'alimentation GPIO6 actif BAS (0 = alimentee).
#ifndef STORAGE_H
#define STORAGE_H

#include <stdint.h>
#include <stdbool.h>

#define STORAGE_MAX_NAMES 4   // noms affiches dans la demo
#define STORAGE_NAME_LEN  48

typedef struct {
    bool present;                       // carte montee
    uint32_t file_count;                // nb de fichiers a la racine
    char names[STORAGE_MAX_NAMES][STORAGE_NAME_LEN]; // premiers noms
} storage_status_t;

// Monte la carte (rail ON puis montage FAT sur /sdcard). Renvoie 0 si montee.
int storage_init(void);

// Relit l'etat (remonte la carte si necessaire). Renvoie 0 si montee.
int storage_rescan(storage_status_t *out);

// Recopie l'etat courant.
void storage_status(storage_status_t *out);

// Demontage + rail OFF (a appeler avant la mise en veille).
void storage_sleep(void);

#endif // STORAGE_H
