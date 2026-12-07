#include "heartbeat.h"
#include "system.h"
#include "stm32f4xx_hal.h"

#define HEARTBEAT_TIMER       TIM11
#define HEARTBEAT_TICK_HZ     10000U
#define HEARTBEAT_LED_PORT    GPIOH
#define HEARTBEAT_LED_PIN     GPIO_PIN_1

static TIM_HandleTypeDef heartbeat_timer;

/* Obtiene el reloj real de TIM11, incluyendo el multiplicador de APB2. */
static uint32_t heartbeat_timer_clock_hz(void)
{
    uint32_t pclk2_hz = HAL_RCC_GetPCLK2Freq();

    if ((RCC->CFGR & RCC_CFGR_PPRE2) != RCC_CFGR_PPRE2_DIV1) {
        pclk2_hz *= 2U;
    }

    return pclk2_hz;
}

void heartbeat_init(uint32_t toggle_ms)
{
    /* El LED de estado del montaje está conectado a PH1. */
    GPIO_InitTypeDef gpio = {0};
    __HAL_RCC_GPIOH_CLK_ENABLE();
    gpio.Pin = HEARTBEAT_LED_PIN;
    gpio.Mode = GPIO_MODE_OUTPUT_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(HEARTBEAT_LED_PORT, &gpio);
    HAL_GPIO_WritePin(HEARTBEAT_LED_PORT, HEARTBEAT_LED_PIN, GPIO_PIN_RESET);

    /* TIM11 cuenta a 10 kHz; toggle_ms determina la duración entre cambios del LED. */
    __HAL_RCC_TIM11_CLK_ENABLE();
    heartbeat_timer.Instance = HEARTBEAT_TIMER;
    heartbeat_timer.Init.Prescaler =
        (heartbeat_timer_clock_hz() / HEARTBEAT_TICK_HZ) - 1U;
    heartbeat_timer.Init.CounterMode = TIM_COUNTERMODE_UP;
    heartbeat_timer.Init.Period =
        (toggle_ms * (HEARTBEAT_TICK_HZ / 1000U)) - 1U;
    heartbeat_timer.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
    heartbeat_timer.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
    if (HAL_TIM_Base_Init(&heartbeat_timer) != HAL_OK) {
        Error_Handler();
    }

    /* La interrupción de TIM11 conmuta el LED independientemente de app_loop(). */
    HAL_NVIC_SetPriority(TIM1_TRG_COM_TIM11_IRQn, 3U, 0U);
    HAL_NVIC_EnableIRQ(TIM1_TRG_COM_TIM11_IRQn);
    if (HAL_TIM_Base_Start_IT(&heartbeat_timer) != HAL_OK) {
        Error_Handler();
    }
}

void TIM1_TRG_COM_TIM11_IRQHandler(void)
{
    HAL_TIM_IRQHandler(&heartbeat_timer);
}

void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *timer)
{
    if (timer->Instance == HEARTBEAT_TIMER) {
        HAL_GPIO_TogglePin(HEARTBEAT_LED_PORT, HEARTBEAT_LED_PIN);
    }
}
