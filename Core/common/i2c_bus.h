#ifndef I2C_BUS_H
#define I2C_BUS_H

#include "stm32f4xx_hal.h"

/* Inicia I2C1 compartido por RTC y OLED a 100 kHz en PB8/PB9. */
void i2c_bus_init(void);

/* Devuelve el mismo handle para que todos los dispositivos compartan I2C1. */
I2C_HandleTypeDef *i2c_bus_handle(void);

#endif
