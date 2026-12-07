/* Prueba independiente de una tira WS2812B de cuatro píxeles. */
#include "app.h"
#include "stm32f4xx_hal.h"
#include "system.h"

#include <stdio.h>
#include <string.h>

#define UART_BAUD             115200U
#define UART_RX_QUEUE_SIZE    128U
#define UART_LINE_SIZE        64U
#define UART_TIMEOUT_MS       100U
#define OLED_WIDTH            128U
#define OLED_HEIGHT           64U
#define OLED_BYTES            (OLED_WIDTH * OLED_HEIGHT / 8U)

#define WS2812_LED_COUNT      4U
#define WS2812_BITS_PER_LED   24U
#define WS2812_DATA_PIN       GPIO_PIN_12
#define WS2812_T0H_CYCLES     35U
#define WS2812_T1H_CYCLES     70U
#define WS2812_BIT_CYCLES     130U

/* USART2 recibe por DMA; PB12 transmite los pulsos temporizados del WS2812B. */
static DMA_HandleTypeDef uart_dma;
static UART_HandleTypeDef uart2;
static I2C_HandleTypeDef i2c1;
static uint8_t oled_address;
static uint8_t oled_framebuffer[OLED_BYTES];

/* Los valores se guardan como RGB; la tira recibe los bytes en orden GRB. */
static uint8_t red = 0U;
static uint8_t green = 0U;
static uint8_t blue = 0U;
static uint8_t brightness = 32U; /* Inicio tenue para limitar la corriente de prueba. */
static uint8_t frame_pending = 1U;

/* DMA recibe en un anillo; app_loop lee los bytes sin frenar USART2. */
static uint8_t uart_rx_buffer[UART_RX_QUEUE_SIZE];
static uint16_t uart_rx_tail;
static char command_line[UART_LINE_SIZE];
static uint16_t command_length;
static uint8_t command_too_long;
static uint8_t ignore_lf_after_cr;

/* La función se define después de los helpers gráficos del SSD1306. */
static void oled_show_color(void);

/* Envía texto a picocom o al monitor serial, sin enviar el NUL final. */
static void uart_send(const char *text)
{
    (void)HAL_UART_Transmit(&uart2, (uint8_t *)text,
                            (uint16_t)strlen(text), UART_TIMEOUT_MS);
}

/* Espera hasta un ciclo DWT; evita que una interrupción alargue un pulso. */
static inline __attribute__((always_inline, optimize("O2")))
void wait_until_cycle(uint32_t deadline)
{
    while ((int32_t)(DWT->CYCCNT - deadline) < 0) { }
}

/* Emite un bit WS2812B con tiempos medidos en ciclos del núcleo de 100 MHz. */
static inline __attribute__((always_inline, optimize("O2")))
void send_ws2812_bit(uint8_t one)
{
    GPIOB->BSRR = WS2812_DATA_PIN; /* Flanco ascendente: empieza el bit. */
    uint32_t start = DWT->CYCCNT;
    uint32_t high_cycles = one ? WS2812_T1H_CYCLES : WS2812_T0H_CYCLES;
    wait_until_cycle(start + high_cycles);
    GPIOB->BSRR = (uint32_t)WS2812_DATA_PIN << 16U; /* Fin del pulso alto. */
    wait_until_cycle(start + WS2812_BIT_CYCLES);
}

/* Envía un byte de mayor a menor bit, como requiere el protocolo de la tira. */
static __attribute__((optimize("O2"))) void send_ws2812_byte(uint8_t value)
{
    for (int8_t bit = 7; bit >= 0; --bit) {
        send_ws2812_bit((uint8_t)((value >> bit) & 1U));
    }
}

/* Configura PB12 como GPIO y activa el contador de ciclos DWT para los pulsos. */
static void configure_led_data_pin(void)
{
    GPIO_InitTypeDef gpio = {0};
    __HAL_RCC_GPIOB_CLK_ENABLE();
    gpio.Pin = WS2812_DATA_PIN;
    gpio.Mode = GPIO_MODE_OUTPUT_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    HAL_GPIO_Init(GPIOB, &gpio);
    HAL_GPIO_WritePin(GPIOB, WS2812_DATA_PIN, GPIO_PIN_RESET);

    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0U;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
}

/* Envía los cuatro colores y deja DATA bajo >280 us para enclavar el frame. */
static void send_ws2812_frame(void)
{
    if (frame_pending == 0U) return;
    frame_pending = 0U;
    uint8_t scaled_red = (uint8_t)(((uint16_t)red * brightness) / 255U);
    uint8_t scaled_green = (uint8_t)(((uint16_t)green * brightness) / 255U);
    uint8_t scaled_blue = (uint8_t)(((uint16_t)blue * brightness) / 255U);

    /* 96 bits duran unos 125 us; se evitan interrupciones durante sus pulsos. */
    __disable_irq();
    for (uint8_t pixel = 0U; pixel < WS2812_LED_COUNT; ++pixel) {
        send_ws2812_byte(scaled_green); /* La tira espera el orden GRB. */
        send_ws2812_byte(scaled_red);
        send_ws2812_byte(scaled_blue);
    }
    GPIOB->BSRR = (uint32_t)WS2812_DATA_PIN << 16U; /* Mantiene la línea en bajo. */
    __enable_irq();

    HAL_Delay(1U); /* >280 us de bajo para que WS2812B copie el nuevo color. */
    if (oled_address != 0U) oled_show_color();
}

/* Configura I2C1 en PB8/PB9 para la pantalla SSD1306. */
static void configure_oled_i2c(void)
{
    GPIO_InitTypeDef gpio = {0};
    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_I2C1_CLK_ENABLE();
    gpio.Pin = GPIO_PIN_8 | GPIO_PIN_9;
    gpio.Mode = GPIO_MODE_AF_OD;
    gpio.Pull = GPIO_PULLUP;
    gpio.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    gpio.Alternate = GPIO_AF4_I2C1;
    HAL_GPIO_Init(GPIOB, &gpio);

    i2c1.Instance = I2C1;
    i2c1.Init.ClockSpeed = 400000U;
    i2c1.Init.DutyCycle = I2C_DUTYCYCLE_2;
    i2c1.Init.OwnAddress1 = 0U;
    i2c1.Init.AddressingMode = I2C_ADDRESSINGMODE_7BIT;
    i2c1.Init.DualAddressMode = I2C_DUALADDRESS_DISABLE;
    i2c1.Init.OwnAddress2 = 0U;
    i2c1.Init.GeneralCallMode = I2C_GENERALCALL_DISABLE;
    i2c1.Init.NoStretchMode = I2C_NOSTRETCH_DISABLE;
    if (HAL_I2C_Init(&i2c1) != HAL_OK) Error_Handler();
}

/* El prefijo 0x00 indica SSD1306: el byte que sigue es un comando. */
static HAL_StatusTypeDef oled_send_command(uint8_t command)
{
    uint8_t packet[2] = {0x00U, command};
    return HAL_I2C_Master_Transmit(&i2c1, oled_address, packet,
                                   sizeof(packet), UART_TIMEOUT_MS);
}

/* Busca la OLED en sus dos direcciones usuales y configura 128 x 64 píxeles. */
static uint8_t oled_init(void)
{
    /* Cada par es comando/parámetro; 0x20,0x02 selecciona memoria por páginas. */
    static const uint8_t commands[] = {
        0xAE, 0xD5, 0x80, 0xA8, 0x3F, 0xD3, 0x00, 0x40, 0x8D, 0x14,
        0x20, 0x02, 0xA1, 0xC8, 0xDA, 0x12, 0x81, 0x7F, 0xD9, 0xF1,
        0xDB, 0x40, 0xA4, 0xA6, 0xAF
    };
    const uint8_t addresses[] = {0x3CU << 1, 0x3DU << 1};
    oled_address = 0U;
    for (uint8_t i = 0U; i < 2U; ++i) {
        if (HAL_I2C_IsDeviceReady(&i2c1, addresses[i], 2U, 20U) == HAL_OK) {
            oled_address = addresses[i];
            break;
        }
    }
    if (oled_address == 0U) return 0U;
    for (uint8_t i = 0U; i < sizeof(commands); ++i) {
        if (oled_send_command(commands[i]) != HAL_OK) {
            oled_address = 0U;
            return 0U;
        }
    }
    return 1U;
}

/* Dibuja los dígitos y etiquetas RGB/L que usamos para estado y brillo. */
static void oled_glyph(char character, uint8_t *columns)
{
    static const uint8_t digits[10][5] = {
        {0x3E,0x51,0x49,0x45,0x3E}, {0x00,0x42,0x7F,0x40,0x00},
        {0x42,0x61,0x51,0x49,0x46}, {0x21,0x41,0x45,0x4B,0x31},
        {0x18,0x14,0x12,0x7F,0x10}, {0x27,0x45,0x45,0x45,0x39},
        {0x3C,0x4A,0x49,0x49,0x30}, {0x01,0x71,0x09,0x05,0x03},
        {0x36,0x49,0x49,0x49,0x36}, {0x06,0x49,0x49,0x29,0x1E}
    };
    static const uint8_t r_letter[5] = {0x7F,0x09,0x19,0x29,0x46};
    static const uint8_t g_letter[5] = {0x3E,0x41,0x49,0x49,0x7A};
    static const uint8_t b_letter[5] = {0x7F,0x49,0x49,0x49,0x36};
    static const uint8_t l_letter[5] = {0x7F,0x40,0x40,0x40,0x40};
    static const uint8_t colon[5] = {0x00,0x36,0x36,0x00,0x00};
    memset(columns, 0, 5U); /* Espacio u otro carácter: cinco columnas apagadas. */
    if (character >= '0' && character <= '9') {
        memcpy(columns, digits[character - '0'], 5U);
    } else if (character == 'R') memcpy(columns, r_letter, 5U);
    else if (character == 'G') memcpy(columns, g_letter, 5U);
    else if (character == 'B') memcpy(columns, b_letter, 5U);
    else if (character == 'L') memcpy(columns, l_letter, 5U);
    else if (character == ':') memcpy(columns, colon, 5U);
}

/* Pinta una línea de texto 5x7; cada bit representa un píxel encendido. */
static void oled_draw_text(uint8_t x, uint8_t y, const char *text)
{
    while (*text != '\0' && x <= OLED_WIDTH - 6U) {
        uint8_t columns[5];
        oled_glyph(*text++, columns);
        for (uint8_t column = 0U; column < 5U; ++column) {
            for (uint8_t row = 0U; row < 7U; ++row) {
                if ((columns[column] & (1U << row)) != 0U) {
                    uint8_t pixel_y = (uint8_t)(y + row);
                    uint16_t index = (uint16_t)(pixel_y / 8U) * OLED_WIDTH + x + column;
                    oled_framebuffer[index] |= (uint8_t)(1U << (pixel_y % 8U));
                }
            }
        }
        x += 6U;
    }
}

/* Envía las ocho páginas de 128 bytes que forman la imagen 128 x 64. */
static void oled_flush(void)
{
    uint8_t packet[OLED_WIDTH + 1U];
    packet[0] = 0x40U; /* Este 0x40 es control I2C de datos, no comando SSD1306. */
    for (uint8_t page = 0U; page < 8U; ++page) {
        if (oled_send_command((uint8_t)(0xB0U | page)) != HAL_OK ||
            oled_send_command(0x00U) != HAL_OK ||
            oled_send_command(0x10U) != HAL_OK) return;
        memcpy(&packet[1], &oled_framebuffer[(uint16_t)page * OLED_WIDTH], OLED_WIDTH);
        if (HAL_I2C_Master_Transmit(&i2c1, oled_address, packet,
                                    sizeof(packet), UART_TIMEOUT_MS) != HAL_OK) return;
    }
}

/* Muestra las cuatro salidas RGB y el brillo actual en la OLED. */
static void oled_show_color(void)
{
    char line[8];
    memset(oled_framebuffer, 0, sizeof(oled_framebuffer));
    (void)snprintf(line, sizeof(line), "R:%3u", red);
    oled_draw_text(8U, 0U, line);
    (void)snprintf(line, sizeof(line), "G:%3u", green);
    oled_draw_text(8U, 16U, line);
    (void)snprintf(line, sizeof(line), "B:%3u", blue);
    oled_draw_text(8U, 32U, line);
    (void)snprintf(line, sizeof(line), "L:%3u", brightness);
    oled_draw_text(8U, 48U, line);
    oled_flush();
}

/* Configura DMA1 Stream5/Channel4 como receptor circular de USART2. */
static void configure_uart_dma(void)
{
    __HAL_RCC_DMA1_CLK_ENABLE();
    uart_dma.Instance = DMA1_Stream5;
    uart_dma.Init.Channel = DMA_CHANNEL_4;
    uart_dma.Init.Direction = DMA_PERIPH_TO_MEMORY;
    uart_dma.Init.PeriphInc = DMA_PINC_DISABLE;
    uart_dma.Init.MemInc = DMA_MINC_ENABLE;
    uart_dma.Init.PeriphDataAlignment = DMA_PDATAALIGN_BYTE;
    uart_dma.Init.MemDataAlignment = DMA_MDATAALIGN_BYTE;
    uart_dma.Init.Mode = DMA_CIRCULAR;
    uart_dma.Init.Priority = DMA_PRIORITY_HIGH;
    uart_dma.Init.FIFOMode = DMA_FIFOMODE_DISABLE;
    if (HAL_DMA_Init(&uart_dma) != HAL_OK) Error_Handler();

    /* Asocia este DMA al canal de recepción de USART2. */
    __HAL_LINKDMA(&uart2, hdmarx, uart_dma);
    HAL_NVIC_SetPriority(DMA1_Stream5_IRQn, 5U, 0U);
    HAL_NVIC_EnableIRQ(DMA1_Stream5_IRQn);
    if (HAL_UART_Receive_DMA(&uart2, uart_rx_buffer,
                             sizeof(uart_rx_buffer)) != HAL_OK) Error_Handler();
}

/* Activa USART2 TX/RX por PA2/PA3 para aceptar comandos terminados en Enter. */
static void configure_uart(void)
{
    GPIO_InitTypeDef gpio = {0};
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_USART2_CLK_ENABLE();
    gpio.Pin = GPIO_PIN_2 | GPIO_PIN_3;
    gpio.Mode = GPIO_MODE_AF_PP;
    gpio.Pull = GPIO_PULLUP;
    gpio.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    gpio.Alternate = GPIO_AF7_USART2;
    HAL_GPIO_Init(GPIOA, &gpio);

    uart2.Instance = USART2;
    uart2.Init.BaudRate = UART_BAUD;
    uart2.Init.WordLength = UART_WORDLENGTH_8B;
    uart2.Init.StopBits = UART_STOPBITS_1;
    uart2.Init.Parity = UART_PARITY_NONE;
    uart2.Init.Mode = UART_MODE_TX_RX;
    uart2.Init.HwFlowCtl = UART_HWCONTROL_NONE;
    uart2.Init.OverSampling = UART_OVERSAMPLING_16;
    HAL_NVIC_SetPriority(USART2_IRQn, 5U, 0U);
    HAL_NVIC_EnableIRQ(USART2_IRQn);
    if (HAL_UART_Init(&uart2) != HAL_OK) Error_Handler();
    configure_uart_dma();
}

/* Lista los comandos disponibles para controlar los cuatro LED direccionables. */
static void print_help(void)
{
    uart_send("Comandos (Enter ejecuta):\r\n"
              "  rgb R G B       Define color base (cada valor 0..255).\r\n"
              "  brightness N    Ajusta brillo global (0..255).\r\n"
              "  off             Apaga los cuatro pixeles.\r\n"
              "  status          Muestra color, brillo y cantidad de pixeles.\r\n"
              "  help            Muestra esta ayuda.\r\n");
}

/* Informa el color RGB pedido; al cable se transmite en orden GRB. */
static void print_status(void)
{
    char message[96];
    (void)snprintf(message, sizeof(message),
                   "WS2812B: LEDs=%u RGB=(%u,%u,%u) brillo=%u/255 PB12=DIN\r\n",
                   WS2812_LED_COUNT, red, green, blue, brightness);
    uart_send(message);
}

/* Marca que hay una imagen nueva para transmitir al terminar el DMA activo. */
static void request_frame_update(void)
{
    frame_pending = 1U;
}

/* Interpreta help/status/rgb/brightness/off y valida los límites de cada color. */
static void execute_command(void)
{
    unsigned int r, g, b, value;
    char extra;

    if (command_too_long != 0U) {
        uart_send("Error: comando demasiado largo.\r\n");
    } else if (command_length == 0U) {
        /* Una línea vacía solo presenta de nuevo el prompt. */
    } else if ((strcmp(command_line, "help") == 0) ||
               (strcmp(command_line, "?") == 0)) {
        print_help();
    } else if (strcmp(command_line, "status") == 0) {
        print_status();
    } else if (strcmp(command_line, "off") == 0) {
        red = green = blue = 0U;
        request_frame_update();
        uart_send("ok: pixeles apagados\r\n");
    } else if ((sscanf(command_line, "rgb %u %u %u %c", &r, &g, &b, &extra) == 3) &&
               (r <= 255U) && (g <= 255U) && (b <= 255U)) {
        red = (uint8_t)r;
        green = (uint8_t)g;
        blue = (uint8_t)b;
        request_frame_update();
        uart_send("ok: color RGB aplicado\r\n");
    } else if ((sscanf(command_line, "brightness %u %c", &value, &extra) == 1) &&
               (value <= 255U)) {
        brightness = (uint8_t)value;
        request_frame_update();
        uart_send("ok: brillo actualizado\r\n");
    } else {
        uart_send("Comando invalido; escribe help.\r\n");
    }

    command_length = 0U;
    command_too_long = 0U;
    command_line[0] = '\0';
    uart_send("> ");
}

/* Hace eco local y forma una orden cuando picocom envía Enter. */
static void process_uart_byte(uint8_t value)
{
    if ((value == '\n') && (ignore_lf_after_cr != 0U)) {
        ignore_lf_after_cr = 0U;
        return;
    }
    if ((value == '\r') || (value == '\n')) {
        ignore_lf_after_cr = (value == '\r');
        uart_send("\r\n");
        command_line[command_length] = '\0';
        execute_command();
        return;
    }

    ignore_lf_after_cr = 0U;
    (void)HAL_UART_Transmit(&uart2, &value, 1U, UART_TIMEOUT_MS);
    if (command_length < UART_LINE_SIZE - 1U) {
        command_line[command_length++] = (char)value;
    } else {
        command_too_long = 1U;
    }
}

/* USART2 IRQ deja que HAL atienda errores del periférico. */
void USART2_IRQHandler(void)
{
    HAL_UART_IRQHandler(&uart2);
}

/* El DMA circular actualiza NDTR; HAL atiende sus IRQ de mitad y fin. */
void DMA1_Stream5_IRQHandler(void)
{
    HAL_DMA_IRQHandler(&uart_dma);
}

/* Si HAL aborta la recepción por error, intenta iniciar de nuevo el anillo. */
void HAL_UART_ErrorCallback(UART_HandleTypeDef *handle)
{
    if ((handle->Instance == USART2) && (handle->RxState == HAL_UART_STATE_READY)) {
        (void)HAL_UART_Receive_DMA(handle, uart_rx_buffer, sizeof(uart_rx_buffer));
    }
}

/* Inicializa UART, PB12 y SSD1306; informa si la pantalla no responde. */
void app_init(void)
{
    configure_uart();
    configure_led_data_pin();
    configure_oled_i2c();

    uart_send("Prueba WS2812B: PB12 -> DIN, cuatro pixeles, brillo inicial 32/255.\r\n");
    if (oled_init()) uart_send("OLED SSD1306 detectada en I2C (PB8/PB9).\r\n");
    else uart_send("OLED no responde en 0x3C/0x3D; revisa VCC/GND/SCL/SDA.\r\n");
    print_help();
    uart_send("> ");
}

/* Atiende bytes recibidos por DMA y envía los nuevos colores por PB12. */
void app_loop(void)
{
    /* NDTR indica cuántos bytes faltan; así se calcula el índice escrito por DMA. */
    uint16_t write_index = (uint16_t)(UART_RX_QUEUE_SIZE -
                          __HAL_DMA_GET_COUNTER(uart2.hdmarx));
    write_index &= (UART_RX_QUEUE_SIZE - 1U);
    while (uart_rx_tail != write_index) {
        uint8_t value = uart_rx_buffer[uart_rx_tail];
        uart_rx_tail = (uint16_t)((uart_rx_tail + 1U) &
                                  (UART_RX_QUEUE_SIZE - 1U));
        process_uart_byte(value);
    }
    send_ws2812_frame();
}
