#include "commands.h"

#include "joystick_adc.h"
#include "i2c_bus.h"
#include "mco.h"
#include "oled_ssd1306.h"
#include "pong.h"
#include "rtc_sd3078.h"
#include "ws2812.h"
#include "stm32f4xx_hal.h"

#include <stdio.h>
#include <string.h>

typedef enum { VIEW_JOYSTICK, VIEW_LED, VIEW_PONG, VIEW_RTC } DisplayView;

static DisplayView display_view = VIEW_RTC; // La pantalla inicia mostrando fecha y hora del RTC.
static uint16_t joystick_x; //  Almacena la posición X del joystick, que se utiliza para controlar el tono del color RGB en la aplicación de control de LED.
static uint16_t joystick_y; // Almacena la posición Y del joystick, que se utiliza para controlar el brillo del color RGB en la aplicación de control de LED.    
static uint32_t last_joystick_display_ms; // Almacena el tiempo en milisegundos de la última actualización de la pantalla OLED cuando se muestra la vista del joystick o la vista del LED. Esto se utiliza para limitar la frecuencia de actualización de la pantalla y evitar parpadeos o actualizaciones demasiado rápidas.
static rtc_datetime_t display_rtc_time;
static uint8_t display_rtc_time_valid;
static uint32_t last_rtc_refresh_ms;

/* Guarda una lectura válida para que el refresco de color no consulte el I2C cada 100 ms. */
static void refresh_rtc_cache(void)
{
    rtc_sd3078_status_t rtc_status;
    display_rtc_time_valid = 0U;
    if (rtc_sd3078_init() && rtc_sd3078_read(&display_rtc_time, &rtc_status) &&
        rtc_sd3078_datetime_is_valid(&display_rtc_time)) {
        display_rtc_time_valid = 1U;
    }
}

/* Maps joystick X to hue and Y to value, producing a full-saturation RGB color. */
static void joystick_to_rgb(uint16_t x, uint16_t y) //funcion que transforma los ejes del hoystic en brillo y color para los leds ws2812b
{
    uint32_t scaled_hue = ((uint32_t)x * 6U ); // se multiplica el valor de x por 6 para obtener un rango de 0 a 24576, que representa los seis sectores del círculo de color HSV (0-360 grados) en pasos de 60 grados.
    uint8_t sector = (uint8_t)(scaled_hue / 4096U); //luego se divide el valor escalado del tono por 4096 para determinar en qué sector del círculo de color se encuentra el valor de x. Cada sector representa un color primario o secundario (rojo, amarillo, verde, cian, azul, magenta).
    uint32_t fraction = scaled_hue % 4096U; // se toma un valor entero, dado que la rueda rgb no puede tener valores decimales.
    uint8_t value = 255U; /* El joystick controla el brillo por separado, no el tono. */
    uint8_t falling = (uint8_t)(((uint32_t)value * (4096U - fraction)) / 4096U);
    uint8_t rising = (uint8_t)(((uint32_t)value * fraction) / 4096U);
    uint8_t brightness = (uint8_t)(((uint32_t)y * 50U) / 4095U); //brillo maximo 50 para no sobreexigir a los leds, y no molestar ojos.
    uint8_t red, green, blue;
    switch (sector) { // Secuencia de cambios de la rueda de color RGB, donde cada caso representa un sector del círculo de color y se calculan los valores de rojo, verde y azul en función del valor de x (tono) y el valor de y (brillo).
        case 0U: red = value; green = rising; blue = 0U; break; // como el valor de rojo esta estatico y el verde sube eso genera amariilo, misma logica para el resto.
        case 1U: red = falling; green = value; blue = 0U; break;
        case 2U: red = 0U; green = value; blue = rising; break;
        case 3U: red = 0U; green = falling; blue = value; break;
        case 4U: red = rising; green = 0U; blue = value; break;
        default: red = value; green = 0U; blue = falling; break;
    }
    ws2812_set_brightness(brightness);
    ws2812_set_rgb(red, green, blue);
}
//Empieza la funcion de inicializacion de los comandos, seteando la vista por defecto a la del joystick 
// y los valores de los ejes a 0.
void commands_init(void) 
{
    display_view = VIEW_RTC;
    joystick_x = 0U;
    joystick_y = 0U;
    last_joystick_display_ms = 0U;
    display_rtc_time_valid = 0U;
    last_rtc_refresh_ms = 0U;
}
// se decide que se pondá en el display, dependiendo de la vista seleccionada
void commands_refresh_display(void)
{
    if (display_view == VIEW_LED) {
        oled_ssd1306_show_led(ws2812_red(), ws2812_green(),
                              ws2812_blue(), ws2812_brightness());
    } else if (display_view == VIEW_PONG) {
        pong_update();
        //RTC AUN NO FUNCIONA; PERO se podría mostrar si llega a funcionar.
    } else if (display_view == VIEW_RTC) {
        if (display_rtc_time_valid == 0U) refresh_rtc_cache();
        oled_ssd1306_show_rtc(display_rtc_time_valid ? &display_rtc_time : NULL);
    } else { //vueve a la inicializacion de la vista del joystick, mostrando los ejes en la pantalla OLED.
        oled_ssd1306_show_joystick(joystick_x, joystick_y);
    }
}

/* Refresca una vez por segundo solo si la pantalla está mostrando el reloj. 
* Releer cuando funcione*/
void commands_periodic_update(void)
{
    uint32_t now = HAL_GetTick();
    if (display_view == VIEW_PONG) {
        pong_update();
    } else if ((display_view == VIEW_RTC) &&
               ((now - last_rtc_refresh_ms) >= 1000U)) {
        last_rtc_refresh_ms = now;
        refresh_rtc_cache();
        commands_refresh_display();
    }
}

void commands_update_joystick(uint16_t x, uint16_t y)
{
    joystick_x = x; //lee el eje x
    joystick_y = y; //lee el eje y
    //actualiza la pantalla dependiendo de la vista seleccionada, si es la vista de LED, se actualiza el color RGB basado en los valores del joystick y se refresca la pantalla cada 100 ms. Si es la vista del joystick, se refresca la pantalla cada 100 ms. Si es la vista de Pong, se ajusta la posición de la paleta en función del eje Y del joystick.
    if (display_view == VIEW_LED) {
        joystick_to_rgb(x, y);
        if ((HAL_GetTick() - last_joystick_display_ms) >= 100U) {
            last_joystick_display_ms = HAL_GetTick();
            commands_refresh_display();
        }
    } else if ((display_view == VIEW_JOYSTICK) &&
               ((HAL_GetTick() - last_joystick_display_ms) >= 100U)) {
        last_joystick_display_ms = HAL_GetTick();
        commands_refresh_display();
    } else if (display_view == VIEW_PONG) {
        pong_set_paddle_from_adc(y);
    }
}

/* SW cycles RTC -> joystick -> RGB -> Pong -> RTC. */
const char *commands_cycle_mode(void)
{
    if (display_view == VIEW_RTC) {
        display_view = VIEW_JOYSTICK;
        commands_refresh_display();
        return "lectura ADC del joystick";
    }
    if (display_view == VIEW_JOYSTICK) {
        display_view = VIEW_LED;
        joystick_to_rgb(joystick_x, joystick_y);
        commands_refresh_display();
        return "RGB controlado por joystick";
    }
    if (display_view == VIEW_LED) {
        display_view = VIEW_PONG;
        pong_start();
        return "Pong";
    }
    display_view = VIEW_RTC;
    refresh_rtc_cache();
    commands_refresh_display();
    return "RTC SD3078";
}
// lista de comandos disponibles, con su sintaxis y descripcion de lo que hace cada uno.
// Literal es la configuración logica de cada uno, sus funciones, y que haran en cada caso.
void commands_print_help(command_send_fn send)
{
    send("Comandos (Enter ejecuta):\r\n"
         "  mco hsi|lse|pll  Selecciona fuente MCO1 en PA8.\r\n"
         "  div N            Divide MCO1 entre 1, 2, 3, 4 o 5.\r\n"
         "  adc              Lee VRx/PA0 y VRy/PA1 (0..4095).\r\n"
         "  screen joystick  Muestra los ejes en la OLED.\r\n"
         "  screen led       Muestra solo RGB y brillo.\r\n"
         "  screen pong      Inicia Pong en la OLED.\r\n"
         "  screen rtc       Muestra fecha y hora del RTC en la OLED.\r\n"
         "  rtc set YYYY-MM-DD HH:MM:SS  Ajusta fecha y hora.\r\n"
         "  rtc get          Lee fecha y hora del SD3078.\r\n"
         "  rtc status       Muestra fecha, hora y banderas del SD3078.\r\n"
         "  rtc osc          Consulta si el oscilador está listo y sus banderas.\r\n"
         "  i2c scan         Busca dispositivos I2C que respondan (ACK).\r\n" // esto es de prueba, luego se va
         "  adc rate N       Configura tasa de captura ADC en muestras/s.\r\n"
         "  adc capture      Captura 512 muestras de PA0 y PA1 con Timer/DMA.\r\n"
         "  adc data         Imprime las dos tablas de 512 muestras por UART.\r\n"
         "  SW en PA4        Cambia joystick, RGB, Pong y RTC.\r\n"
         "  rgb R G B        Define color base (cada valor 0..255).\r\n"
         "  brightness N     Ajusta brillo digital WS2812B (0..255).\r\n"
         "  off              Apaga los cuatro pixeles.\r\n"
         "  status           Muestra reloj, joystick, LED y pantalla.\r\n"
         "  help             Muestra esta ayuda.\r\n");
}

void commands_print_status(command_send_fn send)
{
    char message[360];
    char rtc_message[120];
    rtc_datetime_t date_time;
    rtc_sd3078_status_t rtc_status;
    const char *screen = (display_view == VIEW_LED) ? "rgb" :
                         (display_view == VIEW_PONG) ? "pong" :
                         (display_view == VIEW_RTC) ? "rtc" : "joystick";
     //intenta leer rtc si lo logra, arma un mensaje con la fecha y hora, si no lo logra, arma un mensaje de error.
    if (rtc_sd3078_read(&date_time, &rtc_status)) {
        (void)snprintf(rtc_message, sizeof(rtc_message),
                       "SD3078: %04u-%02u-%02u %02u:%02u:%02u OSC_RDY=%s OSF=%u BLF=%u RTCF=%u\r\n",
                       (unsigned int)date_time.year, (unsigned int)date_time.month,
                       (unsigned int)date_time.day, (unsigned int)date_time.hour,
                       (unsigned int)date_time.minute, (unsigned int)date_time.second,
                       rtc_status.oscillator_ready ? "si" : "no",
                       (unsigned int)rtc_status.oscillator_stop_flag,
                       (unsigned int)rtc_status.battery_low,
                       (unsigned int)rtc_status.power_on_reset);
    } else {
        (void)snprintf(rtc_message, sizeof(rtc_message), "SD3078: sin respuesta en 0x32\r\n");
    }
    (void)snprintf(message, sizeof(message),
                   "SYSCLK=%lu Hz; MCO1 PA8=%s %lu/%lu=%lu Hz\r\n"
                   "ADC 12-bit PA0/PA1: X=%u Y=%u /4095; OLED=%s; captura=%lu Hz\r\n"
                   "WS2812B PB12: LEDs=4 RGB=(%u,%u,%u) brillo=%u/255\r\n%s",
                   (unsigned long)mco_sysclk_frequency_hz(), mco_source_name(),
                   (unsigned long)mco_source_frequency_hz(),
                   (unsigned long)mco_divider(),
                   (unsigned long)mco_output_frequency_hz(),
                   (unsigned int)joystick_x, (unsigned int)joystick_y, screen,
                   (unsigned long)joystick_adc_capture_rate(),
                   (unsigned int)ws2812_red(), (unsigned int)ws2812_green(),
                   (unsigned int)ws2812_blue(),
                   (unsigned int)ws2812_brightness(), rtc_message);
    send(message);
}

/* Lee los registros del SD3078 y deja que status añada sus banderas de diagnóstico. */
static void print_rtc_time(command_send_fn send, uint8_t include_status)
{
    rtc_datetime_t date_time;
    rtc_sd3078_status_t rtc_status;
    char message[144];

    if (!rtc_sd3078_init()) {
        send("SD3078 no responde en la direccion 0x32.\r\n");
        return;
    }
    if (!rtc_sd3078_read(&date_time, &rtc_status)) {
        send("Error leyendo los registros SD3078.\r\n");
        return;
    }
    if (!rtc_sd3078_datetime_is_valid(&date_time)) {
        send("SD3078 respondio, pero fecha/hora no es valida; ajustala con rtc set.\r\n");
        return;
    }

    if (include_status != 0U) {
        (void)snprintf(message, sizeof(message),
                       "SD3078 %04u-%02u-%02u %02u:%02u:%02u DOW=%u OSC_RDY=%u OSF=%u BLF=%u RTCF=%u\r\n",
                       (unsigned int)date_time.year, (unsigned int)date_time.month,
                       (unsigned int)date_time.day, (unsigned int)date_time.hour,
                       (unsigned int)date_time.minute, (unsigned int)date_time.second,
                       (unsigned int)date_time.weekday,
                       (unsigned int)rtc_status.oscillator_ready,
                       (unsigned int)rtc_status.oscillator_stop_flag,
                       (unsigned int)rtc_status.battery_low,
                       (unsigned int)rtc_status.power_on_reset);
    } else {
        (void)snprintf(message, sizeof(message),
                       "SD3078 %04u-%02u-%02u %02u:%02u:%02u DOW=%u\r\n",
                       (unsigned int)date_time.year, (unsigned int)date_time.month,
                       (unsigned int)date_time.day, (unsigned int)date_time.hour,
                       (unsigned int)date_time.minute, (unsigned int)date_time.second,
                       (unsigned int)date_time.weekday);
    }
    send(message);
}

/* Ejecuta un comando validando argumentos y delegando el trabajo al módulo. */
void commands_execute(const char *line, command_send_fn send)
{
    char argument[12] = {0};
    char extra;
    unsigned int red, green, blue, value;
    unsigned int year, month, day, hour, minute, second;
    // se compara la linea escrita con los comandos disponibles, si coincide, se ejecuta la funcion correspondiente, si no coincide, se envia un mensaje de error.
    if ((strcmp(line, "help") == 0) || (strcmp(line, "?") == 0)) {
        commands_print_help(send);
    } else if (strcmp(line, "status") == 0) {
        commands_print_status(send);
    } else if (strcmp(line, "i2c scan") == 0) {
    //Obtiene el canal de I2C esto es prueba, luego se va, y escanea todas las direcciones posibles de 7 bits (0x08 a 0x77) para ver si hay algún dispositivo que responda con un ACK. Si encuentra alguno, imprime la dirección en hexadecimal.
        I2C_HandleTypeDef *bus = i2c_bus_handle();
        unsigned int found = 0U;
        char message[64];
        GPIO_PinState scl_level = HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_8); // Lee los pines del bus I2C1 (PB8 para SCL y PB9 para SDA) para mostrar su estado lógico antes de iniciar el escaneo.
        GPIO_PinState sda_level = HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_9);
        send("Bus I2C1 PB8/PB9: buscando direcciones...\r\n");
        (void)snprintf(message, sizeof(message),
                       "Reposo logico: SCL=%u SDA=%u (no mide voltaje)\r\n",
                       (unsigned int)scl_level, (unsigned int)sda_level);
        send(message);
        /* Escanea solo direcciones I2C de 7 bits reservadas para dispositivos normales. */
        for (uint8_t address = 0x08U; address <= 0x77U; ++address) {
            if (HAL_I2C_IsDeviceReady(bus, (uint16_t)(address << 1U),
                                      1U, 2U) == HAL_OK) {
                (void)snprintf(message, sizeof(message), "ACK en 0x%02X\r\n",
                               (unsigned int)address);
                send(message);
                found++;
            }
        }
        if (found == 0U) send("No hubo respuestas I2C.\r\n");
        else send("Fin del escaneo I2C.\r\n");
    } else if ((sscanf(line, "adc rate %u %c", &value, &extra) == 1)) {
        if (joystick_adc_set_capture_rate(value)) {
            char message[64];
            (void)snprintf(message, sizeof(message), "ok: tasa ADC=%lu muestras/s\r\n",
                           (unsigned long)joystick_adc_capture_rate());
            send(message);
        } else send("Tasa invalida: usa 1000..50000 muestras/s.\r\n");
    } else if (strcmp(line, "adc capture") == 0) {
        if (joystick_adc_capture_start()) send("Captura ADC iniciada: 512 pares; espera el aviso.\r\n");
        else send("No se pudo iniciar captura ADC.\r\n");
    } else if (strcmp(line, "adc data") == 0) {
        if (!joystick_adc_capture_is_available()) {
            send("No hay captura lista; usa adc capture y espera su finalizacion.\r\n");
        } else {
            char batch[128];
            size_t used = 0U;
            send("indice,PA0,PA1\r\n");
            for (uint16_t i = 0U; i < 512U; ++i) {
                int written = snprintf(&batch[used], sizeof(batch) - used,
                                       "%u,%u,%u\r\n", (unsigned int)i,
                                       (unsigned int)joystick_adc_capture_x(i),
                                       (unsigned int)joystick_adc_capture_y(i));
                if (written > 0) used += (size_t)written;
                if ((used > 96U) || (i == 511U)) {
                    send(batch);
                    used = 0U;
                }
            }
        }
    } else if (strcmp(line, "adc") == 0) {
        char message[64];
        joystick_adc_read(&joystick_x, &joystick_y);
        (void)snprintf(message, sizeof(message), "VRx=%u/4095  VRy=%u/4095\r\n",
                       (unsigned int)joystick_x, (unsigned int)joystick_y);
        send(message);
        commands_update_joystick(joystick_x, joystick_y);
    } else if ((sscanf(line, "rtc set %u-%u-%u %u:%u:%u %c",
                       &year, &month, &day, &hour, &minute, &second, &extra) == 6) &&
               (year <= 65535U) && (month <= 255U) && (day <= 255U) &&
               (hour <= 255U) && (minute <= 255U) && (second <= 255U)) {
        rtc_datetime_t date_time = {
            .year = (uint16_t)year, .month = (uint8_t)month, .day = (uint8_t)day,
            .hour = (uint8_t)hour, .minute = (uint8_t)minute, .second = (uint8_t)second
        };
        if (rtc_sd3078_init() && rtc_sd3078_set(&date_time)) {
            send("ok: fecha y hora RTC ajustadas\r\n");
        }
        else send("RTC set rechazado: revisa SD3078, escritura y fecha/hora (2000..2099).\r\n");
    } else if (strcmp(line, "rtc get") == 0) {
        print_rtc_time(send, 0U);
    } else if (strcmp(line, "rtc status") == 0) {
        print_rtc_time(send, 1U);
    } else if (strcmp(line, "rtc osc") == 0) {
        rtc_sd3078_status_t rtc_status;
        if (!rtc_sd3078_init()) send("SD3078 no responde en la direccion 0x32.\r\n");
        else if (!rtc_sd3078_read_status(&rtc_status)) send("No se pudieron leer las banderas SD3078.\r\n");
        else {
            char message[100];
            (void)snprintf(message, sizeof(message),
                           "OSC_RDY=%s OSF=%u BLF=%u RTCF=%u\r\n",
                           rtc_status.oscillator_ready ? "si" : "no",
                           (unsigned int)rtc_status.oscillator_stop_flag,
                           (unsigned int)rtc_status.battery_low,
                           (unsigned int)rtc_status.power_on_reset);
            send(message);
        }
    } else if (sscanf(line, "mco %11s %c", argument, &extra) == 1) {
        if (mco_set_source(argument) != 0U) commands_print_status(send);
        else send("Fuente invalida: usa hsi, lse o pll.\r\n");
    } else if ((sscanf(line, "div %u %c", &value, &extra) == 1) &&
               (mco_set_divider(value) != 0U)) {
        commands_print_status(send);
    } else if (sscanf(line, "screen %11s %c", argument, &extra) == 1) {
        if (strcmp(argument, "joystick") == 0) display_view = VIEW_JOYSTICK;
        else if (strcmp(argument, "led") == 0) display_view = VIEW_LED;
        else if (strcmp(argument, "pong") == 0) { display_view = VIEW_PONG; pong_start(); }
        else if (strcmp(argument, "rtc") == 0) {
            display_view = VIEW_RTC;
            refresh_rtc_cache();
        }
        else {
            send("Modo invalido: usa screen joystick, screen led, screen pong o screen rtc.\r\n");
            return;
        }
        commands_refresh_display();
        send("ok: pantalla actualizada\r\n");
    } else if (strcmp(line, "off") == 0) {
        ws2812_turn_off();
        if (display_view == VIEW_LED) commands_refresh_display();
        send("ok: pixeles apagados\r\n");
    } else if ((sscanf(line, "rgb %u %u %u %c", &red, &green, &blue, &extra) == 3) &&
               (red <= 255U) && (green <= 255U) && (blue <= 255U)) {
        ws2812_set_rgb((uint8_t)red, (uint8_t)green, (uint8_t)blue);
        if (display_view == VIEW_LED) commands_refresh_display();
        send("ok: color RGB aplicado\r\n");
    } else if ((sscanf(line, "brightness %u %c", &value, &extra) == 1) &&
               (value <= 255U)) {
        if ((display_view == VIEW_LED) || (display_view == VIEW_PONG)) {
            if (value > 50U) value = 50U;
        }
        ws2812_set_brightness((uint8_t)value);
        if (display_view == VIEW_LED) commands_refresh_display();
        if ((display_view == VIEW_PONG) || (display_view == VIEW_LED)) {
            send("Brillo en modo RGB/Pong limitado a 50/255.\r\n");
        }
        else send("ok: brillo actualizado\r\n");
    } else {
        send("Comando invalido; escribe help.\r\n");
    }
}
