#include "ws2812.h"

#include "stm32f4xx_hal.h"

#define WS2812_LED_COUNT  4U
#define WS2812_DATA_PIN   GPIO_PIN_12
#define WS2812_T0H_CYCLES 35U
#define WS2812_T1H_CYCLES 70U
#define WS2812_BIT_CYCLES 130U

static uint8_t current_red;
static uint8_t current_green;
static uint8_t current_blue;
static uint8_t current_brightness = 32U;
static uint8_t frame_pending = 1U;
static uint8_t score_pixels;

/* Espera el ciclo DWT indicado para generar pulsos del ancho requerido. */
static inline __attribute__((always_inline, optimize("O2")))
void wait_until_cycle(uint32_t deadline)
{
    while ((int32_t)(DWT->CYCCNT - deadline) < 0) { }
}

/* Un bit WS2812 empieza alto; su ancho determina si representa 0 o 1. */
static inline __attribute__((always_inline, optimize("O2")))
void send_bit(uint8_t one)
{
    GPIOB->BSRR = WS2812_DATA_PIN;
    uint32_t start = DWT->CYCCNT;
    wait_until_cycle(start + (one ? WS2812_T1H_CYCLES : WS2812_T0H_CYCLES));
    GPIOB->BSRR = (uint32_t)WS2812_DATA_PIN << 16U;
    wait_until_cycle(start + WS2812_BIT_CYCLES);
}

/* El protocolo envía cada byte de mayor a menor bit. */
static __attribute__((optimize("O2"))) void send_byte(uint8_t value)
{
    for (int8_t bit = 7; bit >= 0; --bit) {
        send_bit((uint8_t)((value >> bit) & 1U));
    }
}

void ws2812_init(void)
{
    GPIO_InitTypeDef gpio = {0};
    __HAL_RCC_GPIOB_CLK_ENABLE();
    gpio.Pin = WS2812_DATA_PIN;
    gpio.Mode = GPIO_MODE_OUTPUT_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    HAL_GPIO_Init(GPIOB, &gpio);
    HAL_GPIO_WritePin(GPIOB, WS2812_DATA_PIN, GPIO_PIN_RESET);

    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0U;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
}

void ws2812_set_rgb(uint8_t red, uint8_t green, uint8_t blue)
{
    current_red = red;
    current_green = green;
    current_blue = blue;
    score_pixels = 0U;
    frame_pending = 1U;
}

void ws2812_set_brightness(uint8_t brightness)
{
    current_brightness = brightness;
    frame_pending = 1U;
}

void ws2812_turn_off(void)
{
    ws2812_set_rgb(0U, 0U, 0U);
}

void ws2812_set_score(uint8_t score)
{
    score_pixels = (score > WS2812_LED_COUNT) ? WS2812_LED_COUNT : score;
    frame_pending = 1U;
}

void ws2812_update(void)
{
    if (frame_pending == 0U) return;
    frame_pending = 0U;

    /* Los pulsos duran unos 125 us; se impide que una ISR altere sus tiempos. */
    __disable_irq();
    for (uint8_t pixel = 0U; pixel < WS2812_LED_COUNT; ++pixel) {
        uint8_t red = current_red;
        uint8_t green = current_green;
        uint8_t blue = current_blue;
        if (score_pixels != 0U) {
            red = 0U;
            green = (pixel < score_pixels) ? 255U : 0U;
            blue = 0U;
        }
        /* El brillo escala cada canal antes de formar los bytes transmitidos. */
        red = (uint8_t)(((uint16_t)red * current_brightness) / 255U);
        green = (uint8_t)(((uint16_t)green * current_brightness) / 255U);
        blue = (uint8_t)(((uint16_t)blue * current_brightness) / 255U);
        send_byte(green); /* WS2812 recibe los canales en orden GRB. */
        send_byte(red);
        send_byte(blue);
    }
    GPIOB->BSRR = (uint32_t)WS2812_DATA_PIN << 16U;
    __enable_irq();
    HAL_Delay(1U); /* DATA bajo más de 280 us para enclavar los cuatro píxeles. */
}

uint8_t ws2812_red(void) { return current_red; }
uint8_t ws2812_green(void) { return current_green; }
uint8_t ws2812_blue(void) { return current_blue; }
uint8_t ws2812_brightness(void) { return current_brightness; }
