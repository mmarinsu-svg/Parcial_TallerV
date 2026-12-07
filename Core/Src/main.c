#include "app.h"
#include "stm32f4xx_hal.h"
#include "heartbeat.h"
#include "system.h"

int main(void)
{
    // HAL prepara interrupciones y la base de tiempo inicial del microcontrolador.
    HAL_Init();
    // Todas las apps parten del mismo SYSCLK de 100 MHz y con HSI/LSE/PLL activos.
    SystemClock_Config();
    // El heartbeat común arranca antes de la app y conmuta el LED desde TIM11.
    heartbeat_init(250U);
    // El selector de CMake determina cuál aplicación específica se inicia.
    app_init();

    while (1) {
        // La aplicación seleccionada atiende sus tareas en el bucle principal.
        app_loop();
    }
}
