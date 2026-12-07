#include "oled_ssd1306.h"

#include "i2c_bus.h"
#include "stm32f4xx_hal.h"

#include <stdio.h>
#include <string.h>

#define OLED_WIDTH  128U
#define OLED_HEIGHT 64U
#define OLED_BYTES  (OLED_WIDTH * OLED_HEIGHT / 8U)
#define OLED_TIMEOUT_MS 100U

static I2C_HandleTypeDef *i2c1;
static uint8_t oled_address;
static uint8_t framebuffer[OLED_BYTES];

/* Prefijo 0x00: el byte siguiente se interpreta como comando SSD1306. */
static HAL_StatusTypeDef send_command(uint8_t command)
{
    uint8_t packet[2] = {0x00U, command};
    return HAL_I2C_Master_Transmit(i2c1, oled_address, packet,
                                   sizeof(packet), OLED_TIMEOUT_MS);
}

uint8_t oled_ssd1306_init(void)
{
    /* Los parámetros siguen a su comando; 0x20,0x02 usa direccionamiento por páginas. */
    static const uint8_t commands[] = {
        0xAE, 0xD5, 0x80, 0xA8, 0x3F, 0xD3, 0x00, 0x40, 0x8D, 0x14,
        0x20, 0x02, 0xA1, 0xC8, 0xDA, 0x12, 0x81, 0x7F, 0xD9, 0xF1,
        0xDB, 0x40, 0xA4, 0xA6, 0xAF
    };
    const uint8_t candidates[] = {0x3CU << 1, 0x3DU << 1};
    i2c1 = i2c_bus_handle();
    oled_address = 0U;
    for (uint8_t i = 0U; i < 2U; ++i) {
        if (HAL_I2C_IsDeviceReady(i2c1, candidates[i], 2U, 20U) == HAL_OK) {
            oled_address = candidates[i];
            break;
        }
    }
    if (oled_address == 0U) return 0U;
    for (uint8_t i = 0U; i < sizeof(commands); ++i) {
        if (send_command(commands[i]) != HAL_OK) {
            oled_address = 0U;
            return 0U;
        }
    }
    return 1U;
}

/* Convierte cada carácter usado en cinco columnas de una fuente 5x7. */
static void glyph(char character, uint8_t *columns)
{
    static const uint8_t digits[10][5] = {
        {0x3E,0x51,0x49,0x45,0x3E}, {0x00,0x42,0x7F,0x40,0x00},
        {0x42,0x61,0x51,0x49,0x46}, {0x21,0x41,0x45,0x4B,0x31},
        {0x18,0x14,0x12,0x7F,0x10}, {0x27,0x45,0x45,0x45,0x39},
        {0x3C,0x4A,0x49,0x49,0x30}, {0x01,0x71,0x09,0x05,0x03},
        {0x36,0x49,0x49,0x49,0x36}, {0x06,0x49,0x49,0x29,0x1E}
    };
    static const uint8_t letters[][5] = {
        {0x7F,0x09,0x19,0x29,0x46}, /* R */
        {0x3E,0x41,0x49,0x49,0x7A}, /* G */
        {0x7F,0x49,0x49,0x49,0x36}, /* B */
        {0x7F,0x40,0x40,0x40,0x40}, /* L */
        {0x63,0x14,0x08,0x14,0x63}, /* X */
        {0x07,0x08,0x70,0x08,0x07}, /* Y */
        {0x7F,0x09,0x09,0x09,0x06}, /* P */
        {0x3E,0x41,0x41,0x41,0x3E}, /* O */
        {0x7F,0x02,0x04,0x08,0x7F}, /* N */
        {0x7F,0x49,0x49,0x49,0x36}, /* G */
        {0x3E,0x41,0x49,0x49,0x2E}, /* S */
        {0x7F,0x41,0x41,0x41,0x3E}, /* D */
        {0x7F,0x49,0x49,0x49,0x41}, /* E */
        {0x41,0x41,0x7F,0x41,0x41}, /* I */
        {0x08,0x14,0x22,0x41,0x00}, /* W */
        {0x7E,0x11,0x11,0x11,0x7E}, /* A */
        {0x7F,0x02,0x0C,0x02,0x7F}, /* M */
        {0x01,0x01,0x7F,0x01,0x01}, /* T */
        {0x3F,0x40,0x40,0x40,0x3F}, /* U */
        {0x61,0x51,0x49,0x45,0x43}, /* Z */
        {0x20,0x40,0x41,0x3F,0x01}, /* J */
        {0x1F,0x20,0x40,0x20,0x1F}  /* V */
    };
    memset(columns, 0, 5U);
    if ((character >= '0') && (character <= '9')) {
        memcpy(columns, digits[character - '0'], 5U);
    } else if (character == 'R') memcpy(columns, letters[0], 5U);
    else if (character == 'G') memcpy(columns, letters[1], 5U);
    else if (character == 'B') memcpy(columns, letters[2], 5U);
    else if (character == 'L') memcpy(columns, letters[3], 5U);
    else if (character == 'X') memcpy(columns, letters[4], 5U);
    else if (character == 'Y') memcpy(columns, letters[5], 5U);
    else if (character == 'P') memcpy(columns, letters[6], 5U);
    else if (character == 'O') memcpy(columns, letters[7], 5U);
    else if (character == 'N') memcpy(columns, letters[8], 5U);
    else if (character == 'G') memcpy(columns, letters[9], 5U);
    else if (character == 'S') memcpy(columns, letters[10], 5U);
    else if (character == 'D') memcpy(columns, letters[11], 5U);
    else if (character == 'E') memcpy(columns, letters[12], 5U);
    else if (character == 'I') memcpy(columns, letters[13], 5U);
    else if (character == 'W') memcpy(columns, letters[14], 5U);
    else if (character == 'A') memcpy(columns, letters[15], 5U);
    else if (character == 'M') memcpy(columns, letters[16], 5U);
    else if (character == 'T') memcpy(columns, letters[17], 5U);
    else if (character == 'U') memcpy(columns, letters[18], 5U);
    else if (character == 'Z') memcpy(columns, letters[19], 5U);
    else if (character == 'J') memcpy(columns, letters[20], 5U);
    else if (character == 'V') memcpy(columns, letters[21], 5U);
    else if (character == ':') { columns[1] = 0x36U; columns[2] = 0x36U; }
    else if (character == '-') { columns[1] = 0x08U; columns[2] = 0x08U; columns[3] = 0x08U; }
}

/* Copia el texto 5x7 en el framebuffer; cada bit encendido dibuja un píxel. */
static void draw_text(uint8_t x, uint8_t y, const char *text)
{
    while ((*text != '\0') && (x <= OLED_WIDTH - 6U)) {
        uint8_t columns[5];
        glyph(*text++, columns);
        for (uint8_t column = 0U; column < 5U; ++column) {
            for (uint8_t row = 0U; row < 7U; ++row) {
                if ((columns[column] & (1U << row)) != 0U) {
                    uint8_t pixel_y = (uint8_t)(y + row);
                    uint16_t index = (uint16_t)(pixel_y / 8U) * OLED_WIDTH + x + column;
                    framebuffer[index] |= (uint8_t)(1U << (pixel_y % 8U));
                }
            }
        }
        x += 6U;
    }
}

/* Enciende un píxel en el framebuffer paginado del SSD1306. */
static void draw_pixel(uint8_t x, uint8_t y)
{
    if ((x < OLED_WIDTH) && (y < OLED_HEIGHT)) {
        uint16_t index = (uint16_t)(y / 8U) * OLED_WIDTH + x;
        framebuffer[index] |= (uint8_t)(1U << (y % 8U));
    }
}

/* Dibuja bloques pequeños para la pelota y la plataforma de Pong. */
static void draw_rectangle(uint8_t x, uint8_t y, uint8_t width, uint8_t height)
{
    for (uint8_t dx = 0U; dx < width; ++dx) {
        for (uint8_t dy = 0U; dy < height; ++dy) draw_pixel(x + dx, y + dy);
    }
}

/* Envía las ocho páginas del framebuffer a la memoria de imagen de la OLED. */
static void flush(void)
{
    uint8_t packet[OLED_WIDTH + 1U];
    packet[0] = 0x40U; /* Prefijo de datos, distinto del prefijo de comandos 0x00. */
    for (uint8_t page = 0U; page < 8U; ++page) {
        if ((send_command((uint8_t)(0xB0U | page)) != HAL_OK) ||
            (send_command(0x00U) != HAL_OK) ||
            (send_command(0x10U) != HAL_OK)) return;
        memcpy(&packet[1], &framebuffer[(uint16_t)page * OLED_WIDTH], OLED_WIDTH);
        if (HAL_I2C_Master_Transmit(i2c1, oled_address, packet,
                                   sizeof(packet), OLED_TIMEOUT_MS) != HAL_OK) return;
    }
}

void oled_ssd1306_show_joystick(uint16_t x, uint16_t y)
{
    char line[8];
    if (oled_address == 0U) return;
    memset(framebuffer, 0, sizeof(framebuffer));
    (void)snprintf(line, sizeof(line), "X:%4u", (unsigned int)x);
    draw_text(8U, 8U, line);
    (void)snprintf(line, sizeof(line), "Y:%4u", (unsigned int)y);
    draw_text(8U, 32U, line);
    flush();
}

static const char *weekday_name(uint8_t weekday)
{
    static const char *const names[] = {"DOM", "LUN", "MAR", "MIE", "JUE", "VIE", "SAB"};
    return (weekday < 7U) ? names[weekday] : "---";
}

void oled_ssd1306_show_led(uint8_t red, uint8_t green,
                           uint8_t blue, uint8_t brightness)
{
    char line[8];
    if (oled_address == 0U) return;
    memset(framebuffer, 0, sizeof(framebuffer));
    (void)snprintf(line, sizeof(line), "R:%3u", (unsigned int)red);
    draw_text(8U, 0U, line);
    (void)snprintf(line, sizeof(line), "G:%3u", (unsigned int)green);
    draw_text(8U, 16U, line);
    (void)snprintf(line, sizeof(line), "B:%3u", (unsigned int)blue);
    draw_text(8U, 32U, line);
    (void)snprintf(line, sizeof(line), "L:%3u", (unsigned int)brightness);
    draw_text(8U, 48U, line);
    flush();
}

void oled_ssd1306_show_rtc(const rtc_datetime_t *date_time)
{
    char time_line[12];
    char date_line[14];
    if (oled_address == 0U) return;
    memset(framebuffer, 0, sizeof(framebuffer));
    if (date_time != NULL) {
        (void)snprintf(time_line, sizeof(time_line), "%02u:%02u:%02u",
                       (unsigned int)date_time->hour,
                       (unsigned int)date_time->minute,
                       (unsigned int)date_time->second);
        (void)snprintf(date_line, sizeof(date_line), "%02u-%02u-%04u",
                       (unsigned int)date_time->day,
                       (unsigned int)date_time->month,
                       (unsigned int)date_time->year);
        draw_text(24U, 0U, time_line);
        draw_text(24U, 16U, date_line);
        draw_text(42U, 32U, weekday_name(date_time->weekday));
        draw_text(8U, 48U, "MATEO MARIN SUAREZ");
    } else {
        draw_text(36U, 8U, "--:--:--");
        draw_text(48U, 28U, "---");
        draw_text(8U, 48U, "MATEO MARIN SUAREZ");
    }
    flush();
}

void oled_ssd1306_show_pong(uint8_t ball_x, uint8_t ball_y,
                            uint8_t paddle_y, uint8_t score, uint8_t finished)
{
    char score_text[4];
    if (oled_address == 0U) return;
    memset(framebuffer, 0, sizeof(framebuffer));
    draw_text(4U, 0U, "PONG");
    (void)snprintf(score_text, sizeof(score_text), "%u", (unsigned int)score);
    draw_text(104U, 0U, score_text);
    if (finished != 0U) {
        draw_text(52U, 28U, (score >= 4U) ? "WIN" : "END");
    } else {
        for (uint8_t x = 0U; x < OLED_WIDTH; x += 2U) {
            draw_pixel(x, 10U);
            draw_pixel(x, 62U);
        }
        draw_rectangle(5U, paddle_y, 3U, 13U);
        draw_rectangle(ball_x, ball_y, 3U, 3U);
    }
    flush();
}
