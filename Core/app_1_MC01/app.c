/* MCO1 en PA8 y consola de comandos por USART2. */
#include "app.h"
#include "stm32f4xx_hal.h"
#include "system.h"

#include <stdio.h>
#include <string.h>

#define UART_BAUD      115200U
#define RX_QUEUE_SIZE  128U  /* Debe ser potencia de dos para usar la máscara. */
#define LINE_SIZE       48U
#define TX_TIMEOUT_MS  100U

/* Fuente elegida para MCO1; el PLL es SYSCLK a 100 MHz en este proyecto. */
typedef enum { MCO_HSI, MCO_LSE, MCO_PLL } McoSource;

static UART_HandleTypeDef uart2;
static uint8_t rx_byte;                     /* Byte que HAL completa en cada IRQ. */
static uint8_t rx_queue[RX_QUEUE_SIZE];
static volatile uint16_t rx_head;           /* Productor: interrupción UART. */
static volatile uint16_t rx_tail;           /* Consumidor: app_loop(). */
static char line[LINE_SIZE];
static uint16_t line_len;
static uint8_t line_too_long;
static uint8_t skip_lf;
static McoSource mco_source = MCO_PLL;      /* Arranca mostrando el máximo: PLL / 1. */
static uint32_t mco_divider = 1U;

/* Calcula la longitud real del texto para no enviar el NUL final por UART. */
static void uart_send(const char *text)
{
    (void)HAL_UART_Transmit(&uart2, (const uint8_t *)text,
                            (uint16_t)strlen(text), TX_TIMEOUT_MS);
}

/* Traduce el divisor solicitado al campo que espera la HAL de RCC. */
static uint32_t divider_hal(uint32_t divider)
{
    switch (divider) {
    case 2U: return RCC_MCODIV_2;
    case 3U: return RCC_MCODIV_3;
    case 4U: return RCC_MCODIV_4;
    case 5U: return RCC_MCODIV_5;
    default: return RCC_MCODIV_1;
    }
}

/* Cambia solo la señal de salida MCO1; SYSCLK se mantiene a 100 MHz. */
static void apply_mco(void)
{
    uint32_t source = RCC_MCO1SOURCE_PLLCLK;
    if (mco_source == MCO_HSI) source = RCC_MCO1SOURCE_HSI;
    if (mco_source == MCO_LSE) source = RCC_MCO1SOURCE_LSE;
    HAL_RCC_MCOConfig(RCC_MCO1, source, divider_hal(mco_divider));
}

/* Devuelve texto y frecuencia nominal de la fuente seleccionada. */
static const char *source_info(uint32_t *hz)
{
    if (mco_source == MCO_HSI) { *hz = HSI_VALUE; return "HSI"; }
    if (mco_source == MCO_LSE) { *hz = LSE_VALUE; return "LSE"; }
    *hz = HAL_RCC_GetSysClockFreq(); /* Aquí PLLCLK y SYSCLK son ambos 100 MHz. */
    return "PLLCLK";
}

/* Muestra fuente, divisor, frecuencia MCO1 y reloj del procesador. */
static void print_status(void)
{
    uint32_t input_hz;
    const char *name = source_info(&input_hz);
    char msg[112];

    (void)snprintf(msg, sizeof(msg),
                   "SYSCLK=%lu Hz; MCO1 PA8=%s %lu Hz /%lu = %lu Hz\r\n",
                   (unsigned long)HAL_RCC_GetSysClockFreq(), name,
                   (unsigned long)input_hz, (unsigned long)mco_divider,
                   (unsigned long)(input_hz / mco_divider));
    uart_send(msg);
}

/* Explica cada comando disponible en la consola. */
static void print_help(void)
{
    static const char help[] =
        "Comandos (Enter ejecuta):\r\n"
        "  mco hsi  Muestra HSI (~16 MHz) en MCO1/PA8.\r\n"
        "  mco lse  Muestra LSE (32768 Hz nominales) en MCO1/PA8.\r\n"
        "  mco pll  Muestra PLLCLK (100 MHz) en MCO1/PA8.\r\n"
        "  div N    Divide MCO1 entre N; N = 1, 2, 3, 4 o 5.\r\n"
        "  status   Informa SYSCLK, fuente MCO1, divisor y salida.\r\n"
        "  help     Muestra esta ayuda.\r\n";
    uart_send(help);
}

/* Interpreta una línea y confirma por serial cada configuración aplicada. */
static void execute_command(void)
{
    char arg[8] = {0};
    char extra;
    unsigned int divider;
    uint8_t valid = 1U;

    if (line_too_long != 0U) {
        uart_send("Error: linea muy larga.\r\n");
    } else if (line_len == 0U) {
        /* Enter sin texto solo vuelve a mostrar el prompt. */
    } else if ((strcmp(line, "help") == 0) || (strcmp(line, "?") == 0)) {
        print_help();
    } else if (strcmp(line, "status") == 0) {
        print_status();
    } else if (sscanf(line, "mco %7s %c", arg, &extra) == 1) {
        if      (strcmp(arg, "hsi") == 0) mco_source = MCO_HSI;
        else if (strcmp(arg, "lse") == 0) mco_source = MCO_LSE;
        else if (strcmp(arg, "pll") == 0) mco_source = MCO_PLL;
        else valid = 0U;

        if (valid != 0U) { apply_mco(); print_status(); }
        else uart_send("Fuente invalida: hsi/lse/pll\r\n");
    } else if ((sscanf(line, "div %u %c", &divider, &extra) == 1) &&
               (divider >= 1U) && (divider <= 5U)) {
        mco_divider = divider;
        apply_mco();
        print_status();
    } else {
        uart_send("Comando invalido; escribe help.\r\n");
    }

    /* Limpia la línea y deja al usuario listo para el siguiente comando. */
    line_len = 0U;
    line_too_long = 0U;
    line[0] = '\0';
    uart_send("> ");
}

/* Acumula el eco y usa Enter (CR, LF o CRLF) para ejecutar el comando. */
static void process_byte(uint8_t c)
{
    if ((c == '\n') && (skip_lf != 0U)) { skip_lf = 0U; return; }
    if ((c == '\r') || (c == '\n')) {
        skip_lf = (c == '\r');
        uart_send("\r\n");
        line[line_len] = '\0';
        execute_command();
        return;
    }

    skip_lf = 0U;
    (void)HAL_UART_Transmit(&uart2, &c, 1U, TX_TIMEOUT_MS); /* Eco del micro, no de picocom. */
    if (line_len < (LINE_SIZE - 1U)) line[line_len++] = (char)c;
    else line_too_long = 1U;
}

/* Lee la cola que llena USART2_IRQHandler y procesa caracteres en contexto normal. */
void app_loop(void)
{
    while (rx_tail != rx_head) {
        uint8_t c = rx_queue[rx_tail];
        rx_tail = (uint16_t)((rx_tail + 1U) & (RX_QUEUE_SIZE - 1U));
        process_byte(c);
    }
}

/* Configura PA2/PA3 como USART2 AF7 y UART a 115200 8N1. */
static void uart2_init(void)
{
    GPIO_InitTypeDef gpio = {0};

    __HAL_RCC_USART2_CLK_ENABLE();
    __HAL_RCC_GPIOA_CLK_ENABLE();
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
}

/* Rearma una recepción de un byte para que la ISR pueda volver a ejecutarse. */
static void uart_start_rx(void)
{
    if (HAL_UART_Receive_IT(&uart2, &rx_byte, 1U) != HAL_OK) Error_Handler();
}

/* Entrega la interrupción de USART2 a HAL. */
void USART2_IRQHandler(void)
{
    HAL_UART_IRQHandler(&uart2);
}

/* La ISR guarda el byte y vuelve a armar la siguiente recepción. */
void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART2) {
        uint16_t next = (uint16_t)((rx_head + 1U) & (RX_QUEUE_SIZE - 1U));
        if (next != rx_tail) { rx_queue[rx_head] = rx_byte; rx_head = next; }
        uart_start_rx();
    }
}

/* Reinicia RX solo si HAL terminó/abortó la recepción por un error. */
void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
    if ((huart->Instance == USART2) && (huart->RxState == HAL_UART_STATE_READY)) {
        uart_start_rx();
    }
}

/* Arranca MCO1 y UART; SYSCLK ya quedó configurado a 100 MHz en main.c. */
void app_init(void)
{
    __HAL_RCC_GPIOA_CLK_ENABLE();
    apply_mco();
    uart2_init();
    uart_start_rx();
    uart_send("\r\nMC01 listo: MCO1 PLL /1, UART2 115200 8N1\r\n");
    print_help();
    print_status();
    uart_send("> ");
}
