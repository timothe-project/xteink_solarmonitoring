#include "battery.h"

#include "driver/gpio.h"
#include "esp_log.h"

#include "i2c_bus.h"

static const char *TAG = "bat";

// Registres CW2017 (cf. papyrix lib/BatteryMonitor)
#define CW2017_REG_VERSION 0x00 // version : (v & 0xFD) == 0x0D -> jauge active
#define CW2017_REG_VCELL   0x02 // 16 bits : ((raw & 0x3FFF) * 5 + 8) >> 4 mV
#define CW2017_REG_SOC     0x04 // octet haut : pourcentage entier
#define CW2017_REG_MODE    0x08 // 0x00 = normal

#define CW2017_ADDR   0x63
#define CHARGE_PIN    21   // actif HAUT = en charge

static i2c_master_dev_handle_t s_dev;
static bool s_ready;

int battery_init(void)
{
    if (i2c_bus_add_device(CW2017_ADDR, &s_dev) != 0) {
        return -1;
    }
    gpio_config_t in = {
        .pin_bit_mask = 1ULL << CHARGE_PIN,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&in);
    s_ready = true;
    return 0;
}

int battery_read(battery_status_t *out)
{
    out->valid = false;
    out->percent = 0;
    out->mv = 0;
    out->charging = gpio_get_level(CHARGE_PIN) == 1;
    if (!s_ready) {
        return -1;
    }

    uint8_t version = 0xFF, mode = 0xFF, soc = 0;
    if (i2c_read_reg(s_dev, CW2017_REG_VERSION, &version, 1) != 0 ||
        i2c_read_reg(s_dev, CW2017_REG_MODE, &mode, 1) != 0 ||
        i2c_read_reg(s_dev, CW2017_REG_SOC, &soc, 1) != 0) {
        ESP_LOGE(TAG, "pas de reponse CW2017");
        return -1;
    }

    // Jauge coherente : version active, mode normal, SOC plausible.
    bool running = (version & 0xFD) == 0x0D;
    if (!running || mode != 0x00 || soc > 100) {
        ESP_LOGW(TAG, "CW2017 inattendue (ver=0x%02x mode=0x%02x soc=%d)",
                 version, mode, soc);
        return -1;
    }

    uint8_t vcell[2] = {0};
    if (i2c_read_reg(s_dev, CW2017_REG_VCELL, vcell, 2) != 0) {
        return -1;
    }
    uint16_t raw = ((uint16_t)vcell[0] << 8) | vcell[1];
    out->mv = (uint16_t)(((raw & 0x3FFF) * 5 + 8) >> 4);

    out->percent = soc;
    out->valid = true;
    return 0;
}
