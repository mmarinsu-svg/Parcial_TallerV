#include "mco.h"

#include "stm32f4xx_hal.h"

#include <string.h>

typedef enum { SOURCE_HSI, SOURCE_LSE, SOURCE_PLL } McoSource;

static McoSource selected_source = SOURCE_PLL;
static uint32_t selected_divider = 1U;

/* Traduce el divisor numérico al valor de prescaler definido por la HAL. */
static uint32_t hal_divider(uint32_t divider)
{
    switch (divider) {
    case 2U: return RCC_MCODIV_2;
    case 3U: return RCC_MCODIV_3;
    case 4U: return RCC_MCODIV_4;
    case 5U: return RCC_MCODIV_5;
    default: return RCC_MCODIV_1;
    }
}

/* Aplica la selección sin cambiar el SYSCLK que usa el resto del programa. */
static void apply_selection(void)
{
    uint32_t source = RCC_MCO1SOURCE_PLLCLK;
    if (selected_source == SOURCE_HSI) source = RCC_MCO1SOURCE_HSI;
    if (selected_source == SOURCE_LSE) source = RCC_MCO1SOURCE_LSE;
    HAL_RCC_MCOConfig(RCC_MCO1, source, hal_divider(selected_divider));
}

void mco_init(void)
{
    apply_selection();
}

uint8_t mco_set_source(const char *source_name)
{
    if (strcmp(source_name, "hsi") == 0) selected_source = SOURCE_HSI;
    else if (strcmp(source_name, "lse") == 0) selected_source = SOURCE_LSE;
    else if (strcmp(source_name, "pll") == 0) selected_source = SOURCE_PLL;
    else return 0U;
    apply_selection();
    return 1U;
}

uint8_t mco_set_divider(uint32_t divider)
{
    if ((divider < 1U) || (divider > 5U)) return 0U;
    selected_divider = divider;
    apply_selection();
    return 1U;
}

const char *mco_source_name(void)
{
    if (selected_source == SOURCE_HSI) return "HSI";
    if (selected_source == SOURCE_LSE) return "LSE";
    return "PLLCLK";
}

uint32_t mco_source_frequency_hz(void)
{
    if (selected_source == SOURCE_HSI) return HSI_VALUE;
    if (selected_source == SOURCE_LSE) return LSE_VALUE;
    return HAL_RCC_GetSysClockFreq();
}

uint32_t mco_divider(void)
{
    return selected_divider;
}

uint32_t mco_output_frequency_hz(void)
{
    return mco_source_frequency_hz() / selected_divider;
}

uint32_t mco_sysclk_frequency_hz(void)
{
    return HAL_RCC_GetSysClockFreq();
}
