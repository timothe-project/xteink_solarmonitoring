// Bus I2C partage de la X4C : SDA=GPIO39, SCL=GPIO38, 400 kHz.
// Peripheriques : CW2017 (0x63), BM8563 (0x51).
#ifndef I2C_BUS_H
#define I2C_BUS_H

#include "driver/i2c_master.h"

// Initialise le bus (a appeler une fois). Renvoie 0 si OK.
int i2c_bus_init(void);

// Ajoute un peripherique sur le bus. Renvoie 0 si OK.
int i2c_bus_add_device(uint8_t addr_7bits, i2c_master_dev_handle_t *out_dev);

// Lecture/ecriture de registres 8 bits. Renvoient 0 si OK.
int i2c_read_reg(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t *buf, size_t len);
int i2c_write_reg(i2c_master_dev_handle_t dev, uint8_t reg, const uint8_t *buf, size_t len);

#endif // I2C_BUS_H
