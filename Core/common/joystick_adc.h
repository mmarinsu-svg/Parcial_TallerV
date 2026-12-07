#ifndef JOYSTICK_ADC_H
#define JOYSTICK_ADC_H

#include <stdint.h>

/* ADC1 12-bit: PA0/PA1, TIM3 TRGO, DMA circular para las lecturas vivas. */
void joystick_adc_init(void);

/* Devuelve la lectura más reciente de los dos canales, entre 0 y 4095. */
void joystick_adc_read(uint16_t *x, uint16_t *y);

/* Captura 512 muestras por canal a la tasa configurada y expone ambos arreglos. */
uint8_t joystick_adc_set_capture_rate(uint32_t samples_per_second);
uint32_t joystick_adc_capture_rate(void);
uint8_t joystick_adc_capture_start(void);
uint8_t joystick_adc_capture_service(void);
uint8_t joystick_adc_capture_is_running(void);
uint8_t joystick_adc_capture_is_available(void);
uint16_t joystick_adc_capture_x(uint16_t index);
uint16_t joystick_adc_capture_y(uint16_t index);

#endif
