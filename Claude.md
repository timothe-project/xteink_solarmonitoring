# Xteink X4C — firmware alternatif

## Objectif du projet

Développer un firmware alternatif (ESP-IDF, C) pour la liseuse e-paper
**Xteink X4 v2 Classic** (« 4C », vendue sous le nom Xteink/阅星瞳).
La démo courante : un monitoring solaire thermique à 4 écrans
(température haut/bas de ballon, vitesse de pompe, température toit),
valeur géante centrée, navigation par boutons, horloge + batterie
affichées, mise en veille/extinction sur le bouton power.

## Matériel (X4 v2 Classic, ESP32-S3)

| Élément | Valeur |
|---|---|
| MCU | ESP32-S3 (flash 16 Mo, PSRAM octal — non utilisée pour l'instant) |
| Écran | E-ink 800x480, SPI 10 MHz, contrôleur **UC8179 / UC8279 / SSD1677 selon le lot** |
| SCLK / MOSI / CS / DC / RST / BUSY | GPIO12 / GPIO11 / GPIO13 / GPIO14 / GPIO10 / GPIO18 |
| Boutons (actifs bas) | Up=GPIO7, Down=GPIO0, Left=GPIO5, Right=GPIO2, Confirm=GPIO8, Back=GPIO9, Power=GPIO3 |
| Power latch | GPIO1, **actif HAUT** : à mettre HIGH dès le boot, sinon la carte se coupe sur batterie |
| Statut charge | GPIO21 |
| Jauge batterie | CW2017, I2C 0x63 (SDA=GPIO39, SCL=GPIO38, 400 kHz) |
| RTC | BM8563, I2C 0x51 |
| microSD | SDMMC 1 bit : CLK=GPIO41, CMD=GPIO42, DAT0=GPIO40, rail GPIO6 actif bas |
| GPIO4 | Inutilisé |

La 4C n'est **pas** le X4 original (ESP32-C3, boutons sur ADC) ni le X4 Pro
(tactile) : les brochages et firmwares sont incompatibles.

### Contrôleur d'écran : variantes et détection

Le lot de production détermine le contrôleur : UC8179, UC8279 ou SSD1677.
**Cette carte : UC8279, variante 0x68 (ZHX)**, identifié au boot par le probe
3 octets (lecture 0x70 après reset, cf. `epd_bus.c`, portage du
`X4ClassicDisplayProbe` de papyrix) :

- ids `0x01`/`0x40` → UC8179 ; `0x02`/`0x03`/`0x41`/`0x42`/`0x67-0x69` →
  UC8279 ; pas de réponse → SSD1677 (fallback).

Points clés du pilote UC8279 (validés sur cette carte) :

- BUSY **BAS = occupé** (inverse du SSD16xx) ; TRES 800x600, la zone visible
  occupe les gates 120..599 (GATE_OFFSET=120) ;
- ordre d'envoi : 120 lignes vides (0xFF), puis les 480 lignes haut -> bas
  (différent de l'UC8179 qui envoie bas -> haut sans offset !) ;
- refresh complet : DTM2=frame, DTM1=0xFF, CDI 0x97, TSSET 0x1E, PON,
  PSR {0x17,0x4D} (LUT OTP), DRF ; puis DTM1=frame (plan « ancien ») ;
- refresh rapide (différentiel) : DTM2=frame, CDI 0xD7, TSSET 0x5A, PFS 0x20,
  gate scan 0x02, PON, fenêtre partielle y 120..599, PSR {0x17,0x4D}, DRF.
  Il rafraîchit tout l'écran (pas d'optimisation rectangulaire — les appuis
  bouton redessinent l'image entière avec LUT rapide).
- sleep : POF puis DSLP (0x07, 0xA5) ; seul un reset HW le réveille.

## Contraintes critiques

1. **Power latch (GPIO1)** : monter HIGH dans les premières instructions de
   `app_main`. En deep sleep, le maintenir avec `gpio_hold_en` (de même que
   RST écran GPIO10 et le rail microSD GPIO6 à HIGH = OFF) ; réveil par le
   bouton power (GPIO3, actif bas) via ext1. Extinction réelle = relâcher
   le latch (GPIO1 LOW). Validé : en deep sleep l'USB-Serial/JTAG disparaît
   (le port `/dev/ttyACM0` n'existe plus tant que la carte dort) ; réveil
   par appui power ~1 s confirmé.
2. **Persistance des `gpio_hold`** : les pad holds actifs au moment du
   deep sleep **survivent au reset/réveil**. Au boot, `power_latch_init()`
   fait `gpio_hold_dis()` sur GPIO1 et GPIO6 avant de les piloter, sinon le
   rail SD reste OFF et le montage échoue (le probe écran libère déjà RST).
   Les pins du hold doivent TOUS être des RTC GPIO (0-21 sur S3).
2. **NVS usine (0x9000, 0x5000)** : ne jamais effacer la flash entière.
   Sauvegarde complète faite : `backup/factory_full_16MB.bin` (16 Mo).
   NB : la région 0x9000 contient en fait un magasin clé/valeur propriétaire
   du firmware usine (calibrations `adcOK`, `cal_data`, etc.), pas une NVS
   ESP-IDF (aucune page au format `SNmd`) ; `hw_calib/screenType` n'y figure
   pas — d'où le probe au boot.
3. **Strapping pins** : GPIO0 (Down) et GPIO3 (Power) sont des broches de
   strapping — un bouton maintenu pendant un reset peut perturber le boot.
4. **Partition table** : la table usine de cette carte diffère de la doc
   papyrix — factory 0x10000 (0x7E0000), ota_0 0x7F0000 (0x7E0000), spiffs
   0xFD0000, coredump 0xFE4000, et **aucune partition labelisée**. Le projet
   utilise la table standard 16 Mo de papyrix (`partitions.csv` : nvs 0x9000,
   otadata 0xE000, ota_0 0x10000, ota_1 0x650000, storage, coredump
   0xFF0000) ; l'app usine est écrasée, la NVS usine est intacte.
5. Certains lots (AliExpress) **verrouillent le flash USB** : celui-ci n'est
   pas verrouillé (flash esptool OK).
6. Temps réel FreeRTOS : tick à 10 ms par défaut — `vTaskDelay(pdMS_TO_TICKS(2))`
   vaut 0. Toute attente avec budget de temps doit compter des ticks
   (`xTaskGetTickCount`), jamais les itérations de boucle.
7. Le moniteur série garde le port ouvert : arrêter `idf.py monitor` avant
   de flasher (`idf.py flash` echoue avec « port busy » sinon).

## Toolchain

- ESP-IDF v5.5.6, cible `esp32s3`. Activation (venv EIM, pas `export.sh`) :

```sh
source ~/.espressif/tools/activate_idf_v5.5.6.sh
idf.py build
idf.py -p /dev/ttyACM0 flash monitor    # USB-Serial/JTAG de la S3
```

## Architecture

```
main/
  main.c       Demo solaire : 5 pages (temp haut/bas ballon, echangeur,
               toit, pompe), valeur geantee centree, navigation par
               boutons, reglage heure (Back long), veille/extinction
  epd.c/.h     Probe controleur + dispatch vers le pilote correspondant
  epd_bus.c/.h Bus SPI, GPIO, reset, attente BUSY, probe 3 octets
  epd_ssd1677.c  Pilote SSD1677 (GxEPD2 GDEQ0426T82, fallback si probe muet)
  epd_uc.c     Pilotes UC8179/UC8279 (portage papyrix/FreeInk)
  gfx.c/.h     Framebuffer 1bpp 800x480 : fill, rect, texte 5x7
  font5x7.h    Police ASCII 5x7 (Adafruit GFX, BSD)
  buttons.c/.h 7 boutons GPIO actifs bas, anti-rebond, events
  power.c/.h   Latch GPIO1, deep sleep (hold GPIO1+GPIO10, ext1 GPIO3), off
  i2c_bus.c/.h Bus I2C partagé SDA=39 SCL=38 400 kHz
  battery.c/.h Jauge CW2017 (0x63, lecture seule) + charge GPIO21 actif haut
  rtc.c/.h     RTC BM8563 (0x51, clone PCF8563, fonctions bm8563_*)
  storage.c/.h microSD : SDMMC 1 bit (CLK=41, CMD=42, D0=40), rail GPIO6 actif bas
  net.c/.h     WiFi station + MQTT (identifiants dans main/secrets.h),
               parsing JSON (cJSON), moyenne glissante 15 echantillons
```

### Réseau (WiFi + MQTT)

- **Identifiants dans `main/secrets.h`** (ignoré par git, gabarit :
  `main/secrets.example.h`) : `WIFI_SSID` (attention à la casse du SSID,
  cf. secrets.h), `WIFI_PASS`, `MQTT_URI`, `MQTT_USER`, `MQTT_PASS`,
  `MQTT_TOPIC`.
- Code pays WiFi : **FR** appliqué après `esp_wifi_start()` (défaut 1-11,
  les box FR peuvent être sur canal 12/13).
- MQTT : topic d'état défini dans `main/secrets.h` (`MQTT_TOPIC`),
  JSON :
  `{"device_id":"solarpanel","energy":...,"temp1":...,"temp2":...,
  "temp3":...,"temp4":...,"pump1":...,"wifi":...}`.
  Mapping : temp1=toit, temp2=bas ballon, temp3=haut ballon, temp4=échangeur,
  pump1=vitesse de pompe (%). Moyenne glissante sur 15 échantillons
  (`net_metrics_snapshot()`).
- **NTP** : SNTP vers les serveurs du menuconfig (défaut `pool.ntp.org`,
  `time.google.com`, `time.cloudflare.com`, mode poll). Fuseau
  **Europe/Paris** via la TZ POSIX `"CET-1CEST,M3.5.0,M10.5.0/3"`
  (`setenv("TZ",...)+tzset()`, gère le passage heure d'été/hiver
  automatiquement). Dès que `net_time_synced()` est vrai (date >= 2025),
  la boucle principale reporte l'heure locale dans la RTC BM8563 (une
  fois par boot) — l'horloge affichée est donc juste dès la première
  minute après connexion. L'écran de réglage manuel (Back long) reste
  utilisable hors ligne.
- **Secrets hors git** : `main/secrets.h` (ignoré, gabarit
  `main/secrets.example.h`) ; le build échoue avec un message clair
  (`#error`) si le fichier est absent. Le `sdkconfig` (ignoré aussi)
  ne contient plus que le non-secret (NTP, TZ).
- Le scan de diagnostic WiFi doit être fait **avant** la première connexion
  (« STA is connecting, scan are not allowed » sinon) : géré dans `net_init()`.
- **NVS** : partition déplacée à 0xC90000 (voir partitions.csv) car la
  région 0x9000 contient le magasin clés/valeurs usine. Si la partition
  NVS contient du binaire non-NVS, la librairie **crashe** (pas d'erreur) :
  `net_init()` vérifie le magic NVS et n'efface qu'une seule fois.
- Pile de la tâche main portée à 10 Ko (`CONFIG_ESP_MAIN_TASK_STACK_SIZE`)
  : l'init WiFi+scan+MQTT+NVS déborde la pile par défaut.

### CW2017 (jauge batterie)

Lecture **uniquement** (la doc papyrix impose de ne pas reprogrammer
BATINFO ni redémarrer la jauge sur Classic — le profil usine tourne).
Registres : VERSION 0x00 (`(v & 0xFD) == 0x0D` = active), VCELL 0x02
(mV = `((raw & 0x3FFF) * 5 + 8) >> 4`), SOC 0x04 (octet haut = % entier,
plausibilité ≤ 100), MODE 0x08 (= 0x00 en marche). Statut charge :
GPIO21, **haut = en charge** (profil papyrix X4C). Validé matériel :
100 % / 4373 mV, charge détectée sur USB.

### BM8563 (RTC)

Clone PCF8563. Registres : statut1 0x00 (lecture dispo), secondes 0x02 →
7 octets BCD (s, min, h, jour, jour_sem, mois, année+2000) ; bit7 de
secondes = VL (horloge non fiable → lecture invalidée) ; timer control
0x0E mis à 0 à l'init. Lecture/écriture via `bm8563_{init,get_time,set_time}`
(ne pas nommer une fonction `rtc_*` : collision avec l'IDF). Validé
matériel : horloge cohérente, l'heure usine est conservée par la pile RTC.
La démo règle l'heure par appui long sur Confirm (UI à 6 champs, jour de
semaine calculé par l'algorithme de Sakamoto).

### microSD (SDMMC 1 bit)

Brochage : CLK=GPIO41, CMD=GPIO42, D0=GPIO40, rail GPIO6 **actif bas**
(0 = alimenté). Montage FAT sur `/sdcard` via `esp_vfs_fat_sdmmc_mount`
(bus 1 bit, pull-ups internes, 250 ms de démarrage après rail ON ;
démons montage + rail OFF avant la veille). Validé : carte 16 Go montée,
listing racine. Le rail est maintenu OFF (GPIO6 haut) pendant le deep
sleep. En cas de démontage, `esp_vfs_fat_sdcard_unmount(path, card)`.

### UI

Police 5x7 avec facteur d'échelle entier (`gfx_text`). Sur ce 4,26" à
220 ppp : échelle 2 pour les textes normaux (~66 car. max par ligne),
échelle 30 pour les valeurs géantes de la démo solaire (~150x210 px par
chiffre — limite : 4 caractères tiennent dans les 800 px jusqu'à
l'échelle 33). Pas de `°`, accents ni caractères étendus dans la police
(`degC` à la place).

## Roadmap

1. [x] Démo écran + boutons + mise en veille (validée sur matériel)
2. [x] Détection auto du contrôleur + support UC8179/UC8279 (UC8279 0x68 validé)
3. [x] Jauge CW2017 (batterie %, mV, charge) — validée sur matériel
4. [x] RTC BM8563 (lecture/écriture heure) — validée sur matériel
5. [x] microSD SDMMC 1 bit (carte 16 Go ASTC montée, listing racine) — validée
6. [x] Réglage de l'heure par boutons (appui long Back) — validé
7. [x] Démo monitoring solaire : 5 pages valeur géantes (validé)
8. [x] WiFi + MQTT + moyenne glissante 15 — validé sur matériel
9. [x] NTP serveurs publics + fuseau Europe/Paris + report RTC — validé
10. [ ] Page « energy » cumulée, graphes de température (historique)
11. [ ] Refresh partiel rectangulaire côté UC8279
12. [ ] Gestion d'erreur réseau plus fine (reprise après veille, rétro-visuel)

## Sources matérielles

- bigbag/papyrix-reader — `docs/x4-classic-specifications.md` (brochage 4C,
  partitions, deep sleep) et `lib/EInkDisplay` (pilotes UC8179/UC8279, probe
  X4 Classic, portés dans ce projet) : https://github.com/bigbag/papyrix-reader
- ZinggJM/GxEPD2 — `src/gdeq/GxEPD2_426_GDEQ0426T82.*` (séquences SSD1677 du
  panneau 4,26" 800x480) : https://github.com/ZinggJM/GxEPD2
- CidVonHighwind/xteink-x4-sample (comportement boutons/power du X4 original) :
  https://github.com/CidVonHighwind/xteink-x4-sample
- sunwoods/Xteink-X4 (schémas) : https://github.com/sunwoods/Xteink-X4
- bitbank2/bb_epaper (données matériel X4) : https://github.com/bitbank2/bb_epaper
- Site constructeur : https://www.xteink.com

## Conventions

- Code C ESP-IDF, commentaires et doc en français.
- Pas de modification du brochage sans vérification croisée avec papyrix
  (risk matériel). Tout changement de cible (X4 original / Pro) implique un
  port complet du pilote.
