// Bus SPI/GPIO commun pour les pilotes e-ink + probe de detection
// du controleur (portage du X4ClassicDisplayProbe de papyrix).
#ifndef EPD_BUS_H
#define EPD_BUS_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

// Brochage X4C
#define EPD_PIN_SCLK 12
#define EPD_PIN_MOSI 11
#define EPD_PIN_CS   13
#define EPD_PIN_DC   14
#define EPD_PIN_RST  10
#define EPD_PIN_BUSY 18

// Initialisation du bus SPI et des GPIO (apres le probe).
void epd_bus_init(void);

// Ecriture d'une commande / de donnees.
void epd_bus_cmd(uint8_t cmd);
void epd_bus_data(const uint8_t *data, size_t len);

// Reset materiel : RST bas 20 ms puis haut, attente 20 ms.
void epd_bus_reset(void);

// Attente BUSY : renvoie true si le niveau attendu est atteint a temps.
// SSD16xx : BUSY HAUT = occupe. UC81xx/82xx : BUSY BAS = occupe.
bool epd_bus_wait_level(int level, uint32_t timeout_ms);

// Attente UC8xxx : le busy s'abaisse (assertion) puis remonte (fin).
bool epd_bus_wait_uc_busy(uint32_t timeout_ms);

// Probe controleur : renvoie le 3e octet de la lecture 0x70 (0 = pas de
// reponse SSD/UC non identifiee). A appeler AVANT epd_bus_init() ; les
// broches sont remises en entree a la fin.
uint8_t epd_bus_probe_id(uint8_t out[3]);

#endif // EPD_BUS_H
