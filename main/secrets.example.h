// Gabarit de configuration reseau SENSIBLE.
//
// NE PAS COMMITER ce fichier rempli : copier ce gabarit en
//   cp main/secrets.example.h main/secrets.h
// puis remplir les valeurs. main/secrets.h est ignore par git (.gitignore).
//
// Les parametres non sensibles (serveurs NTP, fuseau horaire) sont dans
// menuconfig : idf.py menuconfig > "Xteink X4C".

#ifndef SECRETS_H
#define SECRETS_H

// --- WiFi ---
#define WIFI_SSID "VOTRE_SSID"      // sensible a la casse
#define WIFI_PASS "votre_mot_de_passe"

// --- MQTT ---
#define MQTT_URI  "mqtt://broker.example.com:1883" // ou mqtts:// pour TLS
#define MQTT_USER "utilisateur"
#define MQTT_PASS "mot_de_passe"

// --- Topic d'etat du panneau solaire ---
#define MQTT_TOPIC "solarpanel/exemple/solarpanel/state"

#endif // SECRETS_H
