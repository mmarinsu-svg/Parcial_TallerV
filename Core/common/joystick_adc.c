#include "joystick_adc.h"

#include "stm32f4xx_hal.h"
#include "system.h"

#define ADC_SAMPLE_COUNT       512U
#define ADC_DMA_WORDS          (ADC_SAMPLE_COUNT * 2U)
#define SAMPLE_TIMER_PRESCALE  9U
#define SAMPLE_TIMER_TICK_HZ   10000000U
#define LIVE_SAMPLE_RATE_HZ    100U
#define DEFAULT_CAPTURE_HZ     30000U
#define MIN_CAPTURE_HZ         1000U
#define MAX_CAPTURE_HZ         50000U

static ADC_HandleTypeDef adc1;
static DMA_HandleTypeDef adc_dma;
static TIM_HandleTypeDef sample_timer;
static uint16_t live_samples[2];
static uint16_t interleaved_samples[ADC_DMA_WORDS];
static uint16_t samples_x[ADC_SAMPLE_COUNT];
static uint16_t samples_y[ADC_SAMPLE_COUNT];
static uint32_t capture_rate_hz = DEFAULT_CAPTURE_HZ;
static volatile uint8_t capture_running;
static volatile uint8_t capture_done;
static uint8_t capture_available;

/* DMA2 Stream0 moves ADC results to RAM; TIM3 TRGO starts each two-channel scan. */
void DMA2_Stream0_IRQHandler(void)
{
    HAL_DMA_IRQHandler(&adc_dma);
}

/* Ignore the short live joystick DMA; stop TIM3 only after a full capture buffer. */
void HAL_ADC_ConvCpltCallback(ADC_HandleTypeDef *handle)
{
    if ((handle->Instance == ADC1) && (capture_running != 0U)) {
        __HAL_TIM_DISABLE(&sample_timer); /* No Timer interrupt triggers conversions. */
        __DMB();
        capture_done = 1U;
    }
}

static uint32_t timer_period_for_rate(uint32_t samples_per_second)
{
    return (SAMPLE_TIMER_TICK_HZ / samples_per_second) - 1U;
}

static void configure_adc_dma(void)
{
    __HAL_RCC_DMA2_CLK_ENABLE();
    adc_dma.Instance = DMA2_Stream0;
    adc_dma.Init.Channel = DMA_CHANNEL_0;
    adc_dma.Init.Direction = DMA_PERIPH_TO_MEMORY;
    adc_dma.Init.PeriphInc = DMA_PINC_DISABLE;
    adc_dma.Init.MemInc = DMA_MINC_ENABLE;
    adc_dma.Init.PeriphDataAlignment = DMA_PDATAALIGN_HALFWORD;
    adc_dma.Init.MemDataAlignment = DMA_MDATAALIGN_HALFWORD;
    adc_dma.Init.Mode = DMA_CIRCULAR;
    adc_dma.Init.Priority = DMA_PRIORITY_HIGH;
    adc_dma.Init.FIFOMode = DMA_FIFOMODE_DISABLE;
    if (HAL_DMA_Init(&adc_dma) != HAL_OK) Error_Handler();
    __HAL_LINKDMA(&adc1, DMA_Handle, adc_dma);
    HAL_NVIC_SetPriority(DMA2_Stream0_IRQn, 6U, 0U);
    HAL_NVIC_EnableIRQ(DMA2_Stream0_IRQn);
}

/* Live joystick readings wrap; a commanded capture must stop after 1024 words. */
static void set_adc_dma_mode(uint32_t mode)
{
    if (HAL_DMA_DeInit(&adc_dma) != HAL_OK) Error_Handler();
    adc_dma.Init.Mode = mode;
    if (HAL_DMA_Init(&adc_dma) != HAL_OK) Error_Handler();
}

static void configure_sample_timer(void)
{
    TIM_MasterConfigTypeDef master = {0};
    __HAL_RCC_TIM3_CLK_ENABLE();
    sample_timer.Instance = TIM3;
    sample_timer.Init.Prescaler = SAMPLE_TIMER_PRESCALE;
    sample_timer.Init.CounterMode = TIM_COUNTERMODE_UP;
    sample_timer.Init.Period = timer_period_for_rate(LIVE_SAMPLE_RATE_HZ);
    sample_timer.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
    sample_timer.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
    if (HAL_TIM_Base_Init(&sample_timer) != HAL_OK) Error_Handler();
    master.MasterOutputTrigger = TIM_TRGO_UPDATE;
    master.MasterSlaveMode = TIM_MASTERSLAVEMODE_DISABLE;
    if (HAL_TIMEx_MasterConfigSynchronization(&sample_timer, &master) != HAL_OK) {
        Error_Handler();
    }
}

static void start_live_sampling(void)
{
    __HAL_TIM_SET_AUTORELOAD(&sample_timer, timer_period_for_rate(LIVE_SAMPLE_RATE_HZ));
    __HAL_TIM_SET_COUNTER(&sample_timer, 0U);
    if (HAL_ADC_Start_DMA(&adc1, (uint32_t *)live_samples, 2U) != HAL_OK) Error_Handler();
    if (HAL_TIM_Base_Start(&sample_timer) != HAL_OK) Error_Handler();
}

void joystick_adc_init(void)
{
    GPIO_InitTypeDef gpio = {0};
    ADC_ChannelConfTypeDef channel = {0};
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_ADC1_CLK_ENABLE();

    gpio.Pin = GPIO_PIN_0 | GPIO_PIN_1;
    gpio.Mode = GPIO_MODE_ANALOG;
    gpio.Pull = GPIO_NOPULL;
    HAL_GPIO_Init(GPIOA, &gpio);

    adc1.Instance = ADC1;
    adc1.Init.ClockPrescaler = ADC_CLOCK_SYNC_PCLK_DIV4;
    adc1.Init.Resolution = ADC_RESOLUTION_12B;
    adc1.Init.ScanConvMode = ENABLE;
    adc1.Init.ContinuousConvMode = DISABLE;
    adc1.Init.DiscontinuousConvMode = DISABLE;
    adc1.Init.ExternalTrigConvEdge = ADC_EXTERNALTRIGCONVEDGE_RISING;
    adc1.Init.ExternalTrigConv = ADC_EXTERNALTRIGCONV_T3_TRGO;
    adc1.Init.DataAlign = ADC_DATAALIGN_RIGHT;
    adc1.Init.NbrOfConversion = 2U;
    adc1.Init.DMAContinuousRequests = ENABLE;
    adc1.Init.EOCSelection = ADC_EOC_SINGLE_CONV;
    if (HAL_ADC_Init(&adc1) != HAL_OK) Error_Handler();

    channel.Channel = ADC_CHANNEL_0;
    channel.Rank = 1U;
    channel.SamplingTime = ADC_SAMPLETIME_84CYCLES;
    if (HAL_ADC_ConfigChannel(&adc1, &channel) != HAL_OK) Error_Handler();
    channel.Channel = ADC_CHANNEL_1;
    channel.Rank = 2U;
    if (HAL_ADC_ConfigChannel(&adc1, &channel) != HAL_OK) Error_Handler();

    capture_rate_hz = SAMPLE_TIMER_TICK_HZ /
                      (timer_period_for_rate(capture_rate_hz) + 1U);
    configure_adc_dma();
    configure_sample_timer();
    start_live_sampling();
}

/* Returns the latest live PA0/PA1 values written by the timer-triggered DMA. */
void joystick_adc_read(uint16_t *x, uint16_t *y)
{
    if ((x == 0) || (y == 0)) return;
    __DMB();
    *x = live_samples[0];
    *y = live_samples[1];
}

/* Sets the per-channel capture rate; the live joystick stream remains at 100 Hz. */
uint8_t joystick_adc_set_capture_rate(uint32_t samples_per_second)
{
    if ((samples_per_second < MIN_CAPTURE_HZ) ||
        (samples_per_second > MAX_CAPTURE_HZ) || (capture_running != 0U)) return 0U;
    capture_rate_hz = SAMPLE_TIMER_TICK_HZ /
                      (timer_period_for_rate(samples_per_second) + 1U);
    return 1U;
}

uint32_t joystick_adc_capture_rate(void)
{
    return capture_rate_hz;
}

/* Starts 512 timer-triggered scans; DMA stores X,Y interleaved in a uint16_t buffer. */
uint8_t joystick_adc_capture_start(void)
{
    if (capture_running != 0U) return 0U;
    (void)HAL_TIM_Base_Stop(&sample_timer);
    (void)HAL_ADC_Stop_DMA(&adc1);
    set_adc_dma_mode(DMA_NORMAL);
    capture_done = 0U;
    capture_available = 0U;
    capture_running = 1U;
    __HAL_TIM_SET_AUTORELOAD(&sample_timer, timer_period_for_rate(capture_rate_hz));
    __HAL_TIM_SET_COUNTER(&sample_timer, 0U);
    if (HAL_ADC_Start_DMA(&adc1, (uint32_t *)interleaved_samples,
                          ADC_DMA_WORDS) != HAL_OK) {
        capture_running = 0U;
        set_adc_dma_mode(DMA_CIRCULAR);
        start_live_sampling();
        return 0U;
    }
    if (HAL_TIM_Base_Start(&sample_timer) != HAL_OK) {
        (void)HAL_ADC_Stop_DMA(&adc1);
        capture_running = 0U;
        set_adc_dma_mode(DMA_CIRCULAR);
        start_live_sampling();
        return 0U;
    }
    return 1U;
}

/* Stops DMA after its completion flag, de-interleaves both 512-sample arrays. */
uint8_t joystick_adc_capture_service(void)
{
    if (capture_done == 0U) return 0U;
    (void)HAL_TIM_Base_Stop(&sample_timer);
    (void)HAL_ADC_Stop_DMA(&adc1);
    set_adc_dma_mode(DMA_CIRCULAR);
    __DMB();
    for (uint16_t i = 0U; i < ADC_SAMPLE_COUNT; ++i) {
        samples_x[i] = interleaved_samples[2U * i];
        samples_y[i] = interleaved_samples[(2U * i) + 1U];
    }
    capture_running = 0U;
    capture_done = 0U;
    capture_available = 1U;
    start_live_sampling();
    return 1U;
}

uint8_t joystick_adc_capture_is_running(void)
{
    return capture_running;
}

uint8_t joystick_adc_capture_is_available(void)
{
    return capture_available;
}

uint16_t joystick_adc_capture_x(uint16_t index)
{
    return (index < ADC_SAMPLE_COUNT) ? samples_x[index] : 0U;
}

uint16_t joystick_adc_capture_y(uint16_t index)
{
    return (index < ADC_SAMPLE_COUNT) ? samples_y[index] : 0U;
}
