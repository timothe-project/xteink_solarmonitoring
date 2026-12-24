#include "rtc.h"

#include "esp_log.h"

#include "i2c_bus.h"

static const char *TAG = "rtc";

#define BM8563_ADDR       0x51
#define BM8563_REG_STATUS1 0x00
#define BM8563_REG_STATUS2 0x01
#define BM8563_REG_SECONDS 0x02 // BCD, bit7 = VL (horloge non fiable)
#define BM8563_REG_TIMER_CTRL 0x0E
// Ordre a partir de 0x02 : s, min, h, jour, jour_semaine, mois, annee

static i2c_master_dev_handle_t s_dev;
static bool s_ready;

static uint8_t bcd_to_dec(uint8_t b)
{
    return (uint8_t)(((b >> 4) & 0x0F) * 10 + (b & 0x0F));
}

static uint8_t dec_to_bcd(uint8_t d)
{
    return (uint8_t)(((d / 10) << 4) | (d % 10));
}

int bm8563_init(void)
{
    if (i2c_bus_add_device(BM8563_ADDR, &s_dev) != 0) {
        return -1;
    }
    uint8_t status = 0;
    if (i2c_read_reg(s_dev, BM8563_REG_STATUS1, &status, 1) != 0) {
        ESP_LOGE(TAG, "pas de reponse BM8563");
        return -1;
    }
    // Coupe le timer interne (comme papyrix : registre timer a 0)
    uint8_t zero = 0;
    i2c_write_reg(s_dev, BM8563_REG_TIMER_CTRL, &zero, 1);
    s_ready = true;
    ESP_LOGI(TAG, "BM8563 prete (statut=0x%02x)", status);
    return 0;
}

int bm8563_get_time(struct tm *out)
{
    if (!s_ready) {
        return -1;
    }
    uint8_t raw[7] = {0};
    if (i2c_read_reg(s_dev, BM8563_REG_SECONDS, raw, sizeof(raw)) != 0) {
        return -1;
    }
    if (raw[0] & 0x80) {
        // VL = 1 : pile/horloge non fiable, l'heure est perdue
        ESP_LOGW(TAG, "VL actif : heure RTC non fiable");
        return -1;
    }
    out->tm_sec = bcd_to_dec(raw[0] & 0x7F);
    out->tm_min = bcd_to_dec(raw[1] & 0x7F);
    out->tm_hour = bcd_to_dec(raw[2] & 0x3F);
    out->tm_mday = bcd_to_dec(raw[3] & 0x3F);
    out->tm_wday = raw[4] & 0x07;
    out->tm_mon = bcd_to_dec(raw[5] & 0x1F) - 1;
    out->tm_year = 100 + bcd_to_dec(raw[6]); // 2000+n - 1900
    return 0;
}

int bm8563_set_time(const struct tm *t)
{
    if (!s_ready) {
        return -1;
    }
    uint8_t bcd[7];
    bcd[0] = dec_to_bcd((uint8_t)t->tm_sec);
    bcd[1] = dec_to_bcd((uint8_t)t->tm_min);
    bcd[2] = dec_to_bcd((uint8_t)t->tm_hour);
    bcd[3] = dec_to_bcd((uint8_t)t->tm_mday);
    bcd[4] = (uint8_t)(t->tm_wday & 0x07);
    bcd[5] = dec_to_bcd((uint8_t)(t->tm_mon + 1));
    bcd[6] = dec_to_bcd((uint8_t)(t->tm_year - 100)); // annee - 2000
    return i2c_write_reg(s_dev, BM8563_REG_SECONDS, bcd, sizeof(bcd));
}
