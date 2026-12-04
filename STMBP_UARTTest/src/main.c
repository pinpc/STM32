#include "stm32f1xx_hal.h"

#include <ctype.h>
#include <string.h>

/* Blue Pill STM32F103C8T6
 * USART1 remapped pins: PB6 = TX (an TTL-RX), PB7 = RX (an TTL-TX)
 * On-board LED: PC13, active LOW
 */

#define BAUDRATE 115200U
#define LED_ON_TIME_MS 1000U
#define COMMAND_SIZE 32U

#define ENABLE_CYCLIC_SEND 1U
#define ENABLE_UART_RESPONSE 1U
#define CYCLIC_SEND_TIME_MS 1000U

#if ENABLE_UART_RESPONSE
/* Ringpuffer fuer komplette, per Zeilenende abgeschlossene Kommandos.
 * Der IRQ befuellt ihn, main leert ihn. So gehen auch mehrere Kommandos,
 * die waehrend der Verarbeitung (PONG/1-s-Blinken) eintreffen, nicht
 * verloren, solange die Queue nicht voll ist. */
#define COMMAND_QUEUE_LEN 4U
#endif

static UART_HandleTypeDef huart1;

#if ENABLE_UART_RESPONSE
static uint8_t rx_byte;
static char command[COMMAND_SIZE + 1U] = {0};
static volatile size_t command_length = 0U;

static char command_queue[COMMAND_QUEUE_LEN][COMMAND_SIZE + 1U];
static volatile uint8_t queue_head = 0U; /* Schreibindex (IRQ) */
static volatile uint8_t queue_tail = 0U; /* Leseindex   (main) */
static volatile uint8_t queue_overflow = 0U;
#endif

static void SystemClock_Config(void);
static void GPIO_Init(void);
static void USART1_Init(void);
static void UART_Receive_Start(void);
static void Error_Handler(void);

static void uart_print(const char *text)
{
    HAL_UART_Transmit(&huart1, (uint8_t *)text, (uint16_t)strlen(text), 100U);
}

#if ENABLE_UART_RESPONSE
static void blink_connection_led(void)
{
    HAL_GPIO_WritePin(GPIOC, GPIO_PIN_13, GPIO_PIN_RESET); /* LED an (active LOW) */
    HAL_Delay(LED_ON_TIME_MS);                             /* 1 s warten */
    HAL_GPIO_WritePin(GPIOC, GPIO_PIN_13, GPIO_PIN_SET);   /* LED aus */
}

static size_t trim_command(char *cmd, size_t length)
{
    size_t start = 0U;

    while (start < length && isspace((unsigned char)cmd[start]))
    {
        ++start;
    }

    while (length > start && isspace((unsigned char)cmd[length - 1U]))
    {
        --length;
    }

    if (start > 0U)
    {
        memmove(cmd, &cmd[start], length - start);
    }

    cmd[length - start] = '\0';
    return length - start;
}

static int command_is_ping(const char *cmd, size_t length)
{
    size_t index;

    /* Akzeptiert "PIN" plus beliebiges 4. Zeichen, also z. B. "PING"
     * und "PINF" (letztes Zeichen wird nicht geprueft). */
    if (length != 4U)
    {
        return 0;
    }

    for (index = 0U; index < 3U; ++index)
    {

        if (toupper((unsigned char)cmd[index]) != "PIN"[index])
        {
            return 0;
        }
    }

    return 1;
}
#endif

int main(void)
{
#if ENABLE_CYCLIC_SEND
    uint32_t last_send_time = 0U;
#endif

    HAL_Init();
    SystemClock_Config();
    GPIO_Init();
    USART1_Init();

    HAL_Delay(100U);
    uart_print("UART READY - send PING\r\n");

#if ENABLE_UART_RESPONSE
    UART_Receive_Start();
#endif

    for (;;)
    {
        uint32_t now = HAL_GetTick();

#if ENABLE_CYCLIC_SEND
        if ((now - last_send_time) >= CYCLIC_SEND_TIME_MS)
        {
            last_send_time = now;
            uart_print("CYCLIC TEST\r\n");
        }
#endif

#if ENABLE_UART_RESPONSE
        /* Alle fertigen Kommandos aus der Queue abarbeiten. Der IRQ befuellt
         * die Queue waehrend der Verarbeitung weiter -> kein Byte-Verlust
         * (bis zur Queue-Tiefe). */
        while (queue_tail != queue_head)
        {
            char local_command[COMMAND_SIZE + 1U];
            size_t length;

            /* Eintrag kopieren, dann Slot freigeben (tail++), BEVOR verarbeitet
             * wird. So kann der IRQ den Slot sofort wiederverwenden. */
            __disable_irq();
            memcpy(local_command, command_queue[queue_tail], sizeof(local_command));
            queue_tail = (uint8_t)((queue_tail + 1U) % COMMAND_QUEUE_LEN);
            __enable_irq();

            length = trim_command(local_command, strlen(local_command));

            if (command_is_ping(local_command, length))
            {
                uart_print("PONG\r\n");
                blink_connection_led(); /* LED 1 s an (HAL_Delay) */
            }
            else if (length > 0U)
            {
                uart_print("ERROR: send PING\r\n");
            }
        }

        if (queue_overflow)
        {
            __disable_irq();
            queue_overflow = 0U;
            __enable_irq();
            uart_print("ERROR: overflow\r\n");
        }
#endif

        __WFI();
    }
}

static void GPIO_Init(void)
{
    GPIO_InitTypeDef gpio = {0};

    /* ------------------------------------------------------------------
     * Takte fuer die Peripherie einschalten (RCC->APB2ENR).
     * Ohne gesetzten Takt sind die Register eines Ports "tot": Schreib-
     * zugriffe auf CRL/CRH/ODR usw. werden nicht wirksam.
     * ---
     * __HAL_RCC_GPIOx_CLK_ENABLE() setzt das jeweilige Bit in RCC->APB2ENR
     * und macht danach einen Dummy-Read (Clock-Stabilisierung):
     *   GPIOA:  RCC->APB2ENR |= (1UL << 2)   (IOPAEN)
     *   GPIOB:  RCC->APB2ENR |= (1UL << 3)   (IOPBEN)
     *   GPIOC:  RCC->APB2ENR |= (1UL << 4)   (IOPCEN)
     *   AFIO :  RCC->APB2ENR |= (1UL << 0)   (AFIOEN)
     * ------------------------------------------------------------------ */
    __HAL_RCC_GPIOA_CLK_ENABLE(); /* APB2ENR bit 2   (IOPAEN) */
    __HAL_RCC_GPIOB_CLK_ENABLE(); /* APB2ENR bit 3   (IOPBEN) */
    __HAL_RCC_GPIOC_CLK_ENABLE(); /* APB2ENR bit 4   (IOPCEN) */
    __HAL_RCC_AFIO_CLK_ENABLE();  /* APB2ENR bit 0   (AFIOEN) */

    /* ------------------------------------------------------------------
     * Pin-Remapping ueber das AFIO->MAPR-Register.
     * - SWJ_CFG = 010: JTAG aus, SWD bleibt -> gibt PB3/PB4/PA15 wieder frei.
     * - USART1_REMAP = 1: USART1 von PA9/PA10 auf PB6/PB7 umlegen.
     *   (In MAPR: SWJ_CFG bits [26:24], USART1_REMAP bit 2)
     * ------------------------------------------------------------------ */
    __HAL_AFIO_REMAP_SWJ_NOJTAG();    /* AFIO->MAPR: SWJ_CFG = JTAGDISABLE */
    __HAL_AFIO_REMAP_USART1_ENABLE(); /* AFIO->MAPR: bit 2 = USART1_REMAP */

    /* ------------------------------------------------------------------
     * PC13 als Ausgang (on-board LED, active LOW).
     * Zuerst Ausgangspegel setzen -> HAL_GPIO_WritePin schreibt in
     * GPIOC->BSRR (bit 13 setzen = HIGH => LED aus bei active LOW).
     * ------------------------------------------------------------------ */
    HAL_GPIO_WritePin(GPIOC, GPIO_PIN_13, GPIO_PIN_SET); /* GPIOC->BSRR bit 13 */

    gpio.Pin = GPIO_PIN_13;
    gpio.Mode = GPIO_MODE_OUTPUT_PP;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    /* HAL_GPIO_Init konfiguriert GPIOC->CRH fuer Pin 13 (obere Haelfte CRH):
     *   CNF13 = 00  -> General purpose output push-pull
     *   MODE13= 10  -> Output mode, max. 2 MHz
     * (CRL gilt fuer Pins 0..7, CRH fuer Pins 8..15; je Pin 4 Bit.) */
    HAL_GPIO_Init(GPIOC, &gpio); /* GPIOC->CRH bits [23:20] = 0b0010 */
}

static void USART1_Init(void)
{
    GPIO_InitTypeDef gpio = {0};

    /* ------------------------------------------------------------------
     * USART1-Takt einschalten: RCC->APB2ENR bit 14 (USART1EN).
     * Das HAL-Makro setzt das Bit und macht einen Dummy-Read zur
     * Clock-Stabilisierung, damit die USART-Register sofort nutzbar sind.
     * ------------------------------------------------------------------ */
    __HAL_RCC_USART1_CLK_ENABLE(); /* RCC->APB2ENR |= (1UL << 14) */

    /* ------------------------------------------------------------------
     * PB6 = USART1_TX (per Remap): Alternate Function Push-Pull.
     * HAL_GPIO_Init schreibt GPIOB->CRL (Pins 0..7), Pin 6:
     *   CNF6 = 10  -> Alternate function output push-pull
     *   MODE6= 11  -> Output mode, max. 50 MHz
     * (CRL bits [27:24] = 0b1011 fuer Pin 6)
     * ------------------------------------------------------------------ */
    gpio.Pin = GPIO_PIN_6;
    gpio.Mode = GPIO_MODE_AF_PP;
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(GPIOB, &gpio); /* GPIOB->CRL bits [27:24] = 0b1011 */

    /* ------------------------------------------------------------------
     * PB7 = USART1_RX (per Remap): Eingang mit Pull-Up.
     * HAL_GPIO_Init schreibt GPIOB->CRL fuer Pin 7:
     *   CNF7 = 10  -> Input with pull-up / pull-down
     *   MODE7= 00  -> Input mode
     * Die Pull-Richtung waehlt das ODR-Bit:
     *   GPIOB->ODR bit7 = 1 -> Pull-Up  (hier gesetzt)
     *   GPIOB->ODR bit7 = 0 -> Pull-Down
     * (CRL bits [31:28] = 0b1000 fuer Pull-Up)
     * ------------------------------------------------------------------ */
    gpio.Pin = GPIO_PIN_7;
    gpio.Mode = GPIO_MODE_INPUT;
    gpio.Pull = GPIO_PULLUP;
    HAL_GPIO_Init(GPIOB, &gpio); /* GPIOB->CRL bits [31:28] = 0b1000, ODR7 = 1 */

    /* ------------------------------------------------------------------
     * USART-Frame/Modus konfigurieren. HAL_UART_Init schreibt danach in:
     *   USART1->BRR : Baudrate-Teiler (115200 @ 72 MHz PCLK2)
     *   USART1->CR1 : UE(13)=1 enable, TE(3)=1 TX, RE(2)=1 RX,
     *                 M(12)=0 -> 8 Datenbit, PCE(10)=0 -> keine Paritaet
     *   USART1->CR2 : STOP[13:12]=00 -> 1 Stop-Bit
     *   USART1->CR3 : HwFlowCtl -> kein Hardware-Flow-Control
     *   USART1->CR1 : OVER8(15)=0 -> 16x Oversampling
     * ------------------------------------------------------------------ */
    huart1.Instance = USART1;
    huart1.Init.BaudRate = BAUDRATE;
    huart1.Init.WordLength = UART_WORDLENGTH_8B;
    huart1.Init.StopBits = UART_STOPBITS_1;
    huart1.Init.Parity = UART_PARITY_NONE;
    huart1.Init.Mode = UART_MODE_TX_RX;
    huart1.Init.HwFlowCtl = UART_HWCONTROL_NONE;
    huart1.Init.OverSampling = UART_OVERSAMPLING_16;

    if (HAL_UART_Init(&huart1) != HAL_OK)
    {
        Error_Handler();
    }

#if ENABLE_UART_RESPONSE
    /* ------------------------------------------------------------------
     * NVIC (Cortex-M3 Interrupt Controller) fuer USART1-Interrupt:
     *   NVIC->IP[USART1_IRQn]         : Prioritaet setzen (0 = hoechste)
     *   NVIC->ISER[(USART1_IRQn/32)]  : IRQ freischalten (Enable)
     * ------------------------------------------------------------------ */
    HAL_NVIC_SetPriority(USART1_IRQn, 0U, 0U); /* NVIC->IP[..]    */
    HAL_NVIC_EnableIRQ(USART1_IRQn);           /* NVIC->ISER bit  */
#endif
}

static void UART_Receive_Start(void)
{
#if ENABLE_UART_RESPONSE
    if (HAL_UART_Receive_IT(&huart1, &rx_byte, 1U) != HAL_OK)
    {
        Error_Handler();
    }
#endif
}

static void SystemClock_Config(void)
{
    RCC_OscInitTypeDef oscillator = {0};
    RCC_ClkInitTypeDef clocks = {0};

    oscillator.OscillatorType = RCC_OSCILLATORTYPE_HSI;
    oscillator.HSIState = RCC_HSI_ON;
    oscillator.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
    oscillator.PLL.PLLState = RCC_PLL_ON;
    oscillator.PLL.PLLSource = RCC_PLLSOURCE_HSI_DIV2;
    oscillator.PLL.PLLMUL = RCC_PLL_MUL9;

    if (HAL_RCC_OscConfig(&oscillator) != HAL_OK)
    {
        Error_Handler();
    }

    clocks.ClockType = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK |
                       RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
    clocks.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
    clocks.AHBCLKDivider = RCC_SYSCLK_DIV1;
    clocks.APB1CLKDivider = RCC_HCLK_DIV2;
    clocks.APB2CLKDivider = RCC_HCLK_DIV1;

    if (HAL_RCC_ClockConfig(&clocks, FLASH_LATENCY_2) != HAL_OK)
    {
        Error_Handler();
    }
}

void SysTick_Handler(void)
{
    HAL_IncTick();
}

#if ENABLE_UART_RESPONSE
void USART1_IRQHandler(void)
{
    HAL_UART_IRQHandler(&huart1);
}

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART1)
    {
        if (rx_byte == '\n' || rx_byte == '\r')
        {
            /* Zeilenende: wenn eine nicht-leere Zeile vorliegt, komplettes
             * Kommando in die Queue kopieren. Ist die Queue voll, wird ein
             * Overflow-Flag gesetzt (geht nur bei Ueberlast verloren). */
            if (command_length > 0U)
            {
                uint8_t next = (uint8_t)((queue_head + 1U) % COMMAND_QUEUE_LEN);

                if (next != queue_tail)
                {
                    memcpy(command_queue[queue_head], command, command_length);
                    command_queue[queue_head][command_length] = '\0';
                    queue_head = next;
                }
                else
                {
                    queue_overflow = 1U;
                }
            }
            command_length = 0U;
            command[0] = '\0';
        }
        else if (command_length < COMMAND_SIZE)
        {
            command[command_length++] = (char)rx_byte;
            command[command_length] = '\0';
        }
        else
        {
            /* Zeile zu lang: verwerfen, bis zum naechsten Zeilenende. */
            command_length = 0U;
            command[0] = '\0';
        }
        UART_Receive_Start();
    }
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART1)
    {
        UART_Receive_Start();
    }
}
#endif

static void Error_Handler(void)
{
    for (;;)
    {
        HAL_GPIO_TogglePin(GPIOC, GPIO_PIN_13);
        HAL_Delay(250U);
    }
}
