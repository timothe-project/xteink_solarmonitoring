#include "buttons.h"

#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "buttons";

// Brochage X4C (actifs bas), dans l'ordre de button_t - 1 :
// UP, DOWN, LEFT, RIGHT, CONFIRM, BACK, POWER.
static const gpio_num_t s_pins[] = {7, 0, 5, 2, 8, 9, 3};

#define DEBOUNCE_MS 30

static bool s_stable[BTN_COUNT];   // etat anti-rebond (true = enfonce)
static bool s_debounce[BTN_COUNT]; // dernier niveau lu
static int  s_debounce_ms[BTN_COUNT];

static const char *s_names[] = {
    "UP", "DOWN", "LEFT", "RIGHT", "CONFIRM", "BACK", "POWER",
};

void buttons_init(void)
{
    for (int i = 0; i < BTN_COUNT; i++) {
        gpio_config_t cfg = {
            .pin_bit_mask = 1ULL << s_pins[i],
            .mode = GPIO_MODE_INPUT,
            // Pullup interne : bouton relie la broche a la masse.
            // GPIO0 et GPIO3 sont des strapping pins (cf. Claude.md) ;
            // un bouton maintenu au reset peut perturber le boot.
            .pull_up_en = GPIO_PULLUP_ENABLE,
            .pull_down_en = GPIO_PULLDOWN_DISABLE,
            .intr_type = GPIO_INTR_DISABLE,
        };
        ESP_ERROR_CHECK(gpio_config(&cfg));
        s_stable[i] = false;
        s_debounce[i] = false;
        s_debounce_ms[i] = 0;
    }
}

bool buttons_pressed(button_t btn)
{
    if (btn <= BTN_NONE || btn >= BTN_COUNT + 1) {
        return false;
    }
    return gpio_get_level(s_pins[btn - 1]) == 0;
}

button_t buttons_poll_event(void)
{
    // Le "temps" du tick appelant (20 ms en pratique) sert de base de
    // debord d'anti-rebond.
    const int tick_ms = 20;

    for (int i = 0; i < BTN_COUNT; i++) {
        bool now = gpio_get_level(s_pins[i]) == 0;

        if (now != s_debounce[i]) {
            // Le niveau vient de changer : on relance le compteur.
            s_debounce[i] = now;
            s_debounce_ms[i] = 0;
        } else if (!s_stable[i] && now) {
            // Niveau bas stable : front d'appui apres stabilisation.
            s_debounce_ms[i] += tick_ms;
            if (s_debounce_ms[i] >= DEBOUNCE_MS) {
                s_stable[i] = true;
                ESP_LOGD(TAG, "appui %s", s_names[i]);
                return (button_t)(i + 1);
            }
        } else if (s_stable[i] && !now) {
            // Front descendant : relache.
            s_stable[i] = false;
            s_debounce_ms[i] = 0;
        }
    }
    return BTN_NONE;
}
