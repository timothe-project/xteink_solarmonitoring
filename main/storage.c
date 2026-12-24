#include "storage.h"

#include <dirent.h>
#include <string.h>

#include "driver/gpio.h"
#include "driver/sdmmc_host.h"
#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdmmc_cmd.h"

static const char *TAG = "sd";

// Brochage X4C (SDMMC 1 bit)
#define SD_PIN_CLK  41
#define SD_PIN_CMD  42
#define SD_PIN_D0   40
#define SD_PIN_PWR   6 // rail d'alimentation, actif BAS

#define SD_MOUNT_POINT "/sdcard"

static sdmmc_card_t *s_card;
static sdmmc_host_t s_host;
static bool s_mounted;
static storage_status_t s_status;

static void sd_rail(bool on)
{
    gpio_config_t cfg = {
        .pin_bit_mask = 1ULL << SD_PIN_PWR,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&cfg);
    gpio_set_level(SD_PIN_PWR, on ? 0 : 1); // actif bas
}

static void scan_root(void)
{
    memset(&s_status, 0, sizeof(s_status));
    DIR *dir = opendir(SD_MOUNT_POINT);
    if (dir == NULL) {
        return;
    }
    struct dirent *ent;
    int shown = 0;
    while ((ent = readdir(dir)) != NULL) {
        if (ent->d_type != DT_REG) {
            continue;
        }
        s_status.file_count++;
        if (shown < STORAGE_MAX_NAMES) {
            strlcpy(s_status.names[shown], ent->d_name, STORAGE_NAME_LEN);
            shown++;
        }
    }
    closedir(dir);
    s_status.present = true;
}

int storage_init(void)
{
    if (s_mounted) {
        return 0;
    }

    // Alimente la carte puis laisse-la demarrer
    sd_rail(true);
    vTaskDelay(pdMS_TO_TICKS(250));

    s_host = (sdmmc_host_t)SDMMC_HOST_DEFAULT(); // slot 1
    s_host.max_freq_khz = SDMMC_FREQ_DEFAULT;

    sdmmc_slot_config_t slot = {
        .clk = SD_PIN_CLK,
        .cmd = SD_PIN_CMD,
        .d0 = SD_PIN_D0,
        .d1 = (gpio_num_t)-1,
        .d2 = (gpio_num_t)-1,
        .d3 = (gpio_num_t)-1,
        .d4 = (gpio_num_t)-1,
        .d5 = (gpio_num_t)-1,
        .d6 = (gpio_num_t)-1,
        .d7 = (gpio_num_t)-1,
        .cd = (gpio_num_t)-1,
        .wp = (gpio_num_t)-1,
        .width = 1, // bus 1 bit
        .flags = SDMMC_SLOT_FLAG_INTERNAL_PULLUP,
    };

    esp_vfs_fat_sdmmc_mount_config_t mount = {
        .format_if_mount_failed = false,
        .max_files = 5,
        .allocation_unit_size = 16 * 1024,
        .disk_status_check_enable = false,
        .use_one_fat = false,
    };

    esp_err_t ret = esp_vfs_fat_sdmmc_mount(SD_MOUNT_POINT, &s_host, &slot,
                                            &mount, &s_card);
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "pas de carte : %s", esp_err_to_name(ret));
        sd_rail(false);
        memset(&s_status, 0, sizeof(s_status));
        return -1;
    }

    s_mounted = true;
    scan_root();
    ESP_LOGI(TAG, "carte montee : %s, %llu Mo, %lu fichiers",
             s_card->cid.name, ((uint64_t)s_card->csd.capacity) * 512 / (1024 * 1024),
             (unsigned long)s_status.file_count);
    return 0;
}

int storage_rescan(storage_status_t *out)
{
    if (!s_mounted) {
        int ret = storage_init();
        if (ret != 0) {
            memset(out, 0, sizeof(*out));
            return -1;
        }
    } else {
        scan_root();
    }
    storage_status(out);
    return 0;
}

void storage_status(storage_status_t *out)
{
    *out = s_status;
}

void storage_sleep(void)
{
    if (!s_mounted) {
        // rail deja coupe (ou jamais alimente) : ne rien toucher
        return;
    }
    esp_vfs_fat_sdcard_unmount(SD_MOUNT_POINT, s_card);
    s_mounted = false;
    s_status.present = false;
    sd_rail(false);
    ESP_LOGI(TAG, "carte demontee, rail OFF");
}
