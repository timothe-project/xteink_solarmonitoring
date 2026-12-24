#include "epd_bus.h"

#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "epd";

#define EPD_SPI_HOST      SPI2_HOST
#define EPD_SPI_FREQ_HZ   (10 * 1000 * 1000)
#define EPD_MAX_TRANSFER 4096

static spi_device_handle_t s_spi;
static bool s_spi_ready;

// ---------------------------------------------------------------------------
// GPIO bas niveau (utilises par le probe avant l'init SPI)
// ---------------------------------------------------------------------------

static void pin_output(gpio_num_t pin, int level)
{
    gpio_set_direction(pin, GPIO_MODE_OUTPUT);
    gpio_set_level(pin, level);
}

static void pin_input(gpio_num_t pin, gpio_pull_mode_t pull)
{
    gpio_set_direction(pin, GPIO_MODE_INPUT);
    gpio_set_pull_mode(pin, pull);
}

// ---------------------------------------------------------------------------
// Probe (portage de X4ClassicDisplayProbe, papyrix)
// ---------------------------------------------------------------------------

uint8_t epd_bus_probe_id(uint8_t out[3])
{
    out[0] = out[1] = out[2] = 0;

    pin_output(EPD_PIN_CS, 1);
    pin_output(EPD_PIN_SCLK, 0);
    pin_output(EPD_PIN_DC, 0);
    pin_output(EPD_PIN_MOSI, 0);
    pin_input(EPD_PIN_BUSY, GPIO_FLOATING);
    gpio_hold_dis(EPD_PIN_RST);
    pin_output(EPD_PIN_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level(EPD_PIN_RST, 0);
    vTaskDelay(pdMS_TO_TICKS(50));
    gpio_set_level(EPD_PIN_RST, 1);

    // UC8xxx : BUSY monte quand le controleur est pret apres le reset
    const uint32_t start = xTaskGetTickCount();
    while (gpio_get_level(EPD_PIN_BUSY) == 0) {
        if ((xTaskGetTickCount() - start) * portTICK_PERIOD_MS >= 300) {
            // pas de reponse de type UC8xxx
            goto release;
        }
        vTaskDelay(pdMS_TO_TICKS(1));
    }

    // Envoi bit-bang de la commande 0x70 (lecture auto), DC bas
    gpio_set_level(EPD_PIN_CS, 0);
    uint8_t command = 0x70;
    for (int bit = 0; bit < 8; bit++) {
        gpio_set_level(EPD_PIN_MOSI, (command & 0x80) ? 1 : 0);
        esp_rom_delay_us(1);
        gpio_set_level(EPD_PIN_SCLK, 1);
        esp_rom_delay_us(1);
        gpio_set_level(EPD_PIN_SCLK, 0);
        command <<= 1;
    }

    // Lecture 3 octets, DC haut
    gpio_set_level(EPD_PIN_DC, 1);
    pin_input(EPD_PIN_MOSI, GPIO_FLOATING);
    for (int byte = 0; byte < 3; byte++) {
        uint8_t value = 0;
        for (int bit = 0; bit < 8; bit++) {
            esp_rom_delay_us(1);
            gpio_set_level(EPD_PIN_SCLK, 1);
            esp_rom_delay_us(1);
            value = (uint8_t)((value << 1) | (gpio_get_level(EPD_PIN_MOSI) ? 1 : 0));
            gpio_set_level(EPD_PIN_SCLK, 0);
        }
        out[byte] = value;
    }
    gpio_set_level(EPD_PIN_CS, 1);

release:
    pin_input(EPD_PIN_SCLK, GPIO_FLOATING);
    pin_input(EPD_PIN_MOSI, GPIO_FLOATING);
    pin_input(EPD_PIN_CS, GPIO_PULLUP_ONLY);
    pin_input(EPD_PIN_DC, GPIO_FLOATING);
    pin_input(EPD_PIN_RST, GPIO_FLOATING);
    pin_input(EPD_PIN_BUSY, GPIO_FLOATING);
    return out[2];
}

// ---------------------------------------------------------------------------
// Bus SPI
// ---------------------------------------------------------------------------

void epd_bus_init(void)
{
    esp_err_t ret;

    spi_bus_config_t buscfg = {
        .mosi_io_num = EPD_PIN_MOSI,
        .miso_io_num = -1,
        .sclk_io_num = EPD_PIN_SCLK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = EPD_MAX_TRANSFER,
    };
    // CS gere manuellement (DC doit rester stable pendant les transactions)
    spi_device_interface_config_t devcfg = {
        .clock_speed_hz = EPD_SPI_FREQ_HZ,
        .mode = 0,
        .spics_io_num = -1,
        .queue_size = 1,
    };

    ret = spi_bus_initialize(EPD_SPI_HOST, &buscfg, SPI_DMA_CH_AUTO);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "spi_bus_initialize: %s", esp_err_to_name(ret));
        return;
    }
    ret = spi_bus_add_device(EPD_SPI_HOST, &devcfg, &s_spi);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "spi_bus_add_device: %s", esp_err_to_name(ret));
        return;
    }

    gpio_config_t out = {
        .pin_bit_mask = (1ULL << EPD_PIN_CS) | (1ULL << EPD_PIN_DC) | (1ULL << EPD_PIN_RST),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&out);

    gpio_config_t in = {
        .pin_bit_mask = (1ULL << EPD_PIN_BUSY),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&in);

    gpio_set_level(EPD_PIN_CS, 1);
    gpio_set_level(EPD_PIN_DC, 0);
    gpio_set_level(EPD_PIN_RST, 1);
    s_spi_ready = true;
}

static void write_raw(const uint8_t *data, size_t len)
{
    if (!s_spi_ready) {
        return;
    }
    esp_err_t ret = spi_device_transmit(s_spi, &(spi_transaction_t){
        .length = len * 8,
        .tx_buffer = data,
    });
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "SPI transmit: %s", esp_err_to_name(ret));
    }
}

void epd_bus_cmd(uint8_t cmd)
{
    gpio_set_level(EPD_PIN_CS, 0);
    gpio_set_level(EPD_PIN_DC, 0);
    uint8_t c = cmd;
    write_raw(&c, 1);
    gpio_set_level(EPD_PIN_CS, 1);
}

void epd_bus_data(const uint8_t *data, size_t len)
{
    if (len == 0) {
        return;
    }
    gpio_set_level(EPD_PIN_CS, 0);
    gpio_set_level(EPD_PIN_DC, 1);
    while (len > 0) {
        size_t chunk = len > EPD_MAX_TRANSFER ? EPD_MAX_TRANSFER : len;
        write_raw(data, chunk);
        data += chunk;
        len -= chunk;
    }
    gpio_set_level(EPD_PIN_CS, 1);
}

void epd_bus_reset(void)
{
    gpio_set_level(EPD_PIN_RST, 0);
    vTaskDelay(pdMS_TO_TICKS(20));
    gpio_set_level(EPD_PIN_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(20));
}

bool epd_bus_wait_level(int level, uint32_t timeout_ms)
{
    // Temps reel compte en ticks : pdMS_TO_TICKS(2) vaut 0 avec un tick
    // a 10 ms, on ne peut pas compter les iterations de la boucle.
    const TickType_t start = xTaskGetTickCount();
    while (gpio_get_level(EPD_PIN_BUSY) != level) {
        if ((xTaskGetTickCount() - start) * portTICK_PERIOD_MS >= timeout_ms) {
            return false;
        }
        vTaskDelay(1);
    }
    return true;
}

bool epd_bus_wait_uc_busy(uint32_t timeout_ms)
{
    // Assertion : BUSY descend (jusqu'a 1 s), puis remonte (jusqu'a timeout)
    if (!epd_bus_wait_level(0, 1000)) {
        ESP_LOGD(TAG, "busy UC8xxx non asserte");
    }
    return epd_bus_wait_level(1, timeout_ms);
}
