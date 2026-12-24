#include "power.h"

#include "driver/gpio.h"
#include "driver/rtc_io.h"
#include "esp_log.h"
#include "esp_sleep.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "power";

void power_latch_init(void)
{
    // Les pad holds du sommeil precedent survivent au reset : les retirer
    // avant de piloter les broches (sinon le rail SD reste OFF et l'ecran
    // ne repond pas au reset materiel).
    gpio_hold_dis(POWER_PIN_LATCH);
    gpio_hold_dis(SD_PIN_PWR);

    // Latch actif haut : a monter IMMEDIATEMENT, la carte se coupe sinon.
    gpio_config_t cfg = {
        .pin_bit_mask = 1ULL << POWER_PIN_LATCH,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&cfg));
    gpio_set_level(POWER_PIN_LATCH, 1);

    // Rail microSD coupe par defaut (actif bas)
    gpio_config_t rail = {
        .pin_bit_mask = 1ULL << SD_PIN_PWR,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&rail));
    gpio_set_level(SD_PIN_PWR, 1);

    // Bouton power en entree pullup (strapping pin : ne pas perturber au boot)
    gpio_config_t btn = {
        .pin_bit_mask = 1ULL << POWER_PIN_BTN,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&btn));
}

bool power_woken_from_deep_sleep(void)
{
    esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
    // EXT1 : reveil par le bouton power (GPIO3, niveau bas)
    return cause == ESP_SLEEP_WAKEUP_EXT1;
}

static void hold_pins_for_sleep(void)
{
    // Latch et RST ecran maintenus HAUT, rail microSD maintenu OFF
    // pendant le deep sleep. GPIO1, GPIO6 et GPIO10 sont des RTC GPIO
    // sur la S3 (cf. papyrix : le sommeil garde le rail SD coupe).
    gpio_set_level(POWER_PIN_LATCH, 1);
    gpio_set_level(EPD_PIN_RST, 1);
    gpio_set_level(SD_PIN_PWR, 1);
    gpio_hold_en(POWER_PIN_LATCH);
    gpio_hold_en(EPD_PIN_RST);
    gpio_hold_en(SD_PIN_PWR);
    // Le pad hold doit survivre au deep sleep :
    gpio_deep_sleep_hold_en();
}

void power_deep_sleep(void)
{
    ESP_LOGI(TAG, "deep sleep (reveil : bouton power)");
    hold_pins_for_sleep();
    // Reveil ext1 sur niveau bas du bouton power (RTC capable : GPIO3)
    esp_sleep_enable_ext1_wakeup_io(1ULL << POWER_PIN_BTN,
                                   ESP_EXT1_WAKEUP_ANY_LOW);
    esp_deep_sleep_start();
    // ne revient pas
}

void power_shutdown(void)
{
    ESP_LOGI(TAG, "extinction (relachement du latch)");
    // Retire les holds eventuels puis relache le latch : coupure reelle
    // sur batterie.
    gpio_hold_dis(POWER_PIN_LATCH);
    gpio_hold_dis(EPD_PIN_RST);
    gpio_set_level(POWER_PIN_LATCH, 0);
    vTaskDelay(pdMS_TO_TICKS(300));

    // Toujours alimente (USB) : on passe en deep sleep ; le prochain appui
    // power redemarre app_main, qui remontera le latch.
    ESP_LOGW(TAG, "alimentation USB detectee, passage en deep sleep");
    power_deep_sleep();
}
