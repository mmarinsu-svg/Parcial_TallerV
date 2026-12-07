#ifndef MCO_H
#define MCO_H

#include <stdint.h>

/* Configura la salida MCO1 en PA8 con PLLCLK y divisor 1. */
void mco_init(void);

/* Selecciona HSI, LSE o PLLCLK; devuelve 0 si el nombre no es válido. */
uint8_t mco_set_source(const char *source_name);

/* Acepta los divisores MCO de 1 a 5; devuelve 0 fuera del rango. */
uint8_t mco_set_divider(uint32_t divider);

/* Consultas usadas por status para informar configuración y frecuencia. */
const char *mco_source_name(void);
uint32_t mco_source_frequency_hz(void);
uint32_t mco_divider(void);
uint32_t mco_output_frequency_hz(void);
uint32_t mco_sysclk_frequency_hz(void);

#endif
