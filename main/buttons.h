// Boutons X4C : 7 entrees actives bas.
#ifndef BUTTONS_H
#define BUTTONS_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    BTN_NONE = 0,
    BTN_UP,      // GPIO7
    BTN_DOWN,    // GPIO0
    BTN_LEFT,    // GPIO5
    BTN_RIGHT,   // GPIO2
    BTN_CONFIRM, // GPIO8
    BTN_BACK,    // GPIO9
    BTN_POWER,   // GPIO3
} button_t;

#define BTN_COUNT 7

void buttons_init(void);

// Etat brut actuel (niveau logique inverse : true = enfonce).
bool buttons_pressed(button_t btn);

// Scan periodique (appel dans la boucle principale). Genere les evenements
// fronts montants (appui) avec anti-rebond. Renvoie BTN_NONE si rien.
button_t buttons_poll_event(void);

#endif // BUTTONS_H
