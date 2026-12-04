# Warnhinweise und Anschlussplan

## Anschlussplan

**Aktuelle Pinbelegung (entspricht dem Firmwarestand):**
IBT-2: PA0 = RPWM (TIM2_CH1), PA1 = LPWM (TIM2_CH2), PB0 = R_EN/L_EN (gemeinsam).
Motor-Encoder: PA8 = Kanal A (TIM1_CH1) und PA9 = Kanal B (TIM1_CH2), gelesen mit TIM1.
USART1: PB6 = TX, PB7 = RX, 115200 8N1 (Remap). On-board LED: PC13 (active LOW).

```text
       12-V-Netzteil
       +12 V ───────────────┬────────────── IBT-2 B+
                            │
                            └── L7805CV IN (Pin 1)
                                L7805CV OUT (Pin 3) ── +5 V ── IBT-2 VCC
                                L7805CV GND (Pin 2) ── GND ─── IBT-2 GND
       0 V / Minus ─────────┴───────────────────────── IBT-2 B-
                            └────────────────────────── Blue Pill GND

       L7805CV: 330 nF von IN nach GND, 100 nF von OUT nach GND,
                 nahe am Regler platzieren.

       IBT-2                         Blue Pill (STM32F103C8T6)
       RPWM  ─────────────────────── PA0 / TIM2_CH1
       LPWM  ─────────────────────── PA1 / TIM2_CH2
       R_EN  ────┬────────────────── PB0
       L_EN  ────┘   (R_EN und L_EN gemeinsam auf PB0)
       PB1: nicht angeschlossen / nicht verwendet
       GND   ─────────────────────── GND (gemeinsame Masse)
       R_IS, L_IS: unbeschaltet lassen

       IBT-2                         JGB37-520 Encoder-Motor
       M+    ─────────────────────── Motor Rot
       M-    ─────────────────────── Motor Weiß

       Motor Encoder                 Blue Pill
       Blau  (VCC, +5V) ──────────── +5 V (von L7805CV OUT)
       Schwarz (GND) ─────────────── GND
       Gelb  (Signal A) ──────────── PA8 / TIM1_CH1 (FT, 5V-tolerant)
       Grün  (Signal B) ──────────── PA9 / TIM1_CH2 (FT, 5V-tolerant)
       Hinweis: externe Pull-ups 4,7k von A und B auf +5 V empfohlen

       USB-TTL-Adapter               Blue Pill
       RX    ─────────────────────── PB6 (USART1_TX)
       TX    ─────────────────────── PB7 (USART1_RX)
       GND   ─────────────────────── GND
```

## Wichtige Hinweise

- **B+ und B-** sind die 12-V-Motoreingänge des IBT-2. **M+ und M-** gehen zum Motor.
- **IBT-2 VCC muss angeschlossen werden:** VCC benötigt die geregelten +5 V für die Logik des Treibers. Ohne VCC funktionieren RPWM, LPWM, R_EN und L_EN nicht zuverlässig. **Niemals 12 V an VCC anschließen.**
- **R_EN und L_EN sind gemeinsam auf PB0 geführt.** Ein einzelnes HIGH auf PB0 schaltet beide Enable-Eingänge des IBT-2 gleichzeitig frei. **PB1 bleibt frei** (nicht anschließen).
- **Encoder-Versorgung bevorzugt 5 V** (Blau = VCC, Schwarz = GND). Der JGB37-520-Hall-Encoder liefert bei nur 3,3 V oft unsaubere Flanken, sodass bei hoher Drehzahl Impulse verloren gehen und die RPM-Anzeige auf 0 faellt. PA8 und PA9 sind bei diesem Chip FT-Pins (5-V-tolerant), die 5-V-Signale duerfen also direkt anliegen; im Zweifel einen Pegelwandler oder Spannungsteiler verwenden. Zusaetzlich **externe Pull-up-Widerstaende (z. B. 4,7 kΩ) von A und B auf die Encoder-Versorgung** legen, da die internen Pull-ups (~40 kΩ) fuer saubere Flanken bei hoher Drehzahl zu schwach sind. Encoder-GND muss mit Blue-Pill-GND verbunden sein.
- **PA9 und USB:** Auf dem Blue Pill liegt PA9 (Kanal B) ueber einen Spannungsteiler an USB-VBUS. Bei gestecktem USB kann das den Encoder-Eingang B verfaelschen. Fuer den Encoder-Betrieb das Board daher moeglichst ueber den 5-V-/3,3-V-Pin versorgen (USB nur zum Flashen) oder PA9 pruefen.
- L7805CV ist ein Abwärtsregler: Er erzeugt 5 V aus einer höheren Eingangsspannung, nicht 12 V aus 5 V. Pinbelegung in TO-220, Beschriftung nach vorn: 1=IN, 2=GND, 3=OUT. Kühlung kann bei nennenswertem Strom erforderlich sein.
- Verbinde die Masse des 12-V-Netzteils, des IBT-2, des Reglers, des USB-TTL-Adapters und des Blue Pill miteinander. Prüfe die tatsächliche Pinbeschriftung des verwendeten IBT-2-Moduls vor dem Einschalten.
- Der Motor zieht laut gezeigter 12-V/333-RPM-Tabelle etwa 1 A unter Nennlast und bis zu 2,3 A bei blockierter Welle. Blockieren vermeiden und Netzteil/Leitungen entsprechend auslegen.
- Beim Start wird PWM auf 0 gesetzt (Motor steht) und **PB0** auf HIGH (gemeinsamer Treiber-Enable fuer R_EN und L_EN). Sobald per UART ein Sollwert ungleich 0 gesendet wird, greift der PID-Regler und der Motor laeuft an. Motorversorgung erst nach Prüfung der Verdrahtung einschalten und Not-Aus erreichbar halten.

## Firmware-Funktionen

Diese Funktionen sind im Firmwarestand (`Core/Src/main.c`) implementiert:

- **Takt (RCC):** Reines **HSI** (interner RC), HSI/2 x9 = **36 MHz**. Bewusst **kein HSE/Quarz**, da billige Blue Pills haeufig keinen zuverlaessig schwingenden Quarz haben und der Start sonst haengen kann. APB1 = 18 MHz, APB2 = 36 MHz.
- **PWM-Ausgabe (TIM2):** PA0 (RPWM) und PA1 (LPWM), etwa 1 kHz. Der Prescaler wird zur Laufzeit aus der PCLK1-Frequenz so berechnet, dass der Zaehltakt 1 MHz und mit ARR=999 die PWM-Frequenz 1 kHz betraegt (unabhaengig von 36 MHz/72 MHz). Vorzeichenbehafteter Sollwert: positiver Wert treibt Kanal 1 (RPWM), negativer Wert Kanal 2 (LPWM); der jeweils andere Kanal wird auf 0 gesetzt.
- **Encoder (TIM1):** PA8/PA9 als Quadratur-Encoder-Eingaenge im Encoder-Modus (TI12, x4-Zaehlung), ohne Digitalfilter (schnelle Flanken werden nicht verschluckt). Die Drehzahl wird aus der Zaehlerdifferenz pro Zeit berechnet (`g_motor_rpm`). Eine kleine **Totzone** (`RPM_DEADBAND` = 15) blendet Encoder-Rauschen im Stillstand aus. `ENCODER_COUNTS_PER_OUTPUT_REV` (Standard 1320 = 11 x 30 x 4) ist eine Annahme und muss fuer exakte Anzeige kalibriert werden.
- **PID-Drehzahlregelung:** Einfacher Integer-PID-Regler (`Motor_RunPid`), Ausgabe begrenzt auf ±1000.
- **Drehzahl-Sollwert per UART:** Ueber USART1 (PB6/PB7, 115200 8N1) eine vorzeichenbehaftete Zahl (z. B. `1500` oder `-1500`) gefolgt von LF/CR senden. Der Wert wird auf ±`MAX_TARGET_RPM` (3000) begrenzt und in `g_target_rpm` uebernommen.
- **RPM-Ausgabe per UART:** Etwa jede Sekunde sendet die Firmware eine Textzeile, z. B. `RPM 300 CNT 1234 MAX 3000`. `RPM` ist der Ist-Wert, `CNT` der rohe TIM1-Zaehlerstand (gute Diagnose fuer den Encoder), `MAX` der maximale Sollwert.
- **Software-PWM der LED (PC13):** On-board-LED (active LOW) mit 1-s-Periode und 50 % Duty (`g_led_duty_percent`).
- **FreeRTOS:** Regelung und UART-Verarbeitung laufen in der `MotorTask` mit 10 ms Periode (`CONTROL_PERIOD_MS`). SVC-/PendSV-/SysTick-Handler sind in `FreeRTOSConfig.h` auf die Vektor-Tabellen-Symbole gelegt; ueber `vApplicationTickHook` wird `HAL_IncTick()` mitgezaehlt, damit `HAL_GetTick()`/`HAL_Delay()` weiter funktionieren.
