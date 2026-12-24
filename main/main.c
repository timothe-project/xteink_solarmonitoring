// Demo Xteink X4C : monitoring solaire thermique, 5 ecrans.
//
// Pages (navigation par fleches et Confirm) :
//   1. Temperature HAUT de ballon (temp3)   2. Temperature BAS de ballon (temp2)
//   3. Temperature ECHANGEUR (temp4)        4. Temperature TOIT (temp1)
//   5. Vitesse de la pompe (pump1, %)
//
// Valeurs reelles recues en MQTT (broker et topic dans main/secrets.h),
// moyennees sur les 15 derniers echantillons. L'ecran se met a jour tout seul toutes les 10 s et affiche
// l'horloge + la batterie dans la barre de titre, l'etat reseau en pied
// de page.
//
//   Back bref   : refresh complet
//   Back long   : reglage de l'heure (ecran dedie)
//   Power court : veille    Power long : extinction

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>

#include "battery.h"
#include "buttons.h"
#include "epd.h"
#include "gfx.h"
#include "i2c_bus.h"
#include "net.h"
#include "power.h"
#include "rtc.h"

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "main";

#define LOOP_TICK_MS    20
#define POWER_SHORT_MS  1200 // seuil veille / extinction
#define WAKE_HOLD_MS      800 // appui requis pour confirmer un reveil
#define IDLE_SLEEP_MS  300000 // veille automatique (5 min)
#define BACK_LONG_MS    1200 // appui long Back : reglage de l'heure
#define UI_PERIOD_MS    10000 // maj auto de la page affichee

#define TITLE_BAR_H   44
#define VALUE_SCALE    30 // chiffres geants (~150x210 px par chiffre)
#define VALUE_Y       130
#define UNIT_SCALE      6
#define UNIT_Y        360
#define FOOT_Y        (EPD_HEIGHT - 30)

// ---------------------------------------------------------------------------
// Pages
// ---------------------------------------------------------------------------

typedef enum {
    PAGE_TANK_TOP = 0, // temp3 : haut de ballon
    PAGE_TANK_BOTTOM,  // temp2 : bas de ballon
    PAGE_EXCHANGE,     // temp4 : echangeur
    PAGE_ROOF,         // temp1 : toit
    PAGE_PUMP,         // pump1 : vitesse de pompe
    PAGE_COUNT
} page_t;

static const char *PAGE_TITLES[PAGE_COUNT] = {
    "TEMP HAUT BALLON",
    "TEMP BAS BALLON",
    "TEMP ECHANGEUR",
    "TEMP TOIT",
    "VITESSE POMPE",
};

// ---------------------------------------------------------------------------
// Dessin
// ---------------------------------------------------------------------------

static void draw_page(page_t page)
{
    net_metrics_t m;
    net_metrics_snapshot(&m);

    char value[16];
    const char *unit;
    if (m.data_valid) {
        switch (page) {
        case PAGE_TANK_TOP:    snprintf(value, sizeof(value), "%.1f", m.temp[2]); break;
        case PAGE_TANK_BOTTOM: snprintf(value, sizeof(value), "%.1f", m.temp[1]); break;
        case PAGE_EXCHANGE:    snprintf(value, sizeof(value), "%.1f", m.temp[3]); break;
        case PAGE_ROOF:       snprintf(value, sizeof(value), "%.1f", m.temp[0]); break;
        default:               snprintf(value, sizeof(value), "%.0f", m.pump); break;
        }
        unit = (page == PAGE_PUMP) ? "%" : "degC";
    } else {
        snprintf(value, sizeof(value), "--.-");
        unit = (page == PAGE_PUMP) ? "%" : "degC";
    }

    gfx_fill(GFX_WHITE);

    // Barre de titre : nom de la page + horloge + batterie
    gfx_rect_fill(0, 0, EPD_WIDTH, TITLE_BAR_H, GFX_BLACK);
    int tw;
    gfx_text_bounds(3, strlen(PAGE_TITLES[page]), &tw, NULL);
    int tx = (EPD_WIDTH - tw) / 2;
    if (tx < 12) {
        tx = 12;
    }
    gfx_text(tx, 12, 3, GFX_WHITE, PAGE_TITLES[page]);

    struct tm now;
    char info[48];
    if (bm8563_get_time(&now) == 0) {
        snprintf(info, sizeof(info), "%02d:%02d", now.tm_hour, now.tm_min);
    } else {
        snprintf(info, sizeof(info), "--:--");
    }
    battery_status_t bat;
    if (battery_read(&bat) == 0 && bat.valid) {
        int len = strlen(info);
        snprintf(info + len, sizeof(info) - len, "  %d%% %s",
                 bat.percent, bat.charging ? "C" : "");
    }
    int iw;
    gfx_text_bounds(2, strlen(info), &iw, NULL);
    gfx_text(EPD_WIDTH - iw - 10, 16, 2, GFX_WHITE, info);

    // Valeur geante centree
    int vw;
    gfx_text_bounds(VALUE_SCALE, strlen(value), &vw, NULL);
    gfx_text((EPD_WIDTH - vw) / 2, VALUE_Y, VALUE_SCALE, GFX_BLACK, value);

    // Unite centree sous la valeur
    int uw;
    gfx_text_bounds(UNIT_SCALE, strlen(unit), &uw, NULL);
    gfx_text((EPD_WIDTH - uw) / 2, UNIT_Y, UNIT_SCALE, GFX_BLACK, unit);

    // Pied de page : page, etat reseau (moyenne sur n echantillons), aide
    char foot[40];
    snprintf(foot, sizeof(foot), "Page %d/%d", page + 1, (int)PAGE_COUNT);
    gfx_text(8, FOOT_Y, 2, GFX_BLACK, foot);

    snprintf(foot, sizeof(foot), "W:%s M:%s N:%s n:%d/15",
             m.wifi_ok ? "OK" : "--", m.mqtt_ok ? "OK" : "--",
             net_time_synced() ? "OK" : "--", m.samples);
    int fw;
    gfx_text_bounds(2, strlen(foot), &fw, NULL);
    gfx_text((EPD_WIDTH - fw) / 2, FOOT_Y, 2, GFX_BLACK, foot);

    gfx_text(540, FOOT_Y, 2, GFX_BLACK, "Back long:heure");
}

static void show_page(page_t page)
{
    draw_page(page);
    epd_partial_refresh(gfx_fb(), 0, 0, EPD_WIDTH, EPD_HEIGHT);
}

// ---------------------------------------------------------------------------
// Reglage de l'heure (appui long sur Back)
// ---------------------------------------------------------------------------

typedef enum {
    FIELD_HH = 0, FIELD_MM, FIELD_SS, FIELD_DD, FIELD_MO, FIELD_YY, FIELD_COUNT
} clock_field_t;

// Jour de semaine (algorithme de Sakamoto), 0 = dimanche.
static int day_of_week(int y, int m, int d)
{
    static const int t[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    if (m < 3) {
        y -= 1;
    }
    return (y + y / 4 - y / 100 + y / 400 + t[m - 1] + d) % 7;
}

static void clock_adjust(clock_field_t field, struct tm *t, int delta)
{
    int *value;
    int min, max;
    switch (field) {
    case FIELD_HH: value = &t->tm_hour; min = 0; max = 23; break;
    case FIELD_MM: value = &t->tm_min;  min = 0; max = 59; break;
    case FIELD_SS: value = &t->tm_sec;  min = 0; max = 59; break;
    case FIELD_DD: value = &t->tm_mday; min = 1; max = 31; break;
    case FIELD_MO: value = &t->tm_mon;   min = 0; max = 11; break;
    default:       value = &t->tm_year; min = 120; max = 199; break; // 2020-2099
    }
    *value += delta;
    if (*value < min) {
        *value = max;
    } else if (*value > max) {
        *value = min;
    }
}

// Dessine le champ avec surlignage si selectionne, renvoie x avance.
static int clock_field_text(int x, int y, int scale, bool selected,
                            const char *label)
{
    int w, h;
    gfx_text_bounds(scale, strlen(label), &w, &h);
    if (selected) {
        gfx_rect_fill(x - 2, y - 2, w + 4, h + 4, GFX_BLACK);
        gfx_text(x, y, scale, GFX_WHITE, label);
    } else {
        gfx_text(x, y, scale, GFX_BLACK, label);
    }
    return x + w;
}

static void clock_draw(const struct tm *t, clock_field_t field)
{
    char buf[12];
    gfx_fill(GFX_WHITE);

    gfx_rect_fill(0, 0, EPD_WIDTH, TITLE_BAR_H, GFX_BLACK);
    gfx_text(12, 8, 3, GFX_WHITE, "REGLAGE HEURE");

    int y = 130;
    int x = 150;
    snprintf(buf, sizeof(buf), "%02d", t->tm_hour);
    x = clock_field_text(x, y, 5, field == FIELD_HH, buf);
    x = gfx_text(x, y, 5, GFX_BLACK, " : ");
    snprintf(buf, sizeof(buf), "%02d", t->tm_min);
    x = clock_field_text(x, y, 5, field == FIELD_MM, buf);
    x = gfx_text(x, y, 5, GFX_BLACK, " : ");
    snprintf(buf, sizeof(buf), "%02d", t->tm_sec);
    clock_field_text(x, y, 5, field == FIELD_SS, buf);

    y = 240;
    x = 150;
    snprintf(buf, sizeof(buf), "%02d", t->tm_mday);
    x = clock_field_text(x, y, 5, field == FIELD_DD, buf);
    x = gfx_text(x, y, 5, GFX_BLACK, " / ");
    snprintf(buf, sizeof(buf), "%02d", t->tm_mon + 1);
    x = clock_field_text(x, y, 5, field == FIELD_MO, buf);
    int wslash;
    gfx_text_bounds(5, 3, &wslash, NULL);
    gfx_text(x, y, 5, GFX_BLACK, " / ");
    snprintf(buf, sizeof(buf), "%04d", t->tm_year + 1900);
    clock_field_text(x + wslash, y, 5, field == FIELD_YY, buf);

    gfx_text(8, EPD_HEIGHT - 46, 2, GFX_BLACK,
             "Haut/Bas : +/-   Gauche/Droite : champ");
    gfx_text(8, EPD_HEIGHT - 22, 2, GFX_BLACK,
             "Confirm : suivant/valider   Back : annuler");
}

// Mode bloquant de reglage. Renvoie true si l'heure a ete reglee.
static bool run_clock_set(void)
{
    struct tm t;
    if (bm8563_get_time(&t) != 0) {
        memset(&t, 0, sizeof(t));
        t.tm_hour = 12;
        t.tm_mday = 1;
        t.tm_mon = 0;
        t.tm_year = 126; // 2026
    }

    clock_field_t field = FIELD_HH;
    bool redraw = true;
    bool validate = false;
    bool done = false;

    while (!done) {
        button_t event = buttons_poll_event();
        switch (event) {
        case BTN_UP:
        case BTN_DOWN:
            clock_adjust(field, &t, event == BTN_UP ? 1 : -1);
            redraw = true;
            break;
        case BTN_LEFT:
            field = (field == FIELD_HH) ? FIELD_YY : (clock_field_t)(field - 1);
            redraw = true;
            break;
        case BTN_RIGHT:
        case BTN_CONFIRM:
            if (event == BTN_CONFIRM && field == FIELD_YY) {
                validate = true;
                done = true;
            } else {
                field = (clock_field_t)((field + 1) % FIELD_COUNT);
                redraw = true;
            }
            break;
        case BTN_BACK:
            done = true; // annule
            break;
        default:
            break;
        }

        if (redraw) {
            redraw = false;
            clock_draw(&t, field);
            epd_partial_refresh(gfx_fb(), 0, 0, EPD_WIDTH, EPD_HEIGHT);
        }

        vTaskDelay(pdMS_TO_TICKS(LOOP_TICK_MS));
    }

    if (validate) {
        t.tm_wday = day_of_week(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday);
        if (bm8563_set_time(&t) == 0) {
            ESP_LOGI(TAG, "heure reglee : %04d-%02d-%02d %02d:%02d:%02d",
                     t.tm_year + 1900, t.tm_mon + 1, t.tm_mday,
                     t.tm_hour, t.tm_min, t.tm_sec);
            return true;
        }
        ESP_LOGE(TAG, "echec d'ecriture RTC");
    }
    return false;
}

// ---------------------------------------------------------------------------
// Sommeil
// ---------------------------------------------------------------------------

static void goto_sleep(bool shutdown)
{
    gfx_fill(GFX_WHITE);
    gfx_text(EPD_WIDTH / 2 - 180, EPD_HEIGHT / 2 - 30, 4, GFX_BLACK,
             shutdown ? "EXTINCTION" : "VEILLE...");
    gfx_text(EPD_WIDTH / 2 - 190, EPD_HEIGHT / 2 + 30, 2, GFX_BLACK,
             shutdown ? "Appui power pour rallumer" : "Appui power ~1s pour reveiller");
    epd_full_refresh(gfx_fb());
    epd_sleep();
    if (shutdown) {
        power_shutdown();
    } else {
        power_deep_sleep();
    }
}

// Au reveil deep sleep : confirme l'appui (sinon retour au sommeil).
static void confirm_wake_or_resleep(void)
{
    int held_ms = 0;
    while (buttons_pressed(BTN_POWER) && held_ms < WAKE_HOLD_MS) {
        vTaskDelay(pdMS_TO_TICKS(20));
        held_ms += 20;
    }
    if (held_ms < WAKE_HOLD_MS) {
        ESP_LOGI(TAG, "appui power trop bref, retour au sommeil");
        power_deep_sleep();
    }
    while (buttons_pressed(BTN_POWER)) {
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

// ---------------------------------------------------------------------------
// Boucle principale
// ---------------------------------------------------------------------------

static void handle_power_button(void)
{
    int held_ms = 0;
    vTaskDelay(pdMS_TO_TICKS(60)); // laisse passer les rebonds
    while (buttons_pressed(BTN_POWER)) {
        vTaskDelay(pdMS_TO_TICKS(20));
        held_ms += 20;
    }
    ESP_LOGI(TAG, "power relache apres %d ms", held_ms);
    if (held_ms >= POWER_SHORT_MS) {
        goto_sleep(true); // extinction
    } else if (held_ms > 0) {
        goto_sleep(false); // veille
    }
}

void app_main(void)
{
    // Ordre critique : latch d'alimentation AVANT tout le reste.
    power_latch_init();

    bool woke = power_woken_from_deep_sleep();
    if (woke) {
        confirm_wake_or_resleep();
    }

    ESP_LOGI(TAG, "Xteink X4C demo solaire MQTT (reveil: %d)", woke);

    buttons_init();
    if (epd_init() != 0) {
        ESP_LOGE(TAG, "init ecran echoue : veille de securite");
        power_deep_sleep();
    }

    // Peripheriques I2C : jauge CW2017 + RTC BM8563 (non bloquants si absents)
    if (i2c_bus_init() == 0) {
        battery_init();
        bm8563_init();
    }
    battery_status_t bat;
    if (battery_read(&bat) == 0 && bat.valid) {
        ESP_LOGI(TAG, "batterie : %d%% %d mV, charge %s",
                 bat.percent, bat.mv, bat.charging ? "en cours" : "non");
    } else {
        ESP_LOGW(TAG, "jauge CW2017 indisponible");
    }
    struct tm now;
    if (bm8563_get_time(&now) == 0) {
        ESP_LOGI(TAG, "RTC : %04d-%02d-%02d %02d:%02d:%02d",
                 now.tm_year + 1900, now.tm_mon + 1, now.tm_mday,
                 now.tm_hour, now.tm_min, now.tm_sec);
    } else {
        ESP_LOGW(TAG, "RTC non fiable ou indisponible");
    }

    // WiFi + MQTT (asynchrone : les valeurs arrivent dans les secondes qui
    // suivent, l'ecran affiche --.- jusque-la)
    net_init();

    page_t page = PAGE_TANK_TOP;

    // Premier affichage : refresh complet
    draw_page(page);
    epd_full_refresh(gfx_fb());

    int idle_ms = 0;
    int ui_ms = 0;
    bool ntp_applied = false; // heure NTP reportee dans la RTC ?
    while (1) {
        button_t event = buttons_poll_event();

        if (event == BTN_POWER) {
            handle_power_button();
            idle_ms = 0;
            ui_ms = 0;
            continue;
        }

        switch (event) {
        case BTN_UP:
        case BTN_LEFT:
            page = (page == PAGE_TANK_TOP) ? (page_t)(PAGE_COUNT - 1)
                                          : (page_t)(page - 1);
            show_page(page);
            idle_ms = 0;
            ui_ms = 0;
            break;
        case BTN_DOWN:
        case BTN_RIGHT:
        case BTN_CONFIRM:
            page = (page_t)((page + 1) % PAGE_COUNT);
            show_page(page);
            idle_ms = 0;
            ui_ms = 0;
            break;
        case BTN_BACK: {
            // Court : refresh complet ; long : reglage de l'heure
            int held_ms = 0;
            vTaskDelay(pdMS_TO_TICKS(60));
            while (buttons_pressed(BTN_BACK)) {
                vTaskDelay(pdMS_TO_TICKS(20));
                held_ms += 20;
            }
            if (held_ms >= BACK_LONG_MS) {
                run_clock_set();
            }
            draw_page(page);
            epd_full_refresh(gfx_fb());
            idle_ms = 0;
            ui_ms = 0;
            break;
        }
        default:
            break;
        }

        // Report unique de l'heure NTP dans la RTC BM8563 (fuseau Paris)
        if (!ntp_applied && net_time_synced()) {
            time_t nowt = time(NULL);
            struct tm loc;
            localtime_r(&nowt, &loc);
            if (bm8563_set_time(&loc) == 0) {
                ntp_applied = true;
                ESP_LOGI(TAG, "heure NTP appliquee a la RTC : %04d-%02d-%02d %02d:%02d:%02d",
                         loc.tm_year + 1900, loc.tm_mon + 1, loc.tm_mday,
                         loc.tm_hour, loc.tm_min, loc.tm_sec);
            }
        }

        // Mise a jour periodique de la page affichee (valeur + horloge)
        ui_ms += LOOP_TICK_MS;
        if (ui_ms >= UI_PERIOD_MS) {
            ui_ms = 0;
            show_page(page);
        }

        idle_ms += LOOP_TICK_MS;
        if (idle_ms >= IDLE_SLEEP_MS) {
            ESP_LOGI(TAG, "inactivite : veille auto");
            goto_sleep(false);
        }

        vTaskDelay(pdMS_TO_TICKS(LOOP_TICK_MS));
    }
}
