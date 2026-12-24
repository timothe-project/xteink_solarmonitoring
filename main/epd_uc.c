// Pilotes UC8179 et UC8279 pour panneaux 800x480 de la X4C.
// Portage des sequences de papyrix (Uc8179X4ProDriver.cpp / Uc8279X4ProDriver.cpp,
// eux-memes issus du FreeInk SDK revision 6fabbec).
//
// Points cles :
//  - BUSY BAS = occupe (inverse du SSD16xx) ;
//  - l'espace adresse du controleur fait 800x600 (TRES), l'image visible
//    occupe 480 lignes, le reste est bourre de 0xFF ;
//  - les lignes sont envoyees de bas en haut (479 -> 0) ;
//  - bit 1 = blanc, bit 0 = noir dans les plans DTM2 (nouveau) / DTM1
//    (ancien) ; le rafraichissement rapide est differentiel (DTM1 = image
//    precedente, conservee dans le controleur entre deux rafraichissements).
#include "epd.h"
#include "epd_bus.h"

#include <string.h>

#include "esp_log.h"

static const char *TAG = "uc";

#define ADDRESSED_HEIGHT 600 // TRES 800x600, image visible 480 lignes
#define GATE_OFFSET_8279  120 // zone visible de la UC8279 : gates 120..599

#define EPD_TIMEOUT_FULL 20000
#define EPD_TIMEOUT_FAST 10000
#define EPD_TIMEOUT_PWR   3000

// Commandes UC8xxx
#define CMD_PANEL_SETTING 0x00
#define CMD_POWER_OFF     0x02
#define CMD_PFS           0x03
#define CMD_POWER_ON      0x04
#define CMD_BOOSTER       0x06
#define CMD_DEEP_SLEEP    0x07
#define CMD_DTM1          0x10
#define CMD_DISPLAY_REFRESH 0x12
#define CMD_DTM2          0x13
#define CMD_VCOM_CDI      0x50
#define CMD_RESOLUTION    0x61
#define CMD_GATE_SOURCE   0x65
#define CMD_PARTIAL_WINDOW 0x90
#define CMD_PARTIAL_IN     0x91
#define CMD_PARTIAL_OUT    0x92
#define CMD_CCSET          0xE0
#define CMD_GATE_SCAN      0xE1
#define CMD_POWER_SAVE     0xE3
#define CMD_TSSET          0xE5

static bool s_old_plane_valid;

static void cmd_data(uint8_t cmd, const uint8_t *data, size_t len)
{
    epd_bus_cmd(cmd);
    epd_bus_data(data, len);
}

// Envoie le framebuffer pour la UC8179 : lignes 479 -> 0 puis bourrage
// jusqu'a 600 lignes.
static void stream_plane_8179(uint8_t cmd, const uint8_t *fb)
{
    uint8_t pad[EPD_FB_STRIDE];
    memset(pad, 0xFF, sizeof(pad));

    epd_bus_cmd(cmd);
    for (int row = EPD_HEIGHT - 1; row >= 0; row--) {
        epd_bus_data(&fb[row * EPD_FB_STRIDE], EPD_FB_STRIDE);
    }
    for (uint16_t row = EPD_HEIGHT; row < ADDRESSED_HEIGHT; row++) {
        epd_bus_data(pad, sizeof(pad));
    }
}

// Envoie le framebuffer pour la UC8279 : 120 lignes vides, puis les lignes
// 0 -> 479 (haut -> bas dans l'espace utilisateur), puis bourrage.
// (cf. papyrix Uc8279X4ProDriver::streamPlane, GATE_OFFSET = 120)
static void stream_plane_8279(uint8_t cmd, const uint8_t *fb)
{
    uint8_t pad[EPD_FB_STRIDE];
    memset(pad, 0xFF, sizeof(pad));

    epd_bus_cmd(cmd);
    for (uint16_t row = 0; row < GATE_OFFSET_8279; row++) {
        epd_bus_data(pad, sizeof(pad));
    }
    for (uint16_t row = 0; row < EPD_HEIGHT; row++) {
        epd_bus_data(&fb[row * EPD_FB_STRIDE], EPD_FB_STRIDE);
    }
    for (uint16_t row = GATE_OFFSET_8279 + EPD_HEIGHT; row < ADDRESSED_HEIGHT; row++) {
        epd_bus_data(pad, sizeof(pad));
    }
}

// Remplit un plan avec une valeur constante (600 lignes).
static void fill_plane(uint8_t cmd, uint8_t value)
{
    uint8_t row[EPD_FB_STRIDE];
    memset(row, value, sizeof(row));
    epd_bus_cmd(cmd);
    for (uint16_t y = 0; y < ADDRESSED_HEIGHT; y++) {
        epd_bus_data(row, sizeof(row));
    }
}

static bool power_on(void)
{
    epd_bus_cmd(CMD_POWER_ON);
    if (!epd_bus_wait_uc_busy(EPD_TIMEOUT_PWR)) {
        ESP_LOGE(TAG, "timeout PON");
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// UC8179
// ---------------------------------------------------------------------------

static const uint8_t PARTIAL_WINDOW_FULL[] = {
    0x00, 0x00, 0x03, 0x1F,             // x 0..799
    0x00, 0x00, 0x01, 0xDF,             // y 0..479
    0x01,                                // scan complet
};

int epd_uc8179_init(void)
{
    epd_bus_reset();
    epd_bus_wait_level(1, 300); // BUSY haut = controleur pret apres reset
    cmd_data(CMD_PANEL_SETTING, (uint8_t[]){0x3F, 0x0A}, 2);
    cmd_data(CMD_RESOLUTION, (uint8_t[]){0x03, 0x20, 0x02, 0x58}, 4); // 800x600
    cmd_data(CMD_GATE_SOURCE, (uint8_t[]){0x00, 0x00, 0x00, 0x00}, 4);
    cmd_data(CMD_PFS, (uint8_t[]){0x20}, 1);
    cmd_data(CMD_BOOSTER, (uint8_t[]){0x25, 0x25, 0x3C, 0x25}, 4);
    cmd_data(CMD_GATE_SCAN, (uint8_t[]){0x02}, 1);
    cmd_data(CMD_POWER_SAVE, (uint8_t[]){0x22}, 1);
    s_old_plane_valid = false;
    return 0;
}

int epd_uc8179_full_refresh(const uint8_t *fb)
{
    stream_plane_8179(CMD_DTM2, fb);
    fill_plane(CMD_DTM1, 0xFF);

    cmd_data(CMD_VCOM_CDI, (uint8_t[]){0x29, 0x07}, 2);
    cmd_data(CMD_CCSET, (uint8_t[]){0x02}, 1);
    cmd_data(CMD_TSSET, (uint8_t[]){0x1E}, 1);
    cmd_data(CMD_PANEL_SETTING, (uint8_t[]){0x1F, 0x0A}, 2); // LUT OTP

    if (!power_on()) {
        return -1;
    }
    epd_bus_cmd(CMD_DISPLAY_REFRESH);
    if (!epd_bus_wait_uc_busy(EPD_TIMEOUT_FULL)) {
        ESP_LOGE(TAG, "timeout refresh complet UC8179");
        return -1;
    }

    cmd_data(CMD_VCOM_CDI, (uint8_t[]){0xA9, 0x07}, 2);
    stream_plane_8179(CMD_DTM1, fb); // conserve l'image comme plan "ancien"
    s_old_plane_valid = true;
    return 0;
}

int epd_uc8179_fast_refresh(const uint8_t *fb)
{
    if (!s_old_plane_valid) {
        return epd_uc8179_full_refresh(fb);
    }

    stream_plane_8179(CMD_DTM2, fb);
    cmd_data(CMD_VCOM_CDI, (uint8_t[]){0x29, 0x07}, 2);
    cmd_data(CMD_CCSET, (uint8_t[]){0x02}, 1);
    cmd_data(CMD_TSSET, (uint8_t[]){0x5A}, 1);
    cmd_data(CMD_PANEL_SETTING, (uint8_t[]){0x1F, 0x0A}, 2);
    cmd_data(CMD_PFS, (uint8_t[]){0x20}, 1);
    cmd_data(CMD_GATE_SCAN, (uint8_t[]){0x02}, 1);

    if (!power_on()) {
        return -1;
    }
    epd_bus_cmd(CMD_PARTIAL_IN);
    cmd_data(CMD_PARTIAL_WINDOW, PARTIAL_WINDOW_FULL, sizeof(PARTIAL_WINDOW_FULL));
    epd_bus_cmd(CMD_DISPLAY_REFRESH);
    if (!epd_bus_wait_uc_busy(EPD_TIMEOUT_FAST)) {
        ESP_LOGE(TAG, "timeout refresh rapide UC8179");
        return -1;
    }
    epd_bus_cmd(CMD_PARTIAL_OUT);

    cmd_data(CMD_VCOM_CDI, (uint8_t[]){0xA9, 0x07}, 2);
    stream_plane_8179(CMD_DTM1, fb);
    return 0;
}

void epd_uc8179_sleep(void)
{
    epd_bus_cmd(CMD_POWER_OFF);
    epd_bus_wait_uc_busy(EPD_TIMEOUT_PWR);
    epd_bus_cmd(CMD_DEEP_SLEEP);
    epd_bus_data((const uint8_t[]){0xA5}, 1);
    s_old_plane_valid = false;
}

// ---------------------------------------------------------------------------
// UC8279
// ---------------------------------------------------------------------------

// Fenetre differentielle : la zone visible occupe les gates 120..599 de
// l'espace 600 lignes (cf. papyrix Uc8279X4ProDriver::writePartialWindow).
static const uint8_t PARTIAL_WINDOW_8279[] = {
    0x00, 0x00, 0x03, 0x1F,             // x 0..799
    0x00, 0x78, 0x02, 0x57,             // y 120..599
    0x01,
};

int epd_uc8279_init(void)
{
    epd_bus_reset();
    epd_bus_wait_level(1, 300); // BUSY haut = controleur pret apres reset
    cmd_data(CMD_PANEL_SETTING, (uint8_t[]){0x37, 0x4D}, 2);
    cmd_data(CMD_RESOLUTION, (uint8_t[]){0x03, 0x20, 0x02, 0x58}, 4); // 800x600
    cmd_data(CMD_GATE_SOURCE, (uint8_t[]){0x00, 0x00, 0x00, 0x00}, 4);
    cmd_data(CMD_PFS, (uint8_t[]){0x20}, 1);
    // Le X4C garde le reglage PLL usine (papyrix ne programme pas le PLL
    // sur la Classic ; le X4 Pro, si).
    cmd_data(CMD_GATE_SCAN, (uint8_t[]){0x02}, 1);
    s_old_plane_valid = false;
    return 0;
}

int epd_uc8279_full_refresh(const uint8_t *fb)
{
    stream_plane_8279(CMD_DTM2, fb);
    fill_plane(CMD_DTM1, 0xFF);

    cmd_data(CMD_VCOM_CDI, (uint8_t[]){0x97}, 1);
    cmd_data(CMD_CCSET, (uint8_t[]){0x02}, 1);
    cmd_data(CMD_TSSET, (uint8_t[]){0x1E}, 1);

    if (!power_on()) {
        return -1;
    }
    cmd_data(CMD_PANEL_SETTING, (uint8_t[]){0x17, 0x4D}, 2); // LUT OTP
    epd_bus_cmd(CMD_DISPLAY_REFRESH);
    if (!epd_bus_wait_uc_busy(EPD_TIMEOUT_FULL)) {
        ESP_LOGE(TAG, "timeout refresh complet UC8279");
        return -1;
    }

    stream_plane_8279(CMD_DTM1, fb);
    s_old_plane_valid = true;
    return 0;
}

int epd_uc8279_fast_refresh(const uint8_t *fb)
{
    if (!s_old_plane_valid) {
        return epd_uc8279_full_refresh(fb);
    }

    stream_plane_8279(CMD_DTM2, fb);
    cmd_data(CMD_VCOM_CDI, (uint8_t[]){0xD7}, 1);
    cmd_data(CMD_CCSET, (uint8_t[]){0x02}, 1);
    cmd_data(CMD_TSSET, (uint8_t[]){0x5A}, 1);
    cmd_data(CMD_PFS, (uint8_t[]){0x20}, 1);
    cmd_data(CMD_GATE_SCAN, (uint8_t[]){0x02}, 1);

    if (!power_on()) {
        return -1;
    }
    epd_bus_cmd(CMD_PARTIAL_IN);
    cmd_data(CMD_PARTIAL_WINDOW, PARTIAL_WINDOW_8279, sizeof(PARTIAL_WINDOW_8279));
    cmd_data(CMD_PANEL_SETTING, (uint8_t[]){0x17, 0x4D}, 2);
    epd_bus_cmd(CMD_DISPLAY_REFRESH);
    if (!epd_bus_wait_uc_busy(EPD_TIMEOUT_FAST)) {
        ESP_LOGE(TAG, "timeout refresh rapide UC8279");
        return -1;
    }
    epd_bus_cmd(CMD_PARTIAL_OUT);

    stream_plane_8279(CMD_DTM1, fb);
    return 0;
}

void epd_uc8279_sleep(void)
{
    epd_bus_cmd(CMD_POWER_OFF);
    epd_bus_wait_uc_busy(EPD_TIMEOUT_PWR);
    epd_bus_cmd(CMD_DEEP_SLEEP);
    epd_bus_data((const uint8_t[]){0xA5}, 1);
    s_old_plane_valid = false;
}
