// Jauge batterie CW2017 (I2C 0x63) + statut de charge (GPIO21, actif haut).
//
// Sur la X4C, la jauge usine tourne deja avec son profil BATINFO : on se
// contente de LIRE (la doc papyrix impose de ne pas reprogrammer ni
// redemarrer la jauge sur Classic).
#ifndef BATTERY_H
#define BATTERY_H

#include <stdint.h>
#include <stdbool.h>

typedef struct {
    bool valid;      // jauge joignable et coherente
    uint8_t percent; // 0..100 (registre SOC, octet haut)
    uint16_t mv;     // tension en mV (VCELL)
    bool charging;   // GPIO21 haut = en charge
} battery_status_t;

int battery_init(void); // bus I2C + GPIO21

// Lit l'etat de la batterie. Renvoie 0 si la jauge repond (valid=1).
int battery_read(battery_status_t *out);

#endif // BATTERY_H
