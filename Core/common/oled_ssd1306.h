#ifndef OLED_SSD1306_H
#define OLED_SSD1306_H

#include <stdint.h>
#include "rtc_sd3078.h"

/* Inicializa I2C1/PB8-PB9 y busca la OLED SSD1306 en 0x3C o 0x3D. */
uint8_t oled_ssd1306_init(void);

/* Muestra joystick, estado WS2812B, RTC con identidad o juego. */
void oled_ssd1306_show_joystick(uint16_t x, uint16_t y);
void oled_ssd1306_show_led(uint8_t red, uint8_t green,
                           uint8_t blue, uint8_t brightness);
void oled_ssd1306_show_rtc(const rtc_datetime_t *date_time);
void oled_ssd1306_show_pong(uint8_t ball_x, uint8_t ball_y,
                            uint8_t paddle_y, uint8_t score, uint8_t finished);

#endif
