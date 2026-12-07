/* Coordina consola DMA, MCO, joystick/OLED y tira WS2812B en una sola app. */
#include "app.h"
#include "commands.h"
#include "i2c_bus.h"
#include "joystick_adc.h"
#include "mco.h"
#include "oled_ssd1306.h"
#include "rtc_sd3078.h"
#include "stm32f4xx_hal.h"
#include "system.h"
#include "ws2812.h"

#include <string.h>

#define UART_BAUD             115200U //velocidad de la consola serial
#define UART_RX_QUEUE_SIZE    128U /* Potencia de dos para envolver el índice con una máscara. */
#define UART_LINE_SIZE        64U //espacio maximo de comando recibido por la consola serial
#define UART_TIMEOUT_MS       100U //tiempo maximo de espera para transmitir un byte por la consola serial
#define ADC_UPDATE_PERIOD_MS  50U //intervalo minimo entre actualizaciones de la posición del joystick, en milisegundos
#define JOYSTICK_SWITCH_PIN   GPIO_PIN_4 //pin pa4 del microcontrolador, conectado al pulsador del joystick

static DMA_HandleTypeDef uart_rx_dma; 
static UART_HandleTypeDef uart2;
static uint8_t uart_rx_buffer[UART_RX_QUEUE_SIZE]; //zona de 128 bytes para almacenar los datos recibidos por la consola serial mediante DMA
static uint16_t uart_rx_tail; //posicion que leera continuación del buffer circular de recepción de la consola serial
static char command_line[UART_LINE_SIZE]; //acumulador de caracteres recibidos por la consola serial hasta recibir un CR o LF
static uint16_t command_length; //longitud del comando recibido
static uint8_t command_too_long; //indica si el comando recibido es demasiado largo
static uint8_t ignore_lf_after_cr; //indica si se debe ignorar el carácter LF después de un CR

/* SW is a contact to GND; PA4's pull-up makes a press read as zero. */
static void configure_joystick_switch(void)
{
    GPIO_InitTypeDef gpio = {0}; //todos los campos en cero
    __HAL_RCC_GPIOA_CLK_ENABLE(); //relog gpio A
    gpio.Pin = JOYSTICK_SWITCH_PIN; //selecciona el pin PA4
    gpio.Mode = GPIO_MODE_INPUT; //configura el pin como entrada
    gpio.Pull = GPIO_PULLUP; //habilita la resistencia de pull-up interna para que el pin lea 1 cuando no se presiona el pulsador
    HAL_GPIO_Init(GPIOA, &gpio); // inicializa el pin PA4 con la configuración definida
}

/* Debounces SW for 30 ms and reports one event on each press, not release. */
static uint8_t joystick_switch_was_pressed(void)
{
    static GPIO_PinState last_read = GPIO_PIN_SET;
    static GPIO_PinState stable_state = GPIO_PIN_SET;
    static uint32_t last_change_ms;
    GPIO_PinState reading = HAL_GPIO_ReadPin(GPIOA, JOYSTICK_SWITCH_PIN);
    uint32_t now = HAL_GetTick();
    if (reading != last_read) {
        last_read = reading;
        last_change_ms = now;
    }
    if (((now - last_change_ms) >= 30U) && (stable_state != reading)) {
        stable_state = reading;
        return (uint8_t)(stable_state == GPIO_PIN_RESET);
    } //solo se acepta un nuevo valor si ha pasado al menos 30 ms desde el último cambio de lectura y el estado estable ha cambiado
    return 0U;
}

/* Envía el texto de respuesta sin incluir el terminador NUL de C. */
static void uart_send(const char *text)
{
    (void)HAL_UART_Transmit(&uart2, (uint8_t *)text,
                            (uint16_t)strlen(text), UART_TIMEOUT_MS);
}

/*Configura DMA1 Stream5/Channel4 para recibir UART en modo circular. 
* DMA permite que los bytes recibidos se almacenen en memoria sin 
necesidad de intervención del procesador. */
static void configure_uart_rx_dma(void)
{
    __HAL_RCC_DMA1_CLK_ENABLE(); //Habilita el reloj del controlador DMA1
    uart_rx_dma.Instance = DMA1_Stream5; // Selecciona el Stream 5 del DMA1 para la recepción de UART
    uart_rx_dma.Init.Channel = DMA_CHANNEL_4; // Selecciona el canal 4 del Stream 5, que está asociado con la recepción de datos de USART2
    uart_rx_dma.Init.Direction = DMA_PERIPH_TO_MEMORY; // Configura la dirección de transferencia de datos desde el periférico (UART) hacia la memoria
    uart_rx_dma.Init.PeriphInc = DMA_PINC_DISABLE; // Deshabilita la incrementación de la dirección del periférico, ya que siempre se leerá desde el mismo registro de datos del UART
    uart_rx_dma.Init.MemInc = DMA_MINC_ENABLE; // Habilita la incrementación de la dirección de memoria, para que los datos recibidos se almacenen en posiciones consecutivas del buffer
    uart_rx_dma.Init.PeriphDataAlignment = DMA_PDATAALIGN_BYTE; 
    uart_rx_dma.Init.MemDataAlignment = DMA_MDATAALIGN_BYTE;
    uart_rx_dma.Init.Mode = DMA_CIRCULAR; // Configura el modo circular, lo que permite que el DMA continúe escribiendo en el buffer desde el principio una vez que se llena, creando un buffer circular
    uart_rx_dma.Init.Priority = DMA_PRIORITY_HIGH;
    uart_rx_dma.Init.FIFOMode = DMA_FIFOMODE_DISABLE;
    if (HAL_DMA_Init(&uart_rx_dma) != HAL_OK) Error_Handler();

    __HAL_LINKDMA(&uart2, hdmarx, uart_rx_dma);
    //habilitacion de la interrupcion del DMA1 Stream5 con prioridad 5 y subprioridad 0
    HAL_NVIC_SetPriority(DMA1_Stream5_IRQn, 5U, 0U);
    HAL_NVIC_EnableIRQ(DMA1_Stream5_IRQn);
    if (HAL_UART_Receive_DMA(&uart2, uart_rx_buffer,
                             sizeof(uart_rx_buffer)) != HAL_OK) Error_Handler();
}

/* Inicia USART2 por PA2/PA3 a 115200 8N1 y conecta su recepción DMA. */
static void configure_uart(void)
{
    GPIO_InitTypeDef gpio = {0};
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_USART2_CLK_ENABLE();
    gpio.Pin = GPIO_PIN_2 | GPIO_PIN_3; //selecciona los pines PA2 y PA3 para la configuración de la UART
    //recordar que PA2 es TX y PA3 es RX para USART2 en el STM32F411, por lo que reciben y transmiten mensajes
    gpio.Mode = GPIO_MODE_AF_PP;
    gpio.Pull = GPIO_PULLUP;
    gpio.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    gpio.Alternate = GPIO_AF7_USART2;
    HAL_GPIO_Init(GPIOA, &gpio); // aplica la configuración de los pines PA2 y PA3 para la UART
 
    uart2.Instance = USART2; //representa el periférico USART2 del microcontrolador STM32F411
    uart2.Init.BaudRate = UART_BAUD; //establece la velocidad de transmisión de datos a 115200 baudios
    uart2.Init.WordLength = UART_WORDLENGTH_8B; //establece la longitud de palabra a 8 bits, lo que significa que cada carácter transmitido o recibido constará de 8 bits de datos
    uart2.Init.StopBits = UART_STOPBITS_1; //establece el número de bits de parada a 1
    uart2.Init.Parity = UART_PARITY_NONE; //establece la paridad a "ninguna", lo que significa que no se utilizará un bit de paridad para la detección de errores
    uart2.Init.Mode = UART_MODE_TX_RX; //establece el modo de operación a transmisión y recepción, lo que permite enviar y recibir datos a través de la UART
    uart2.Init.HwFlowCtl = UART_HWCONTROL_NONE; //establece el control de flujo de hardware a "ninguno", lo que significa que no se utilizarán señales de control de flujo adicionales para la comunicación UART
    uart2.Init.OverSampling = UART_OVERSAMPLING_16; //establece la sobremuestreo a 16, lo que significa que el receptor de la UART muestreará cada bit 16 veces para mejorar la precisión de la detección de bits
    HAL_NVIC_SetPriority(USART2_IRQn, 5U, 0U);
    HAL_NVIC_EnableIRQ(USART2_IRQn);
    if (HAL_UART_Init(&uart2) != HAL_OK) Error_Handler();
    configure_uart_rx_dma();
}

/* Acumula caracteres con eco y ejecuta la orden al recibir CR o LF. */
static void process_uart_byte(uint8_t value)
{
    if ((value == '\n') && (ignore_lf_after_cr != 0U)) { // Ignora LF si vino inmediatamente después de un CR
        ignore_lf_after_cr = 0U;
        return;
    }
    if ((value == '\r') || (value == '\n')) { // Ejecuta el comando al recibir CR o LF, es decir lo interpreta como enter
        ignore_lf_after_cr = (value == '\r');
        uart_send("\r\n");
        command_line[command_length] = '\0';
        if (command_too_long != 0U) uart_send("Error: comando demasiado largo.\r\n");
        else commands_execute(command_line, uart_send);
        //prepara el buffer para recibir un nuevo comando, reiniciando la longitud y el indicador de comando demasiado largo
        command_length = 0U;
        command_too_long = 0U;
        command_line[0] = '\0';
        uart_send("> ");
        return;
    }

    ignore_lf_after_cr = 0U;
    (void)HAL_UART_Transmit(&uart2, &value, 1U, UART_TIMEOUT_MS); /* Eco local del micro. */
    if (command_length < (UART_LINE_SIZE - 1U)) {
        command_line[command_length++] = (char)value;
    } else {
        command_too_long = 1U;
    }
}

/* HAL despacha interrupciones de UART y DMA; los datos los consume app_loop. */
void USART2_IRQHandler(void) //delega la interrupción de la UART al manejador de HAL, que a su vez llama a HAL_UART_RxCpltCallback() cuando se completa la recepción de un byte 
{
    HAL_UART_IRQHandler(&uart2);
}

void DMA1_Stream5_IRQHandler(void) //delega la interrupción del DMA al manejador de HAL, que a su vez llama a HAL_UART_RxCpltCallback() cuando se completa la recepción de un byte  
{
    HAL_DMA_IRQHandler(&uart_rx_dma);
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *handle) //hal llama a esta función cuando ocurre un error en la UART, como un error de paridad o de framing
{
    if ((handle->Instance == USART2) && (handle->RxState == HAL_UART_STATE_READY)) {
        (void)HAL_UART_Receive_DMA(handle, uart_rx_buffer, sizeof(uart_rx_buffer));
    }
}

/* Inicializa todos los módulos y muestra ayuda/estado en la consola serial. */
void app_init(void)
{
    configure_uart();
    mco_init();
    i2c_bus_init();
    joystick_adc_init();
    configure_joystick_switch();
    ws2812_init();
    commands_init();

    uart_send("Aplicacion integrada: MCO + RTC + joystick/OLED + WS2812B.\r\n");
    if (rtc_sd3078_init()) uart_send("RTC SD3078 detectado en direccion I2C 0x32.\r\n");
    else uart_send("RTC SD3078 no responde en 0x32; revisa chip, VCC y bus I2C.\r\n");
    if (oled_ssd1306_init()) uart_send("OLED SSD1306 detectada en I2C (PB8/PB9).\r\n");
    else uart_send("OLED no responde en 0x3C/0x3D; revisa VCC/GND/SCL/SDA.\r\n");

    uint16_t x, y; //variables para almacenar las coordenadas del joystick
    joystick_adc_read(&x, &y); //lee las coordenadas del joystick y las almacena en las variables x e y
    commands_update_joystick(x, y); //actualiza la posición del joystick en la aplicación de comandos, para que la interfaz de usuario refleje la posición actual del joystick
    commands_print_help(uart_send);
    commands_print_status(uart_send);
    commands_refresh_display(); //actualiza la pantalla OLED con la información más reciente, como la posición del joystick y el estado de los LEDs WS2812B
    uart_send("> ");
}

/* Atiende bytes recibidos, refresca el joystick y transmite el LED si cambió. */
void app_loop(void)
{
    static uint32_t last_adc_update;
    uint16_t write_index = (uint16_t)(UART_RX_QUEUE_SIZE -
                           __HAL_DMA_GET_COUNTER(uart2.hdmarx));
    write_index &= UART_RX_QUEUE_SIZE - 1U;
    while (uart_rx_tail != write_index) { //mientras el índice de lectura del buffer circular de recepción de la consola serial (uart_rx_tail) sea diferente del índice de escritura (write_index), significa que hay datos nuevos para procesar    
        uint8_t value = uart_rx_buffer[uart_rx_tail]; //obtiene el byte de lectura actual
        uart_rx_tail = (uint16_t)((uart_rx_tail + 1U) & (UART_RX_QUEUE_SIZE - 1U)); //avanza la posición de lectura
        process_uart_byte(value); //entrega el byte recibido a la función que procesa los bytes recibidos por la consola serial, acumulando caracteres hasta recibir un CR o LF y ejecutando el comando correspondiente
    }

    if (joystick_adc_capture_service()) {
        uart_send("Captura ADC completa: 512 muestras por canal; usa adc data.\r\n");
    }
    if (joystick_switch_was_pressed()) {
        uart_send("Modo: ");
        uart_send(commands_cycle_mode());
        uart_send("\r\n");
    }

    if ((joystick_adc_capture_is_running() == 0U) &&
        ((HAL_GetTick() - last_adc_update) >= ADC_UPDATE_PERIOD_MS)) {
        uint16_t x, y;
        last_adc_update = HAL_GetTick();
        joystick_adc_read(&x, &y);
        commands_update_joystick(x, y);
    }
    commands_periodic_update();
    ws2812_update();
}
