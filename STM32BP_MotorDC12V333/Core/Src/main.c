#include "stm32f1xx_hal.h"
#include "FreeRTOS.h"
#include "task.h"
#include <stdlib.h>

/*
 * Configure this for the exact encoder and gearbox. 1320 is a working
 * assumption for an 11-edge/rev motor encoder, 30:1 gearbox and TIM3 x4
 * quadrature counting on TIM3 (PB4/PB5). Check the motor datasheet or
 * calibrate before relying on the displayed RPM.
 */
#define ENCODER_COUNTS_PER_OUTPUT_REV 1320U
#define RPM_SAMPLE_MIN_MS 1U
#define CONTROL_PERIOD_MS 10U
#define MAX_TARGET_RPM 3000
#define RPM_REPORT_PERIOD_MS 1000U  /* RPM-Textausgabe ueber UART jede Sekunde */

/* Totzone: |RPM| unter diesem Wert wird als 0 behandelt. Daempft das
 * Encoder-Rauschen im Stillstand (sonst schwankt die Anzeige um 0..4). */
#define RPM_DEADBAND 15

/* Initial integer PID gains. Tune these for the actual motor and load. */
#define PID_KP 2
#define PID_KI_NUM 1
#define PID_KI_DEN 100
#define PID_KD 0
#define PID_INTEGRAL_LIMIT 50000
#define LED_PWM_PERIOD_MS 1000U
#define LED_PWM_STEP_MS CONTROL_PERIOD_MS

TIM_HandleTypeDef htim2;
TIM_HandleTypeDef htim3;   /* Encoder-Interface: TIM3 (PB4/PB5) */
UART_HandleTypeDef huart1;
volatile int32_t g_motor_rpm = 0; /* Watch this variable in the debugger. */
volatile int32_t g_target_rpm = 0; /* Set via USART1: signed RPM followed by LF. */
volatile uint8_t g_led_duty_percent = 50U; /* PC13 LED duty: 0..100 %. */

static void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_TIM2_PWM_Init(void);
static void MX_TIM3_Encoder_Init(void);
static void MX_USART1_UART_Init(void);
static void Error_Handler(void);
static void MotorTask(void *argument);
static void UART_ProcessInput(void);
static void UART_ReportRpm(void);
static void UART_SendString(const char *s);
static void UART_SendNumber(const char *prefix, unsigned long value,
                            const char *suffix);
static void Led_UpdatePwm(uint32_t phase_ms);
static int16_t Motor_RunPid(int32_t target_rpm, int32_t measured_rpm,
                            int32_t *integral, int32_t *previous_measurement);

static int32_t Motor_GetRpm(uint16_t current_count,
                            uint16_t previous_count,
                            uint32_t elapsed_ms)
{
    /* TIM3 is a 16-bit up/down counter; correct the subtraction across wrap. */
    int32_t delta_counts = (int32_t)current_count - (int32_t)previous_count;
    if (delta_counts > 32767) {
        delta_counts -= 65536;
    } else if (delta_counts < -32768) {
        delta_counts += 65536;
    }

    /* Signed counts preserve direction; use 64-bit math to avoid overflow. */
    int32_t rpm = (int32_t)(((int64_t)delta_counts * 60000LL) /
                            ((int64_t)ENCODER_COUNTS_PER_OUTPUT_REV * elapsed_ms));

    /* Totzone: kleines Encoder-Rauschen im Stillstand als 0 werten. */
    if (rpm > -RPM_DEADBAND && rpm < RPM_DEADBAND) {
        rpm = 0;
    }
    return rpm;
}

/**
 * Set the H-bridge direction and PWM duty using TIM2 compare registers.
 * Positive values drive CH1; negative values drive CH2. The input is
 * clamped to +/-1000, matching TIM2 ARR=999 (approximately 0..100% duty).
 * HAL's compare helper writes TIM2_CCR1/CCR2; zeroing the opposite channel
 * prevents both direction inputs from being PWM-driven at once.
 */
static void Motor_SetSignedPwm(int16_t value)
{
    if (value > 1000) value = 1000;
    if (value < -1000) value = -1000;

    if (value >= 0) {
        __HAL_TIM_SET_COMPARE(&htim2, TIM_CHANNEL_1, (uint16_t)value);
        __HAL_TIM_SET_COMPARE(&htim2, TIM_CHANNEL_2, 0U);
    } else {
        __HAL_TIM_SET_COMPARE(&htim2, TIM_CHANNEL_1, 0U);
        __HAL_TIM_SET_COMPARE(&htim2, TIM_CHANNEL_2, (uint16_t)(-value));
    }
}

static int16_t Motor_RunPid(int32_t target_rpm, int32_t measured_rpm,
                            int32_t *integral, int32_t *previous_measurement)
{
    int32_t error = target_rpm - measured_rpm;
    int32_t derivative = measured_rpm - *previous_measurement;
    int32_t output;

    if (target_rpm == 0) {
        *integral = 0;
        *previous_measurement = measured_rpm;
        return 0;
    }

    *integral += error;
    if (*integral > PID_INTEGRAL_LIMIT) *integral = PID_INTEGRAL_LIMIT;
    if (*integral < -PID_INTEGRAL_LIMIT) *integral = -PID_INTEGRAL_LIMIT;

    output = (PID_KP * error) +
             ((PID_KI_NUM * *integral) / PID_KI_DEN) -
             (PID_KD * derivative);
    *previous_measurement = measured_rpm;

    if (output > 1000) output = 1000;
    if (output < -1000) output = -1000;
    return (int16_t)output;
}

static void Led_UpdatePwm(uint32_t phase_ms)
{
    uint32_t on_time_ms =
        ((uint32_t)g_led_duty_percent * LED_PWM_PERIOD_MS) / 100U;

    /* Blue Pill user LEDs are normally active-low on PC13. */
    HAL_GPIO_WritePin(GPIOC, GPIO_PIN_13,
                      (phase_ms < on_time_ms) ? GPIO_PIN_RESET : GPIO_PIN_SET);
}

static void UART_ProcessInput(void)
{
    static char command[16];
    static uint8_t length = 0;
    uint8_t byte;

    while (HAL_UART_Receive(&huart1, &byte, 1, 0) == HAL_OK) {
        if (byte == '\r' || byte == '\n') {
            if (length > 0) {
                command[length] = '\0';
                long requested_rpm = strtol(command, NULL, 10);
                if (requested_rpm > MAX_TARGET_RPM) requested_rpm = MAX_TARGET_RPM;
                if (requested_rpm < -MAX_TARGET_RPM) requested_rpm = -MAX_TARGET_RPM;
                g_target_rpm = (int32_t)requested_rpm;
                length = 0;
            }
        } else if ((byte == '-' && length == 0) ||
                   (byte >= '0' && byte <= '9')) {
            if (length < sizeof(command) - 1U) {
                command[length++] = (char)byte;
            }
        } else {
            length = 0;
        }
    }
}

/* Sendet den aktuellen Ist-RPM-Wert als Textzeile ueber USART1,
 * z. B. "RPM 1234 MAX 3000" bzw. "RPM -567 MAX 3000". Ohne printf,
 * damit keine newlib-Format-/Pufferabhaengigkeit entsteht. */
static void UART_ReportRpm(void)
{
    int32_t rpm = g_motor_rpm;
    uint16_t raw_cnt = (uint16_t)__HAL_TIM_GET_COUNTER(&htim3);

    UART_SendString("RPM ");
    if (rpm < 0) {
        UART_SendString("-");
        UART_SendNumber("", (unsigned long)(-rpm), "");
    } else {
        UART_SendNumber("", (unsigned long)rpm, "");
    }
    /* Rohzaehlerstand des Encoders: zeigt, ob bei hoher Drehzahl ueberhaupt
     * Counts ankommen. Aendert sich CNT beim Drehen, zaehlt der Encoder. */
    UART_SendNumber(" CNT ", (unsigned long)raw_cnt, "");
    UART_SendNumber(" MAX ", (unsigned long)MAX_TARGET_RPM, "\r\n");
}

/* Sendet einen C-String ueber USART1 (Laenge per strlen, kein printf). */
static void UART_SendString(const char *s)
{
    size_t n = 0;
    while (s[n] != '\0') {
        n++;
    }
    if (n > 0) {
        HAL_UART_Transmit(&huart1, (uint8_t *)s, (uint16_t)n, 100U);
    }
}

/* Wandelt eine unsigned long in Dezimaltext (ohne printf) und sendet sie
 * mit Praefix/Suffix. Vermeidet newlib-Format- und Pufferprobleme. */
static void UART_SendNumber(const char *prefix, unsigned long value,
                            const char *suffix)
{
    char digits[12];
    int i = 0;

    if (value == 0UL) {
        digits[i++] = '0';
    } else {
        while (value > 0UL && i < (int)sizeof(digits)) {
            digits[i++] = (char)('0' + (value % 10UL));
            value /= 10UL;
        }
    }

    UART_SendString(prefix);
    while (i > 0) {
        char c[2];
        c[0] = digits[--i];
        c[1] = '\0';
        UART_SendString(c);
    }
    UART_SendString(suffix);
}

int main(void)
{
    HAL_Init();
    SystemClock_Config();
    MX_GPIO_Init();
    MX_TIM2_PWM_Init();
    MX_TIM3_Encoder_Init();
    MX_USART1_UART_Init();

    HAL_TIM_PWM_Start(&htim2, TIM_CHANNEL_1);
    HAL_TIM_PWM_Start(&htim2, TIM_CHANNEL_2);
    HAL_TIM_Encoder_Start(&htim3, TIM_CHANNEL_ALL);

    /* R_EN and L_EN are wired together and controlled by PB0. */
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_0, GPIO_PIN_SET);
    Motor_SetSignedPwm(0); /* safe startup: motor remains stopped */

    if (xTaskCreate(MotorTask, "Motor", 512, NULL, 2, NULL) != pdPASS) {
        /* Heap fuer den Task reicht nicht; ohne Task kein Betrieb moeglich. */
        Error_Handler();
    }

    vTaskStartScheduler();

    /* Wird nur erreicht, wenn der Scheduler NICHT gestartet ist (Heap zu klein). */
    Error_Handler();
}

static void MotorTask(void *argument)
{
    (void)argument;
    uint16_t previous_count = (uint16_t)__HAL_TIM_GET_COUNTER(&htim3);
    uint32_t previous_time = HAL_GetTick();
    int32_t integral = 0;
    int32_t previous_measurement = 0;
    uint32_t led_phase_ms = 0;
    uint32_t last_report_time = HAL_GetTick();

    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(CONTROL_PERIOD_MS));
        UART_ProcessInput();

        led_phase_ms += LED_PWM_STEP_MS;
        if (led_phase_ms >= LED_PWM_PERIOD_MS) {
            led_phase_ms = 0;
        }
        Led_UpdatePwm(led_phase_ms);

        uint32_t now = HAL_GetTick();
        uint32_t elapsed_ms = now - previous_time;
        uint16_t current_count = (uint16_t)__HAL_TIM_GET_COUNTER(&htim3);

        if (elapsed_ms >= RPM_SAMPLE_MIN_MS) {
            g_motor_rpm = Motor_GetRpm(current_count, previous_count, elapsed_ms);
            previous_count = current_count;
            previous_time = now;
        }

        /* Ist-RPM jede Sekunde als Text ueber UART ausgeben. */
        if ((now - last_report_time) >= RPM_REPORT_PERIOD_MS) {
            last_report_time = now;
            UART_ReportRpm();
        }

        Motor_SetSignedPwm(Motor_RunPid(g_target_rpm, g_motor_rpm,
                                        &integral, &previous_measurement));
    }
}

static void SystemClock_Config(void)
{
    RCC_OscInitTypeDef osc = {0};
    RCC_ClkInitTypeDef clk = {0};

    /* Reine HSI-Konfiguration (wie im funktionierenden UART-Test):
     * HSI/2 = 4 MHz, x9 = 36 MHz. KEIN HSE/Quarz - der Quarz schwingt bei
     * diesem Blue Pill offenbar nicht zuverlaessig, was zu Haengern beim
     * Start fuehrte.
     */
    osc.OscillatorType = RCC_OSCILLATORTYPE_HSI;
    osc.HSIState = RCC_HSI_ON;
    osc.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
    osc.PLL.PLLState = RCC_PLL_ON;
    osc.PLL.PLLSource = RCC_PLLSOURCE_HSI_DIV2;
    osc.PLL.PLLMUL = RCC_PLL_MUL9;      /* 4 MHz x9 = 36 MHz */
    if (HAL_RCC_OscConfig(&osc) != HAL_OK) {
        Error_Handler();
    }

    /* SYSCLK=PLL, AHB=/1, APB1=/2, APB2=/1. Bei 36 MHz ist FLASH_LATENCY_1. */
    clk.ClockType = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK |
                    RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
    clk.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
    clk.AHBCLKDivider = RCC_SYSCLK_DIV1;
    clk.APB1CLKDivider = RCC_HCLK_DIV2;
    clk.APB2CLKDivider = RCC_HCLK_DIV1;

    if (HAL_RCC_ClockConfig(&clk, FLASH_LATENCY_1) != HAL_OK) {
        Error_Handler();
    }
}

static void MX_TIM2_PWM_Init(void)
{
    TIM_OC_InitTypeDef oc = {0};
    uint32_t tim2_clk_hz = HAL_RCC_GetPCLK1Freq();

    /* TIM2 haengt an APB1. Liegt PCLK1 geteilt vor (APB1 = HCLK/2), taktet
     * der Timer intern mit 2x PCLK1. Wir berechnen den Prescaler so, dass der
     * Zaehltakt 1 MHz ergibt -> mit ARR=999 bleibt die PWM-Frequenz 1 kHz,
     * unabhaengig von der tatsaechlichen Kernfrequenz (hier 36 MHz via HSI).
     */
    if ((RCC->CFGR & RCC_CFGR_PPRE1) != RCC_CFGR_PPRE1_DIV1) {
        tim2_clk_hz *= 2U;
    }

    __HAL_RCC_TIM2_CLK_ENABLE();
    htim2.Instance = TIM2;
    htim2.Init.Prescaler = (tim2_clk_hz / 1000000U) - 1U;  /* -> 1 MHz Tick */
    htim2.Init.CounterMode = TIM_COUNTERMODE_UP;
    htim2.Init.Period = 999;
    htim2.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
    HAL_TIM_PWM_Init(&htim2);
    oc.OCMode = TIM_OCMODE_PWM1;
    oc.Pulse = 0;
    oc.OCPolarity = TIM_OCPOLARITY_HIGH;
    oc.OCFastMode = TIM_OCFAST_DISABLE;
    HAL_TIM_PWM_ConfigChannel(&htim2, &oc, TIM_CHANNEL_1);
    HAL_TIM_PWM_ConfigChannel(&htim2, &oc, TIM_CHANNEL_2);
}

static void MX_TIM3_Encoder_Init(void)
{
    TIM_Encoder_InitTypeDef encoder = {0};

    /* TIM3 Partial Remap: CH1 -> PB4, CH2 -> PB5 (statt PA6/PA7).
     * PB4 ist zugleich JTAG-NJTRST; deshalb wird JTAG in MX_GPIO_Init per
     * SWJ_NOJTAG abgeschaltet (SWD auf PA13/PA14 bleibt fuer das Flashen aktiv).
     */
    __HAL_AFIO_REMAP_TIM3_PARTIAL();
    __HAL_RCC_TIM3_CLK_ENABLE();
    htim3.Instance = TIM3;
    /* TIM3 counts both encoder inputs (TI1 and TI2) in encoder mode 3.
     * PSC=0 keeps every qualified edge; ARR=0xFFFF makes CNT wrap at 16 bits.
     * HAL configures TIM3_SMCR, CCMR1, CCER, PSC and ARR.
     */
    htim3.Init.Prescaler = 0;
    htim3.Init.CounterMode = TIM_COUNTERMODE_UP;
    htim3.Init.Period = 0xFFFF;
    htim3.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
    encoder.EncoderMode = TIM_ENCODERMODE_TI12;
    encoder.IC1Polarity = TIM_ICPOLARITY_RISING;
    encoder.IC1Selection = TIM_ICSELECTION_DIRECTTI;
    encoder.IC1Prescaler = TIM_ICPSC_DIV1;
    /* Kein Digitalfilter (0): bei hoher Drehzahl mit schwachem Encoder-Signal
     * (z.B. 3 V Versorgung) werden sonst echte Flanken verschluckt -> RPM
     * faellt faelschlich auf 0. Filter bei Bedarf spaeter auf 2..3 erhoehen.
     */
    encoder.IC1Filter = 0;
    encoder.IC2Polarity = TIM_ICPOLARITY_RISING;
    encoder.IC2Selection = TIM_ICSELECTION_DIRECTTI;
    encoder.IC2Prescaler = TIM_ICPSC_DIV1;
    encoder.IC2Filter = 0;
    HAL_TIM_Encoder_Init(&htim3, &encoder);
}

static void MX_USART1_UART_Init(void)
{
    __HAL_RCC_USART1_CLK_ENABLE();
    __HAL_AFIO_REMAP_USART1_ENABLE();

    huart1.Instance = USART1;
    huart1.Init.BaudRate = 115200;
    huart1.Init.WordLength = UART_WORDLENGTH_8B;
    huart1.Init.StopBits = UART_STOPBITS_1;
    huart1.Init.Parity = UART_PARITY_NONE;
    huart1.Init.Mode = UART_MODE_TX_RX;
    huart1.Init.HwFlowCtl = UART_HWCONTROL_NONE;
    huart1.Init.OverSampling = UART_OVERSAMPLING_16;
    HAL_UART_Init(&huart1);
}

static void MX_GPIO_Init(void)
{
    GPIO_InitTypeDef gpio = {0};
    /* Enable GPIOA/GPIOB and AFIO peripheral clocks in RCC_APB2ENR. */
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();
    __HAL_RCC_AFIO_CLK_ENABLE();

    /* JTAG deaktivieren, damit PB4 (JTAG-NJTRST) als TIM3_CH1 nutzbar wird.
     * WICHTIG: NOJTAG (JTAG-DP aus, SW-DP an) - NICHT SWJ_DISABLE verwenden,
     * sonst waere auch SWD (PA13/PA14) weg und Flashen/Debug unmoeglich.
     */
    __HAL_AFIO_REMAP_SWJ_NOJTAG();

    /* PA0/PA1: alternate-function push-pull, used as TIM2_CH1/CH2 PWM.
     * On STM32F103 the pin mode is encoded in GPIOA_CRL.
     */
    gpio.Pin = GPIO_PIN_0 | GPIO_PIN_1;
    gpio.Mode = GPIO_MODE_AF_PP;
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(GPIOA, &gpio);

    /* PB4/PB5: pulled-up inputs, used as TIM3_CH1/CH2 encoder inputs
     * (TIM3 partial remap). GPIOB_CRL selects input-pull mode and
     * GPIOB_ODR selects pull-up.
     */
    gpio.Pin = GPIO_PIN_4 | GPIO_PIN_5;
    gpio.Mode = GPIO_MODE_INPUT;
    gpio.Pull = GPIO_PULLUP;
    HAL_GPIO_Init(GPIOB, &gpio);

    /* USART1 remapped: PB6=TX, PB7=RX, 115200 8N1. */
    gpio.Pin = GPIO_PIN_6;
    gpio.Mode = GPIO_MODE_AF_PP;
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(GPIOB, &gpio);
    gpio.Pin = GPIO_PIN_7;
    gpio.Mode = GPIO_MODE_INPUT;
    gpio.Pull = GPIO_PULLUP;
    HAL_GPIO_Init(GPIOB, &gpio);

    /* PB0: low-speed push-pull output for the common R_EN/L_EN enable line.
     * ODR is set high in main() before starting with zero PWM; verify that
     * HIGH is the enabled level for the particular motor driver.
     */
    gpio.Pin = GPIO_PIN_0;
    gpio.Mode = GPIO_MODE_OUTPUT_PP;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(GPIOB, &gpio);

    /* Blue Pill user LED: PC13, active-low, software PWM at 1 s period. */
    gpio.Pin = GPIO_PIN_13;
    gpio.Mode = GPIO_MODE_OUTPUT_PP;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(GPIOC, &gpio);
    HAL_GPIO_WritePin(GPIOC, GPIO_PIN_13, GPIO_PIN_SET); /* LED off */
}

/* FreeRTOS besitzt den SysTick-Handler. Damit HAL_GetTick()/HAL_Delay()
 * weiter funktionieren, muss die HAL-Zeitbasis hier mitgezaehlt werden.
 * Der Tick-Hook wird bei jedem SysTick (1 kHz) aus dem ISR aufgerufen. */
void vApplicationTickHook(void) { HAL_IncTick(); }

void vApplicationMallocFailedHook(void) { taskDISABLE_INTERRUPTS(); for (;;) {} }
void vApplicationStackOverflowHook(TaskHandle_t task, char *name)
{ (void)task; (void)name; taskDISABLE_INTERRUPTS(); for (;;) {} }

void Error_Handler(void) { __disable_irq(); for (;;) {} }
