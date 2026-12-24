// Reseau : WiFi station + client MQTT + moyenne glissante des metriques.
//
// WiFi   : SSID/mot de passe dans main/secrets.h (non commite)
// Broker : URI/identifiants dans main/secrets.h (non commite)
// Topic  : MQTT_TOPIC dans main/secrets.h
// JSON   : {"device_id":"solarpanel","energy":...,"temp1":...,"temp2":...,
//          "temp3":...,"temp4":...,"pump1":...,"wifi":...}
//   temp1 = toit, temp2 = bas ballon, temp3 = haut ballon, temp4 = echangeur,
//   pump1 = vitesse de pompe (%)
// Chaque metrique est moyennee sur les WINDOW_SIZE dernieres valeurs.
#ifndef NET_H
#define NET_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    bool wifi_ok;   // WiFi associe et IP obtenue
    bool mqtt_ok;   // client MQTT connecte
    bool data_valid; // au moins une valeur recue
    int samples;     // taille de fenetre courante (0..WINDOW_SIZE)
    float temp[4];  // temp1..temp4 (moyennes glissantes, degC)
    float pump;      // pump1 (moyenne glissante, %)
    float energy;    // energie cumulee (derniere valeur recue)
} net_metrics_t;

void net_init(void);

// Copie atomique des metriques moyennes.
void net_metrics_snapshot(net_metrics_t *out);

// True si l'heure systeme est synchronisee par NTP (annee >= 2025).
bool net_time_synced(void);

#endif // NET_H
