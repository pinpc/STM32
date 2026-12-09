# STM32BP_MotorDC12V333

HAL + FreeRTOS starter project for an STM32F103C8T6 Blue Pill, an IBT-2/BTS7960 H-bridge and a JGB37-520 encoder motor.

## Initial pin plan

| Function | STM32 pin |
|---|---|
| IBT-2 RPWM | PA0 / TIM2_CH1 |
| IBT-2 LPWM | PA1 / TIM2_CH2 |
| IBT-2 R_EN + L_EN | PB0 (gemeinsamer Enable; PB1 nicht verwendet) |
| IBT-2 VCC | +5 V vom L7805CV (nicht 12 V) |
| Encoder C1 (A) | PB4 / TIM3_CH1 (Partial Remap) |
| Encoder C2 (B) | PB5 / TIM3_CH2 (Partial Remap) |
| Encoder VCC | +5 V (bevorzugt; FT-Pins vertragen 5 V) |
| USART1 TX | PB6 (115200 8N1) |
| USART1 RX | PB7 (115200 8N1) |

The motor is deliberately stopped at startup (`Motor_SetSignedPwm(0)`). After flashing, send a
signed RPM setpoint over USART1 (e.g. `150` + Enter) to let the PID controller drive the motor.
The firmware prints the measured speed about once per second, e.g. `RPM 300 CNT 1234 MAX 3000`.

Detailed wiring, safety notes and behaviour are described in `WIRING.md` and `warning.md`.

## Conventions for contributors and AI assistants

`AGENTS.md` is the **single source of truth** for coding style, architecture, FreeRTOS
rules and motor-safety requirements. Every AI tool in this repo (Cline, Continue, ...)
only points to that file, so all of them suggest the same style. Read it before changing
code, and change conventions there — never in the tool-specific pointer files.


## Build

```powershell
.\build.ps1
```

Open this folder in VS Code and start `STM32BP Motor – ST-Link Debug` with F5.
