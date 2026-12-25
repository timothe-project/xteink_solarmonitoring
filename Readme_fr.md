# Xteink X4C — firmware alternatif (démo solaire)

> Guide opérationnel français (compilation, flash, configuration,
> dépannage). Pour une présentation du projet en anglais : voir
> [`README.md`](README.md).

Firmware ESP-IDF pour la liseuse e-paper Xteink X4 v2 Classic :
monitoring solaire thermique à 5 écrans (températures ballon haut/bas,
échangeur, toit, vitesse de pompe) alimenté en MQTT, horloge NTP
(Europe/Paris), batterie, et mise en veille.

## Prérequis

- ESP-IDF v5.5.6 installé via EIM (venv : `~/.espressif/tools/python/v5.5.6/venv`)
- La carte branchée en USB (`/dev/ttyACM0`, USB-Serial/JTAG de la S3)

## Compilation

```sh
source ~/.espressif/tools/activate_idf_v5.5.6.sh   # à faire dans CHAQUE nouveau shell
idf.py build
```

## Flasher

**Important** : la carte se met en veille toute seule après 5 min
d'inactivité. Quand elle dort, le port USB disparaît. Il faut la
réveiller avant de flasher :

1. Appuyer sur le bouton **power ~1-2 s** (la carte redémarre et le port
   `/dev/ttyACM0` réapparaît) ;
2. Si un `idf.py monitor` tourne, **l'arrêter d'abord** (Ctrl+] dans le
   moniteur) sinon le flash échoue avec « port busy » ;
3. Flasher :

```sh
idf.py -p /dev/ttyACM0 flash
```

Flash + moniteur série en une commande :

```sh
idf.py -p /dev/ttyACM0 flash monitor
```

## Moniteur série

```sh
idf.py -p /dev/ttyACM0 monitor
```

- Quitter : `Ctrl+]`
- Menu : `Ctrl+T` puis `Ctrl+H` (aide), `Ctrl+T` puis `Ctrl+R` (reset de la carte)

## Utilisation sur la carte

| Bouton | Action |
|---|---|
| Droite / Bas / Confirm | Écran suivant |
| Gauche / Haut | Écran précédent |
| Back bref | Refresh complet de l'écran |
| Back long (≥1,2 s) | Réglage de l'heure (champs surlignés) |
| Power court (<1,2 s) | Mise en veille (réveil : power ~1 s) |
| Power long (≥1,2 s) | Extinction réelle (coupe l'alimentation) |

## Configuration

### Identifiants WiFi / MQTT (fichier non commité)

Les secrets (SSID, mots de passe, broker, topic) vivent dans
`main/secrets.h`, **ignoré par git**. Un gabarit est fourni :

```sh
cp main/secrets.example.h main/secrets.h
# éditer main/secrets.h avec vos valeurs, puis :
idf.py build && idf.py -p /dev/ttyACM0 flash
```

Contenu de `secrets.h` : `WIFI_SSID` (sensible à la casse — le SSID
local est en majuscules), `WIFI_PASS`, `MQTT_URI` (ex.
`mqtt://broker:1883`), `MQTT_USER`, `MQTT_PASS`, `MQTT_TOPIC`.

### Paramètres non sensibles (menuconfig)

Serveurs NTP et fuseau horaire (TZ POSIX) se règlent via :

```sh
idf.py menuconfig   # menu « Xteink X4C »
```

Valeurs stockées dans `sdkconfig` (ignoré par git, régénéré depuis
`sdkconfig.defaults` + `main/Kconfig.projbuild`).

## Sauvegarde / restauration

Une sauvegarde complète du firmware usine (16 Mo) existe :
`backup/factory_full_16MB.bin`. Pour restaurer la carte d'origine :

```sh
source ~/.espressif/tools/activate_idf_v5.5.6.sh
python -m esptool --chip esp32s3 -p /dev/ttyACM0 -b 921600 \
    write_flash 0x0 backup/factory_full_16MB.bin
```

Pour refaire une sauvegarde :

```sh
python -m esptool --chip esp32s3 -p /dev/ttyACM0 -b 921600 \
    read_flash 0x0 0x1000000 backup/factory_full_16MB.bin
```

## Problèmes courants

| Symptôme | Cause / solution |
|---|---|
| `Could not open /dev/ttyACM0` | Carte en veille : réveiller par power ~1 s, ou moniteur déjà ouvert à arrêter |
| Flash échoue « port busy » | Arrêter `idf.py monitor` d'abord |
| Écran reste figé après flash | Vérifier le probe contrôleur dans les logs (`idf.py monitor`) |
| WiFi ne connecte pas | Vérifier le SSID exact (casse), mot de passe, canal (code pays FR déjà appliqué) |

Voir `Claude.md` pour la documentation matérielle complète (brochage,
contrôleurs d'écran, pièges matériels) et la roadmap du projet.
