#include "app.h"

// Esta aplicación de referencia no necesita lógica adicional.
// main.c inicia el heartbeat común antes de invocar cualquier app.
void app_init(void)
{
    // El LED de estado ya está funcionando desde Core/common/heartbeat.c.
}

// main llama esta función repetidamente; el timer común conmuta el LED en paralelo.
void app_loop(void)
{
    // No hace falta trabajo activo para el blinky.
}
