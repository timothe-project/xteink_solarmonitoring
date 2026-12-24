// Pilote e-ink : detection du controleur + dispatch.
#include "epd.h"
#include "epd_bus.h"

#include "esp_log.h"

static const char *TAG = "epd";

// Implementations par controleur (epd_ssd1677.c, epd_uc.c)
int epd_ssd1677_init(void);
int epd_ssd1677_full_refresh(const uint8_t *fb);
int epd_ssd1677_partial_refresh(const uint8_t *fb, int x, int y, int w, int h);
void epd_ssd1677_sleep(void);

int epd_uc8179_init(void);
int epd_uc8179_full_refresh(const uint8_t *fb);
int epd_uc8179_fast_refresh(const uint8_t *fb);
void epd_uc8179_sleep(void);

int epd_uc8279_init(void);
int epd_uc8279_full_refresh(const uint8_t *fb);
int epd_uc8279_fast_refresh(const uint8_t *fb);
void epd_uc8279_sleep(void);

static epd_controller_t s_controller;
static bool s_ready;
static bool s_need_full; // premier rafraichissement force complet

const char *epd_controller_name(void)
{
    switch (s_controller) {
    case EPD_CTRL_UC8179: return "UC8179";
    case EPD_CTRL_UC8279: return "UC8279";
    default:              return "SSD1677";
    }
}

int epd_init(void)
{
    // Probe AVANT l'init SPI (les broches sont remises en entree ensuite).
    // IDs du probe (cf. papyrix X4ClassicPanelPolicy) :
    //   0x01, 0x40                          -> UC8179
    //   0x02, 0x03, 0x41, 0x42, 0x67-0x69   -> UC8279
    uint8_t probe[3] = {0};
    uint8_t id = epd_bus_probe_id(probe);
    ESP_LOGI(TAG, "probe ecran : %02x %02x %02x", probe[0], probe[1], probe[2]);

    switch (id) {
    case 0x01:
    case 0x40:
        s_controller = EPD_CTRL_UC8179;
        break;
    case 0x02:
    case 0x03:
    case 0x41:
    case 0x42:
    case 0x67:
    case 0x68:
    case 0x69:
        s_controller = EPD_CTRL_UC8279;
        break;
    default:
        s_controller = EPD_CTRL_SSD1677;
        break;
    }

    epd_bus_init();

    int ret = -1;
    switch (s_controller) {
    case EPD_CTRL_UC8179:
        ESP_LOGI(TAG, "controleur UC8179 (id 0x%02x)", id);
        ret = epd_uc8179_init();
        break;
    case EPD_CTRL_UC8279:
        ESP_LOGI(TAG, "controleur UC8279 (variante 0x%02x)", id);
        ret = epd_uc8279_init();
        break;
    default:
        ESP_LOGI(TAG, "pas de reponse UC8xxx, controleur SSD1677 suppose");
        ret = epd_ssd1677_init();
        break;
    }
    if (ret != 0) {
        return ret;
    }

    s_need_full = true;
    s_ready = true;
    return 0;
}

int epd_full_refresh(const uint8_t *fb)
{
    if (!s_ready) {
        return -1;
    }
    int ret = -1;
    switch (s_controller) {
    case EPD_CTRL_UC8179: ret = epd_uc8179_full_refresh(fb); break;
    case EPD_CTRL_UC8279: ret = epd_uc8279_full_refresh(fb); break;
    default:              ret = epd_ssd1677_full_refresh(fb); break;
    }
    if (ret == 0) {
        s_need_full = false;
    }
    return ret;
}

int epd_partial_refresh(const uint8_t *fb, int x, int y, int w, int h)
{
    if (!s_ready) {
        return -1;
    }
    if (s_need_full) {
        return epd_full_refresh(fb);
    }
    switch (s_controller) {
    case EPD_CTRL_UC8179:
        // Le mode rapide UC8xxx rafraichit tout l'ecran (LUT differentielle)
        return epd_uc8179_fast_refresh(fb);
    case EPD_CTRL_UC8279:
        return epd_uc8279_fast_refresh(fb);
    default:
        return epd_ssd1677_partial_refresh(fb, x, y, w, h);
    }
}

void epd_sleep(void)
{
    if (!s_ready) {
        return;
    }
    switch (s_controller) {
    case EPD_CTRL_UC8179: epd_uc8179_sleep(); break;
    case EPD_CTRL_UC8279: epd_uc8279_sleep(); break;
    default:               epd_ssd1677_sleep(); break;
    }
    s_ready = false;
    s_need_full = true;
}
