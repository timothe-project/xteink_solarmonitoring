#include "i2c_bus.h"

#include "esp_log.h"

static const char *TAG = "i2c";

#define I2C_PIN_SDA 39
#define I2C_PIN_SCL 38
#define I2C_FREQ_HZ 400000

static i2c_master_bus_handle_t s_bus;

int i2c_bus_init(void)
{
    i2c_master_bus_config_t cfg = {
        .i2c_port = -1, // premier port libre
        .sda_io_num = I2C_PIN_SDA,
        .scl_io_num = I2C_PIN_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags = {
            .enable_internal_pullup = true,
            .allow_pd = false,
        },
    };
    esp_err_t ret = i2c_new_master_bus(&cfg, &s_bus);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "i2c_new_master_bus: %s", esp_err_to_name(ret));
        return -1;
    }
    ESP_LOGI(TAG, "bus I2C pret (SDA=%d SCL=%d %d kHz)",
             I2C_PIN_SDA, I2C_PIN_SCL, I2C_FREQ_HZ / 1000);
    return 0;
}

int i2c_bus_add_device(uint8_t addr_7bits, i2c_master_dev_handle_t *out_dev)
{
    i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = addr_7bits,
        .scl_speed_hz = I2C_FREQ_HZ,
    };
    esp_err_t ret = i2c_master_bus_add_device(s_bus, &cfg, out_dev);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "i2c_master_bus_add_device(0x%02x): %s",
                 addr_7bits, esp_err_to_name(ret));
        return -1;
    }
    return 0;
}

int i2c_read_reg(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t *buf, size_t len)
{
    esp_err_t ret = i2c_master_transmit_receive(dev, &reg, 1, buf, len, -1);
    return ret == ESP_OK ? 0 : -1;
}

int i2c_write_reg(i2c_master_dev_handle_t dev, uint8_t reg, const uint8_t *buf, size_t len)
{
    uint8_t tx[16];
    if (len + 1 > sizeof(tx)) {
        return -1;
    }
    tx[0] = reg;
    for (size_t i = 0; i < len; i++) {
        tx[i + 1] = buf[i];
    }
    esp_err_t ret = i2c_master_transmit(dev, tx, len + 1, -1);
    return ret == ESP_OK ? 0 : -1;
}
