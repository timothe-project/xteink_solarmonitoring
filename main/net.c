#include "net.h"

#include <string.h>
#include <time.h>

#include "cJSON.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_partition.h"
#include "esp_sntp.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mqtt_client.h"
#include "nvs_flash.h"

static const char *TAG = "net";

// Identifiants WiFi/MQTT : fichier non commite (voir secrets.example.h,
// main/secrets.h est dans .gitignore).
#if __has_include("secrets.h")
#include "secrets.h"
#else
#error "Copier main/secrets.example.h en main/secrets.h et remplir les valeurs."
#endif

// Parametres non sensibles (serveurs NTP, fuseau) : menu "Xteink X4C"
// de idf.py menuconfig (valeurs dans main/Kconfig.projbuild / sdkconfig).

#define WINDOW_SIZE   15
#define MSG_BUF_SIZE  512

// Fenetres glissantes : somme tenue a jour, O(1) par insertion.
typedef struct {
    float win[WINDOW_SIZE];
    float sum;
    int idx;
    int count;
} sliding_t;

static sliding_t s_temp[4]; // temp1..temp4
static sliding_t s_pump;
static float s_energy;
static bool s_energy_valid;

static volatile bool s_wifi_ok;
static volatile bool s_mqtt_ok;
static esp_mqtt_client_handle_t s_mqtt;
static int s_wifi_tries;

static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;

static void sliding_push(sliding_t *s, float v)
{
    s->sum -= s->win[s->idx];
    s->win[s->idx] = v;
    s->sum += v;
    s->idx = (s->idx + 1) % WINDOW_SIZE;
    if (s->count < WINDOW_SIZE) {
        s->count++;
    }
}

static float sliding_avg(const sliding_t *s)
{
    return s->count > 0 ? s->sum / s->count : 0.0f;
}

// ---------------------------------------------------------------------------
// Parsing JSON
// ---------------------------------------------------------------------------

static void parse_field(sliding_t *dst, const cJSON *root, const char *key)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(root, key);
    if (cJSON_IsNumber(item)) {
        sliding_push(dst, (float)item->valuedouble);
    }
}

static void parse_message(const char *data, int len)
{
    cJSON *root = cJSON_ParseWithLength(data, (size_t)len);
    if (root == NULL) {
        ESP_LOGW(TAG, "JSON invalide (%d octets)", len);
        return;
    }

    const cJSON *dev = cJSON_GetObjectItemCaseSensitive(root, "device_id");
    if (!cJSON_IsString(dev) || strcmp(dev->valuestring, "solarpanel") != 0) {
        ESP_LOGW(TAG, "device_id inattendu");
        cJSON_Delete(root);
        return;
    }

    taskENTER_CRITICAL(&s_lock);
    parse_field(&s_temp[0], root, "temp1"); // toit
    parse_field(&s_temp[1], root, "temp2"); // bas ballon
    parse_field(&s_temp[2], root, "temp3"); // haut ballon
    parse_field(&s_temp[3], root, "temp4"); // echangeur
    parse_field(&s_pump, root, "pump1");    // vitesse de pompe %
    const cJSON *energy = cJSON_GetObjectItemCaseSensitive(root, "energy");
    if (cJSON_IsNumber(energy)) {
        s_energy = (float)energy->valuedouble;
        s_energy_valid = true;
    }
    taskEXIT_CRITICAL(&s_lock);

    ESP_LOGI(TAG, "echantillon recu : t1=%.2f t2=%.2f t3=%.2f t4=%.2f pompe=%.0f n=%d",
             sliding_avg(&s_temp[0]), sliding_avg(&s_temp[1]),
             sliding_avg(&s_temp[2]), sliding_avg(&s_temp[3]),
             sliding_avg(&s_pump), s_pump.count);

    cJSON_Delete(root);
}

// ---------------------------------------------------------------------------
// Evenements MQTT
// ---------------------------------------------------------------------------

static void mqtt_event_handler(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    esp_mqtt_event_t *ev = data;
    switch (id) {
    case MQTT_EVENT_CONNECTED:
        s_mqtt_ok = true;
        esp_mqtt_client_subscribe(s_mqtt, MQTT_TOPIC, 1);
        ESP_LOGI(TAG, "MQTT connecte, abonnement a %s", MQTT_TOPIC);
        break;
    case MQTT_EVENT_DISCONNECTED:
        s_mqtt_ok = false;
        ESP_LOGW(TAG, "MQTT deconnecte");
        break;
    case MQTT_EVENT_DATA: {
        // Les messages courts arrivent d'un bloc ; sinon accumulation.
        static char buf[MSG_BUF_SIZE];
        static int buf_len = 0;

        if (ev->current_data_offset == 0) {
            buf_len = 0;
        }
        if (ev->data_len + buf_len <= MSG_BUF_SIZE) {
            memcpy(buf + buf_len, ev->data, ev->data_len);
            buf_len += ev->data_len;
        }
        if (buf_len >= MSG_BUF_SIZE ||
            ev->current_data_offset + ev->data_len >= ev->total_data_len) {
            if (ev->topic_len == 0 || strncmp(ev->topic, MQTT_TOPIC, ev->topic_len) == 0) {
                parse_message(buf, buf_len);
            }
            buf_len = 0;
        }
        break;
    }
    default:
        break;
    }
}

// ---------------------------------------------------------------------------
// Evenements WiFi
// ---------------------------------------------------------------------------

static void wifi_event_handler(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == WIFI_EVENT) {
        switch (id) {
        case WIFI_EVENT_STA_START:
            // Ne rien faire : le scan de diagnostic se charge de la
            // premiere connexion dans net_init (les scans sont refuses
            // pendant une connexion en cours).
            break;
        case WIFI_EVENT_STA_DISCONNECTED: {
            wifi_event_sta_disconnected_t *disc = (wifi_event_sta_disconnected_t *)data;
            s_wifi_ok = false;
            ESP_LOGW(TAG, "WiFi deconnecte (raison %d, essais:%d) : %s",
                     disc->reason, ++s_wifi_tries,
                     disc->reason == 201 ? "AP invisible" :
                     (disc->reason == 2 || disc->reason == 15 || disc->reason == 203)
                        ? "echec d'authentification (mot de passe ?)"
                        : "autre");
            esp_wifi_connect(); // reconnexion automatique
            break;
        }
        default:
            break;
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        s_wifi_ok = true;
        ip_event_got_ip_t *evt = (ip_event_got_ip_t *)data;
        ESP_LOGI(TAG, "WiFi connecte, IP " IPSTR, IP2STR(&evt->ip_info.ip));
    }
}

// ---------------------------------------------------------------------------
// API publique
// ---------------------------------------------------------------------------

void net_metrics_snapshot(net_metrics_t *out)
{
    memset(out, 0, sizeof(*out));
    taskENTER_CRITICAL(&s_lock);
    for (int i = 0; i < 4; i++) {
        out->temp[i] = sliding_avg(&s_temp[i]);
    }
    out->pump = sliding_avg(&s_pump);
    out->samples = s_pump.count;
    out->energy = s_energy;
    out->data_valid = s_pump.count > 0;
    taskEXIT_CRITICAL(&s_lock);
    out->wifi_ok = s_wifi_ok;
    out->mqtt_ok = s_mqtt_ok;
    (void)s_energy_valid;
}

bool net_time_synced(void)
{
    // Sans sync NTP, l'heure systeme reste autour de 1970 (epoch + uptime) :
    // une date >= 2025 signifie que le SNTP a fourni l'heure.
    return (time_t)time(NULL) > (time_t)1735689600LL; // 2025-01-01
}

void net_init(void)
{
    // NVS : partition dediquee a 0xC90000 (voir partitions.csv - le store
    // cles/valeurs usine a 0x9000 ne fait partie d'aucune partition).
    // ATTENTION : si la region contient des donnees non-NVS (restes du
    // firmware usine), la librairie CRASH au lieu de renvoyer une erreur :
    // verifier le magic et n'effacer qu'une seule fois si besoin.
    const esp_partition_t *nvs_part =
        esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_NVS, "nvs");
    if (nvs_part != NULL) {
        uint8_t head[4] = {0};
        ESP_ERROR_CHECK(esp_partition_read(nvs_part, 0, head, sizeof(head)));
        uint32_t magic = (uint32_t)head[0] | ((uint32_t)head[1] << 8) |
                         ((uint32_t)head[2] << 16) | ((uint32_t)head[3] << 24);
        if (magic != 0x256d534e) { // magic de page NVS
            ESP_LOGW(TAG, "partition nvs non initialisee, effacement une fois");
            ESP_ERROR_CHECK(esp_partition_erase_range(nvs_part, 0, nvs_part->size));
        }
    }
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND ||
        ret == ESP_ERR_NVS_NOT_INITIALIZED) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());

    esp_netif_create_default_wifi_sta();
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID,
                                               wifi_event_handler, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP,
                                               wifi_event_handler, NULL));

    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));

    wifi_config_t wifi = {
        .sta = {
            .ssid = WIFI_SSID,
            .password = WIFI_PASS,
        },
    };
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi));
    ESP_ERROR_CHECK(esp_wifi_start());

    // France : autorise les canaux 1-13 (le defaut limite a 1-11, les
    // box FR sont souvent sur 12/13)
    esp_wifi_set_country_code("FR", true);

    // Scan de diagnostic (3 passes) AVANT la premiere connexion :
    // liste les reseaux visibles
    vTaskDelay(pdMS_TO_TICKS(200)); // attendre WIFI_EVENT_STA_START
    for (int pass = 0; pass < 3; pass++) {
        wifi_scan_config_t scan = {
            .ssid = NULL,
            .bssid = NULL,
            .channel = 0,
            .show_hidden = false,
        };
        esp_wifi_scan_start(&scan, true); // bloquant
        uint16_t ap_count = 0;
        esp_wifi_scan_get_ap_num(&ap_count);
        if (ap_count > 30) {
            ap_count = 30;
        }
        wifi_ap_record_t aps[30];
        if (ap_count > 0 && esp_wifi_scan_get_ap_records(&ap_count, aps) == ESP_OK) {
            ESP_LOGI(TAG, "scan : %d reseaux visibles :", ap_count);
            for (int i = 0; i < ap_count; i++) {
                ESP_LOGI(TAG, "  \"%s\" canal %d RSSI %d",
                         aps[i].ssid, aps[i].primary, aps[i].rssi);
            }
            break; // un scan reussi suffit
        } else {
            ESP_LOGW(TAG, "scan %d : aucun reseau WiFi visible", pass);
            vTaskDelay(pdMS_TO_TICKS(500));
        }
    }

    ESP_LOGI(TAG, "WiFi demarre, connexion a \"%s\"", WIFI_SSID);
    esp_wifi_connect();

    esp_mqtt_client_config_t mqtt_cfg = {
        .broker.address.uri = MQTT_URI,
        .credentials.username = MQTT_USER,
        .credentials.authentication.password = MQTT_PASS,
        .session.keepalive = 30,
    };
    s_mqtt = esp_mqtt_client_init(&mqtt_cfg);
    ESP_ERROR_CHECK(esp_mqtt_client_register_event(s_mqtt, ESP_EVENT_ANY_ID,
                                                   mqtt_event_handler, NULL));
    ESP_ERROR_CHECK(esp_mqtt_client_start(s_mqtt));

    // NTP vers des serveurs publics + fuseau Europe/Paris.
    // TZ POSIX : CET +1h, passage a CEST (UTC+2) du dernier dimanche de
    // mars au dernier dimanche d'octobre a 3h.
    setenv("TZ", CONFIG_XTEINK_TZ, 1);
    tzset();
    ESP_LOGI(TAG, "SNTP : serveurs publics, fuseau TZ=%s", CONFIG_XTEINK_TZ);
    esp_sntp_setoperatingmode(SNTP_OPMODE_POLL);
    esp_sntp_setservername(0, CONFIG_XTEINK_NTP_SERVER_1);
    esp_sntp_setservername(1, CONFIG_XTEINK_NTP_SERVER_2);
    esp_sntp_setservername(2, CONFIG_XTEINK_NTP_SERVER_3);
    esp_sntp_init();
}
