/* Lee el joystick y muestra X/Y por UART y en una OLED SSD1306. */
#include "app.h"
#include "stm32f4xx_hal.h"
#include "system.h"

#include <stdio.h>
#include <string.h>

#define REPORT_PERIOD_MS 250U
#define UART_BAUD 115200U
#define OLED_WIDTH 128U
#define OLED_HEIGHT 64U
#define OLED_BYTES (OLED_WIDTH * OLED_HEIGHT / 8U)

static ADC_HandleTypeDef adc1;
static UART_HandleTypeDef uart2;
static I2C_HandleTypeDef i2c1;
static uint8_t oled_address;
static uint8_t framebuffer[OLED_BYTES];

/* Envía una cadena completa a picocom o al monitor serial de VS Code. */
static void uart_send(const char *text)
{
    (void)HAL_UART_Transmit(&uart2, (const uint8_t *)text,
                            (uint16_t)strlen(text), 100U);
}

/* Configura PA0 y PA1 como entradas ADC de 12 bits. */
static void adc_init(void)
{
    GPIO_InitTypeDef gpio = {0};
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_ADC1_CLK_ENABLE();

    gpio.Pin = GPIO_PIN_0 | GPIO_PIN_1;
    gpio.Mode = GPIO_MODE_ANALOG;
    gpio.Pull = GPIO_NOPULL;
    HAL_GPIO_Init(GPIOA, &gpio);

    adc1.Instance = ADC1;
    adc1.Init.ClockPrescaler = ADC_CLOCK_SYNC_PCLK_DIV4;
    adc1.Init.Resolution = ADC_RESOLUTION_12B;
    adc1.Init.ScanConvMode = DISABLE;
    adc1.Init.ContinuousConvMode = DISABLE;
    adc1.Init.DiscontinuousConvMode = DISABLE;
    adc1.Init.ExternalTrigConvEdge = ADC_EXTERNALTRIGCONVEDGE_NONE;
    adc1.Init.ExternalTrigConv = ADC_SOFTWARE_START;
    adc1.Init.DataAlign = ADC_DATAALIGN_RIGHT;
    adc1.Init.NbrOfConversion = 1U;
    adc1.Init.DMAContinuousRequests = DISABLE;
    adc1.Init.EOCSelection = ADC_EOC_SINGLE_CONV;
    if (HAL_ADC_Init(&adc1) != HAL_OK) Error_Handler();
}

/* Lee un canal ADC y devuelve un valor entre 0 y 4095. */
static uint16_t adc_read(uint32_t channel)
{
    ADC_ChannelConfTypeDef config = {0};
    config.Channel = channel;
    config.Rank = 1U;
    config.SamplingTime = ADC_SAMPLETIME_84CYCLES;
    if (HAL_ADC_ConfigChannel(&adc1, &config) != HAL_OK) Error_Handler();
    if (HAL_ADC_Start(&adc1) != HAL_OK) Error_Handler();
    if (HAL_ADC_PollForConversion(&adc1, 20U) != HAL_OK) Error_Handler();
    uint16_t value = (uint16_t)HAL_ADC_GetValue(&adc1);
    (void)HAL_ADC_Stop(&adc1);
    return value;
}

/* USART2 transmite por PA2 a 115200 baudios, formato 8N1. */
static void uart_init(void)
{
    GPIO_InitTypeDef gpio = {0};
    __HAL_RCC_USART2_CLK_ENABLE();
    __HAL_RCC_GPIOA_CLK_ENABLE();
    gpio.Pin = GPIO_PIN_2;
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
    uart2.Init.Mode = UART_MODE_TX;
    uart2.Init.HwFlowCtl = UART_HWCONTROL_NONE;
    uart2.Init.OverSampling = UART_OVERSAMPLING_16;
    if (HAL_UART_Init(&uart2) != HAL_OK) Error_Handler();
}

/* Inicia I2C1 en PB8/PB9 (SCL/SDA) a 400 kHz. */
static void i2c_init(void)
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

/* Envía un comando SSD1306; el primer byte 0x00 indica control de comando. */
static HAL_StatusTypeDef oled_command(uint8_t command)
{
    uint8_t packet[2] = {0x00U, command};
    return HAL_I2C_Master_Transmit(&i2c1, oled_address, packet, 2U, 100U);
}

/* Detecta las direcciones I2C comunes 0x3C y 0x3D e inicializa el panel. */
static uint8_t oled_init(void)
{
    /*
     * Secuencia de arranque SSD1306: varios comandos van seguidos de un parámetro.
     * Cada byte se envía como comando I2C (prefijo 0x00 en oled_command()).
     *
     * 0xAE             apaga la imagen mientras configuramos el controlador.
     * 0xD5, 0x80       fija reloj/divisor interno de refresco del panel.
     * 0xA8, 0x3F       activa 64 filas: el controlador representa 64 como 63.
     * 0xD3, 0x00       deja el desplazamiento vertical en cero.
     * 0x40             selecciona la línea inicial cero (aquí es comando, no dato I2C).
     * 0x8D, 0x14       habilita la bomba de carga interna de la pantalla.
     * 0x20, 0x02       selecciona direccionamiento por páginas, usado por oled_flush().
     * 0xA1 y 0xC8      ajustan el sentido de columnas y filas a la orientación del módulo.
     * 0xDA, 0x12       configura las salidas COM para un panel de 128 x 64.
     * 0x81, 0x7F       fija el contraste (0x7F de un rango de 0x00 a 0xFF).
     * 0xD9, 0xF1       configura los tiempos eléctricos de precarga de píxeles.
     * 0xDB, 0x40       fija el nivel de referencia eléctrica VCOMH.
     * 0xA4             muestra el contenido de la memoria gráfica, no fuerza todo encendido.
     * 0xA6             usa imagen normal: bit encendido representa píxel encendido.
     * 0xAF             enciende la imagen después de terminar la configuración.
     *
     * Los valores 0x80, 0x3F, etc. son parámetros de los comandos anteriores;
     * no son instrucciones independientes. La SSD1306 guarda la imagen en su
     * memoria y la refresca; el STM32 vuelve a enviar los píxeles cada actualización.
     */
    static const uint8_t init_commands[] = {
        0xAE, 0xD5, 0x80, 0xA8, 0x3F, 0xD3, 0x00, 0x40, 0x8D, 0x14,
        0x20, 0x02, 0xA1, 0xC8, 0xDA, 0x12, 0x81, 0x7F, 0xD9, 0xF1,
        0xDB, 0x40, 0xA4, 0xA6, 0xAF
    };
    const uint8_t candidates[] = {0x3CU << 1, 0x3DU << 1};
    oled_address = 0U;
    for (uint8_t i = 0U; i < 2U; ++i) {
        if (HAL_I2C_IsDeviceReady(&i2c1, candidates[i], 2U, 20U) == HAL_OK) {
            oled_address = candidates[i];
            break;
        }
    }
    if (oled_address == 0U) return 0U;
    for (uint8_t i = 0U; i < sizeof(init_commands); ++i) {
        if (oled_command(init_commands[i]) != HAL_OK) {
            oled_address = 0U;
            return 0U;
        }
    }
    return 1U;
}

/* Devuelve columnas de una fuente mínima: solo caracteres usados en X/Y y cifras. */
static void glyph(char c, uint8_t *columns)
{
    static const uint8_t digits[10][5] = {
        {0x3E,0x51,0x49,0x45,0x3E}, {0x00,0x42,0x7F,0x40,0x00},
        {0x42,0x61,0x51,0x49,0x46}, {0x21,0x41,0x45,0x4B,0x31},
        {0x18,0x14,0x12,0x7F,0x10}, {0x27,0x45,0x45,0x45,0x39},
        {0x3C,0x4A,0x49,0x49,0x30}, {0x01,0x71,0x09,0x05,0x03},
        {0x36,0x49,0x49,0x49,0x36}, {0x06,0x49,0x49,0x29,0x1E}
    };
    static const uint8_t x_char[5] = {0x63,0x14,0x08,0x14,0x63};
    static const uint8_t y_char[5] = {0x07,0x08,0x70,0x08,0x07};
    static const uint8_t colon[5] = {0x00,0x36,0x36,0x00,0x00};
    memset(columns, 0, 5U);
    if (c >= '0' && c <= '9') memcpy(columns, digits[c - '0'], 5U);
    else if (c == 'X') memcpy(columns, x_char, 5U);
    else if (c == 'Y') memcpy(columns, y_char, 5U);
    else if (c == ':') memcpy(columns, colon, 5U);
}

/* Dibuja texto de una línea con fuente 5x7 sobre el búfer de pantalla. */
static void oled_text(uint8_t x, uint8_t y, const char *text)
{
    while (*text != '\0' && x <= OLED_WIDTH - 6U) {
        uint8_t columns[5];
        glyph(*text++, columns);
        for (uint8_t col = 0U; col < 5U; ++col) {
            for (uint8_t row = 0U; row < 7U; ++row) {
                if ((columns[col] & (1U << row)) != 0U) {
                    uint8_t pixel_y = (uint8_t)(y + row);
                    uint16_t index = (uint16_t)(pixel_y / 8U) * OLED_WIDTH + x + col;
                    framebuffer[index] |= (uint8_t)(1U << (pixel_y % 8U));
                }
            }
        }
        x += 6U;
    }
}

/* Copia el framebuffer de 1024 bytes a la OLED por páginas de 128 columnas. */
static void oled_flush(void)
{
    uint8_t packet[OLED_WIDTH + 1U];
    packet[0] = 0x40U;
    for (uint8_t page = 0U; page < 8U; ++page) {
        if (oled_command((uint8_t)(0xB0U | page)) != HAL_OK ||
            oled_command(0x00U) != HAL_OK || oled_command(0x10U) != HAL_OK) return;
        memcpy(&packet[1], &framebuffer[(uint16_t)page * OLED_WIDTH], OLED_WIDTH);
        if (HAL_I2C_Master_Transmit(&i2c1, oled_address, packet,
                                    sizeof(packet), 100U) != HAL_OK) return;
    }
}

/* Actualiza las dos líneas X/Y; también se reporta su valor por serial. */
static void oled_show(uint16_t x, uint16_t y)
{
    char line[8];
    memset(framebuffer, 0, sizeof(framebuffer));
    (void)snprintf(line, sizeof(line), "X:%4u", (unsigned int)x);
    oled_text(8U, 8U, line);
    (void)snprintf(line, sizeof(line), "Y:%4u", (unsigned int)y);
    oled_text(8U, 32U, line);
    oled_flush();
}

/* Inicializa periféricos; la app común ya configuró SYSCLK y el heartbeat. */
void app_init(void)
{
    uart_init();
    adc_init();
    i2c_init();
    uart_send("Joystick ADC: VRx=PA0, VRy=PA1; OLED SSD1306: SCL=PB8, SDA=PB9.\r\n");
    if (oled_init()) uart_send("OLED SSD1306 detectada (I2C 0x3C/0x3D).\r\n");
    else uart_send("OLED no responde en 0x3C/0x3D; sigue activa la salida serial.\r\n");
}

/* Lee y muestra los dos ejes cada 250 ms. */
void app_loop(void)
{
    static uint32_t last_report;
    uint32_t now = HAL_GetTick();
    if ((now - last_report) >= REPORT_PERIOD_MS) {
        char message[48];
        uint16_t x = adc_read(ADC_CHANNEL_0);
        uint16_t y = adc_read(ADC_CHANNEL_1);
        last_report = now;
        (void)snprintf(message, sizeof(message), "VRx=%u/4095  VRy=%u/4095\r\n",
                       (unsigned int)x, (unsigned int)y);
        uart_send(message);
        if (oled_address != 0U) oled_show(x, y);
    }
}
