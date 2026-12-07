#ifndef WS2812_H
#define WS2812_H

#include <stdint.h>

/* Inicializa PB12 como DATA y prepara DWT para medir los pulsos. */
void ws2812_init(void);

/* Ajusta color base y brillo digital, ambos en el rango 0..255. */
void ws2812_set_rgb(uint8_t red, uint8_t green, uint8_t blue);
void ws2812_set_brightness(uint8_t brightness);
void ws2812_turn_off(void);
/* Enciende los primeros 0..4 píxeles en verde para indicar el puntaje del juego. */
void ws2812_set_score(uint8_t score);

/* Transmite el frame pendiente; llamar repetidamente desde app_loop(). */
void ws2812_update(void);

/* Valores actuales para los comandos status y la pantalla OLED. */
uint8_t ws2812_red(void);
uint8_t ws2812_green(void);
uint8_t ws2812_blue(void);
uint8_t ws2812_brightness(void);

#endif
