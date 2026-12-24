// Pilote SSD1677 (panneau Good Display GDEQ0426T82).
// Sequences transposees de GxEPD2 (GxEPD2_426_GDEQ0426T82, Jean-Marc Zingg).
//
// Le SSD1677 adresse la memoire par "gates" inversees par rapport a
// l'orientation utilisateur : la fenetre RAM est programmee avec y
// decroissant (data entry mode 0x01) et le decompte y demarre en haut du
// rectangle converti. Les octets sont envoyes haut -> bas dans l'espace
// utilisateur.
#include "epd.h"
#include "epd_bus.h"

#include "esp_log.h"

static const char *TAG = "ssd1677";

#define EPD_TIMEOUT_PWR_ON   600
#define EPD_TIMEOUT_FULL     4000
#define EPD_TIMEOUT_PARTIAL  1500
#define EPD_TIMEOUT_RESET    500

static bool s_wait_busy(uint32_t timeout_ms)
{
    return epd_bus_wait_level(0, timeout_ms); // SSD16xx : BUSY HAUT = occupe
}

static void cmd_data(uint8_t cmd, const uint8_t *data, size_t len)
{
    epd_bus_cmd(cmd);
    epd_bus_data(data, len);
}

// Fenetre RAM (conversion "gates inversees", cf. GxEPD2 _setPartialRamArea)
static void set_window(int x, int y, int w, int h)
{
    x -= x % 8;
    w = ((w + 7) / 8) * 8;
    y = EPD_HEIGHT - y - h;

    uint8_t x_lo = (uint8_t)(x & 0xFF);
    uint8_t x_hi = (uint8_t)((x >> 8) & 0xFF);
    int xe = x + w - 1;
    int ys = y + h - 1;

    cmd_data(0x11, (uint8_t[]){0x01}, 1); // x croissant, y decroissant
    cmd_data(0x44, (uint8_t[]){x_lo, x_hi,
        (uint8_t)(xe & 0xFF), (uint8_t)((xe >> 8) & 0xFF)}, 4);
    cmd_data(0x45, (uint8_t[]){(uint8_t)(ys & 0xFF), (uint8_t)((ys >> 8) & 0xFF),
        (uint8_t)(y & 0xFF), (uint8_t)((y >> 8) & 0xFF)}, 4);
    cmd_data(0x4E, (uint8_t[]){x_lo, x_hi}, 2);
    cmd_data(0x4F, (uint8_t[]){(uint8_t)(ys & 0xFF),
        (uint8_t)((ys >> 8) & 0xFF)}, 2);
}

static void write_region(uint8_t cmd, const uint8_t *fb, int x, int y, int w, int h)
{
    set_window(x, y, w, h);
    w = ((w + 7) / 8) * 8;
    epd_bus_cmd(cmd);
    for (int row = 0; row < h; row++) {
        epd_bus_data(&fb[(y + row) * EPD_FB_STRIDE + x / 8], w / 8);
    }
}

int epd_ssd1677_init(void)
{
    epd_bus_reset();
    epd_bus_cmd(0x12); // SWRESET
    if (!s_wait_busy(EPD_TIMEOUT_RESET)) {
        ESP_LOGE(TAG, "BUSY apres SWRESET");
    }

    cmd_data(0x18, (uint8_t[]){0x80}, 1);           // capteur temperature interne
    cmd_data(0x0C, (uint8_t[]){0xAE, 0xC7, 0xC3, 0xC0, 0x80}, 5); // booster
    cmd_data(0x01, (uint8_t[]){(EPD_HEIGHT - 1) & 0xFF,          // driver output
        (uint8_t)(((EPD_HEIGHT - 1) >> 8) & 0xFF), 0x02}, 3);
    cmd_data(0x3C, (uint8_t[]){0x01}, 1);            // bordure
    set_window(0, 0, EPD_WIDTH, EPD_HEIGHT);

    cmd_data(0x22, (uint8_t[]){0xE0}, 1); // power on
    epd_bus_cmd(0x20);
    if (!s_wait_busy(EPD_TIMEOUT_PWR_ON)) {
        ESP_LOGE(TAG, "timeout power on");
        return -1;
    }
    return 0;
}

int epd_ssd1677_full_refresh(const uint8_t *fb)
{
    write_region(0x26, fb, 0, 0, EPD_WIDTH, EPD_HEIGHT); // plan precedent
    write_region(0x24, fb, 0, 0, EPD_WIDTH, EPD_HEIGHT); // plan courant

    cmd_data(0x21, (uint8_t[]){0x40, 0x00}, 2); // bypass rouge
    cmd_data(0x22, (uint8_t[]){0xF7}, 1);
    epd_bus_cmd(0x20);
    if (!s_wait_busy(EPD_TIMEOUT_FULL)) {
        ESP_LOGE(TAG, "timeout refresh complet");
        return -1;
    }
    return 0;
}

int epd_ssd1677_partial_refresh(const uint8_t *fb, int x, int y, int w, int h)
{
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x + w > EPD_WIDTH)  w = EPD_WIDTH - x;
    if (y + h > EPD_HEIGHT) h = EPD_HEIGHT - y;
    if (w <= 0 || h <= 0) {
        return -1;
    }

    write_region(0x24, fb, x, y, w, h);

    cmd_data(0x21, (uint8_t[]){0x00, 0x00}, 2);
    cmd_data(0x22, (uint8_t[]){0xFC}, 1);
    epd_bus_cmd(0x20);
    if (!s_wait_busy(EPD_TIMEOUT_PARTIAL)) {
        ESP_LOGE(TAG, "timeout refresh partiel");
        return -1;
    }
    return 0;
}

void epd_ssd1677_sleep(void)
{
    cmd_data(0x22, (uint8_t[]){0x83}, 1); // coupe les tensions panel
    epd_bus_cmd(0x20);
    s_wait_busy(900);
    cmd_data(0x10, (uint8_t[]){0x01}, 1); // deep sleep, RAM conservee
}
