#include "pong.h"

#include "oled_ssd1306.h"
#include "stm32f4xx_hal.h"
#include "ws2812.h"

/* Referencia: Jeremy Wilson, Arduino_Pong (CC BY-NC 4.0), GitHub.
   Este módulo se escribió para esta app STM32 */

#define PADDLE_MIN_Y  11U
#define PADDLE_MAX_Y  49U
#define BALL_MIN_Y    12
#define BALL_MAX_Y    59
#define BALL_MIN_X     8
#define BALL_MAX_X   123
#define SCORE_TO_WIN   4U
#define FRAME_MS      70U

static int16_t ball_x;
static int16_t ball_y;
static int8_t ball_dx;
static int8_t ball_dy;
static uint8_t paddle_y;
static uint8_t score;
static uint8_t finished;
static uint32_t last_frame_ms;

/* Starts a wall Pong round and clears all four score LEDs. */
void pong_start(void)
{
    ball_x = 88;
    ball_y = 34;
    ball_dx = -2;
    ball_dy = 1;
    paddle_y = 27U;
    score = 0U;
    finished = 0U;
    last_frame_ms = HAL_GetTick();
    ws2812_set_brightness(50U); /* El brillo de los LEDs del juego queda limitado a 50/255. */
    ws2812_turn_off();
    oled_ssd1306_show_pong((uint8_t)ball_x, (uint8_t)ball_y,
                           paddle_y, score, finished);
}

/* Maps joystick VRy to the vertical location of the paddle. */
void pong_set_paddle_from_adc(uint16_t vertical_axis)
{
    if (vertical_axis > 4095U) vertical_axis = 4095U;
    paddle_y = (uint8_t)(PADDLE_MIN_Y +
               ((uint32_t)vertical_axis * (PADDLE_MAX_Y - PADDLE_MIN_Y)) / 4095U);
}

/* Advances the ball on a fixed time step, bouncing at walls and the joystick paddle. */
void pong_update(void)
{
    uint32_t now = HAL_GetTick();
    if ((finished != 0U) || ((now - last_frame_ms) < FRAME_MS)) return;
    last_frame_ms = now;

    ball_x += ball_dx;
    ball_y += ball_dy;
    if ((ball_y <= BALL_MIN_Y) || (ball_y >= BALL_MAX_Y)) ball_dy = -ball_dy;
    if (ball_y < BALL_MIN_Y) ball_y = BALL_MIN_Y;
    if (ball_y > BALL_MAX_Y) ball_y = BALL_MAX_Y;

    if (ball_x >= BALL_MAX_X) {
        ball_x = BALL_MAX_X;
        ball_dx = -2;
        if (score < SCORE_TO_WIN) score++;
        ws2812_set_score(score); /* One green pixel lights for each point. */
        if (score >= SCORE_TO_WIN) finished = 1U;
    } else if ((ball_dx < 0) && (ball_x <= BALL_MIN_X)) {
        int16_t ball_center_y = ball_y + 1;
        int16_t paddle_bottom = (int16_t)paddle_y + 13;
        if ((ball_center_y >= (int16_t)paddle_y) && (ball_center_y <= paddle_bottom)) {
            ball_x = BALL_MIN_X;
            ball_dx = 2;
        } else {
            if (score > 0U) score--;
            ws2812_set_score(score); /* A missed ball turns one score pixel off. */
            ball_x = 88;
            ball_y = 34;
            ball_dx = -2;
            ball_dy = (ball_dy < 0) ? -1 : 1;
        }
    }

    oled_ssd1306_show_pong((uint8_t)ball_x, (uint8_t)ball_y,
                           paddle_y, score, finished);
}
