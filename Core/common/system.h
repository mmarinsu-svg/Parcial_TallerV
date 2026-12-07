#ifndef SYSTEM_H
#define SYSTEM_H

/* Configura HSI, LSE y SYSCLK a 100 MHz antes de iniciar los servicios comunes. */
void SystemClock_Config(void);

/* Detiene la aplicación en un estado reconocible si falla una inicialización crítica. */
void Error_Handler(void);

#endif /* SYSTEM_H */
