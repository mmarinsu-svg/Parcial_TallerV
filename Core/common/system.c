#include "system.h"
#include "stm32f4xx_hal.h"

/* Actualiza el reloj de HAL y atiende su interrupción periódica de 1 ms. */
void SysTick_Handler(void)
{
    HAL_IncTick(); //Inclementa el contador de milisegundos de HAL, permitiendo que funciones como hal_delay y hal_hetticked funcionen.
    HAL_SYSTICK_IRQHandler(); // gestiona las interrupciones de SysTick, incluyendo la llamada a HAL_IncTick() y la ejecución de callbacks de temporizador.
}
//Configuración del reloj del sistema para el STM32F411, estableciendo la fuente de reloj, 
// la velocidad del sistema y los divisores de bus.
void SystemClock_Config(void)
{
     //Se declaran las estructuras de inicialización de oscilador y de configuración de reloj, 
     // que se utilizan para configurar el sistema de reloj del microcontrolador.
    RCC_OscInitTypeDef oscillator = {0};
    RCC_ClkInitTypeDef clocks = {0};

    /* 1. Habilitar reloj de PWR y configurar Voltage Scale 1 ANTES del PLL */
    __HAL_RCC_PWR_CLK_ENABLE();
    // Configura el regulador de voltaje para el modo de alto rendimiento (Voltage Scale 1) 
    // para permitir que el microcontrolador funcione a frecuencias más altas.
    if (HAL_PWREx_ControlVoltageScaling(PWR_REGULATOR_VOLTAGE_SCALE1) != HAL_OK) {
        Error_Handler();
    }

    /* 2. Habilitar acceso al dominio de respaldo para poder encender el LSE 
    * Los registros que controlan el RTC y el cristal externo viven en el Back up Domain 
    * Tras un reinicio, el hardware bloquea la escritura en estos registros para evitar fallos*/
    HAL_PWR_EnableBkUpAccess();

    /* 3. Configurar osciladores HSI (16 MHz), LSE (32.768 kHz) y PLL (100 MHz) */
    oscillator.OscillatorType = RCC_OSCILLATORTYPE_HSI | RCC_OSCILLATORTYPE_LSE;
    oscillator.HSIState = RCC_HSI_ON;
    oscillator.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
    oscillator.LSEState = RCC_LSE_ON;

    oscillator.PLL.PLLState = RCC_PLL_ON;
    oscillator.PLL.PLLSource = RCC_PLLSOURCE_HSI;
    oscillator.PLL.PLLM = 16U;
    oscillator.PLL.PLLN = 200U;
    oscillator.PLL.PLLP = RCC_PLLP_DIV2;
    oscillator.PLL.PLLQ = 4U;

    if (HAL_RCC_OscConfig(&oscillator) != HAL_OK) {
        Error_Handler();
    }

    /* 4. Configurar divisores de buses y latencia de Flash */
    clocks.ClockType = RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_HCLK |
                       RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
    clocks.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
    clocks.AHBCLKDivider = RCC_SYSCLK_DIV1;
    clocks.APB1CLKDivider = RCC_HCLK_DIV2; //Limite 50MHz
    clocks.APB2CLKDivider = RCC_HCLK_DIV1;

    if (HAL_RCC_ClockConfig(&clocks, FLASH_LATENCY_3) != HAL_OK) {
        Error_Handler();
    }
}
void Error_Handler(void)
{
    /* Deshabilitamos interrupciones y dejamos el procesador detenido para depurar. */
    __disable_irq();
    while (1) {
        /* Punto de parada intencional ante un error crítico. */
    }
}
