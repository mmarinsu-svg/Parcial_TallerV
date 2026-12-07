#ifndef COMMANDS_H
#define COMMANDS_H

#include <stdint.h>

typedef void (*command_send_fn)(const char *text); //puntero a función que envía texto de respuesta, usado para enviar respuestas a la consola serial

/* Reinicia la pantalla seleccionada y los últimos valores del joystick. */
void commands_init(void);

/* Imprime ayuda/estado o ejecuta una línea recibida por la consola UART. */
void commands_print_help(command_send_fn send); //imprime las instrucciones de uso de la aplicación en la consola serial
void commands_print_status(command_send_fn send); //imprime el estado actual de la aplicación, incluyendo la posición del joystick y el estado de los LEDs WS2812B en la consola serial
void commands_execute(const char *line, command_send_fn send); //ejecuta un comando recibido por la consola serial, interpretando la línea de texto y llamando a la función correspondiente para realizar la acción deseada
const char *commands_cycle_mode(void); //cambia el modo de operación de la aplicación, alternando entre diferentes modos de control de los LEDs WS2812B y devolviendo una cadena que indica el modo actual

/* La app llama estas funciones al leer ADC y al iniciar la OLED. */
void commands_update_joystick(uint16_t x, uint16_t y);
void commands_refresh_display(void);
void commands_periodic_update(void);

#endif
