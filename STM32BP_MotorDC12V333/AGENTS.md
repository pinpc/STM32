# AGENTS.md — verbindliche Projektkonventionen

> **Single Source of Truth.** Diese Datei gilt für **jede** KI und jeden Menschen, der
> in diesem Repo Code ändert (Cline, Continue, Copilot, Cursor, Claude Code, ...).
>
> Es gibt genau **eine** Konventionsdatei: diese. Tool-spezifische Dateien
> (`.clinerules`, `.continue/rules/*`) enthalten **nur** einen Verweis hierher und
> **keine eigenen Regeln**. Stil- oder Architekturentscheidungen werden
> **ausschließlich hier** geändert — nie in den Verweis-Dateien. So kann kein
> Werkzeug einen anderen Stil vorschlagen als ein anderes.

Projekt: **STM32F103C8T6 "Blue Pill" + IBT-2 (BTS7960) + JGB37-520 Encoder-Motor, 12 V.**

---

## 1. Verifizierte Projektfakten

Nicht raten — hier steht der Stand, der im Code tatsächlich implementiert ist.
Wer davon abweicht, ändert diese Tabelle im selben Commit.

| Thema | Implementierter Stand |
|---|---|
| MCU / Core | STM32F103C8T6, Cortex-M3, `STM32F103xB`, Linker-Skript `STM32F103C8Tx_FLASH.ld` |
| Takt | **reines HSI**: HSI/2 x9 = **36 MHz**, APB1 = 18 MHz, APB2 = 36 MHz, `FLASH_LATENCY_1`. Bewusst kein HSE/Quarz. |
| Treiber-Stack | **HAL** (kein LL, kein SPL, kein CubeMX-Code-Generator; es gibt **keine `.ioc`**) |
| PWM | TIM2, PA0 = CH1 (RPWM), PA1 = CH2 (LPWM), ARR = 999, Zaehltakt 1 MHz -> **1 kHz**; Prescaler zur Laufzeit aus PCLK1 berechnet |
| Encoder | TIM3 im Encoder-Modus TI12 (x4), **Partial Remap** PB4/PB5, PSC = 0, ARR = 0xFFFF, Filter = 0 |
| Enable | PB0 = gemeinsames R_EN/L_EN (HIGH = freigegeben), PB1 frei |
| UART | USART1 **Remap** PB6 = TX / PB7 = RX, 115200 8N1, RX per Interrupt + 64-Byte-Ringpuffer, NVIC-Prio **6** |
| LED | PC13, **active LOW**, Software-PWM mit 1 s Periode, 50 % Duty |
| RTOS | FreeRTOS, `heap_4`, Heap 12 KiB, Tick 1000 Hz, `configMAX_PRIORITIES` 5, `configPRIO_BITS` 4, Syscall-Prio 5 |
| Tasks | genau **einer**: `MotorTask`, Stack 512 Woerter, Prioritaet 2, Periode 10 ms (`CONTROL_PERIOD_MS`) |
| Regelung | Integer-PID, KP 2, KI 1/100, KD 0, Integral-Limit 50000, Ausgabe +/-1000 |
| Encoder-Konstante | `ENCODER_COUNTS_PER_OUTPUT_REV` 1320 (= 11 x 30 x 4), **kalibrierbeduerftig** |
| Grenzen | `MAX_TARGET_RPM` 330, `RPM_DEADBAND` 15, `ONE_TURN_TIMEOUT_MS` 3000, `ONE_TURN_LEAD` 25 |
| UART-Protokoll | `?` -> Count ausgeben, `a<rpm>` -> genau eine Umdrehung, `<vorzeichen-rpm>` -> Dauerbetrieb |
| Toolchain | `C:\ST\STM32CubeCLT_1.23.0\GNU-tools-for-STM32\bin\arm-none-eabi-gcc`, CMake + Ninja, Ausgabe `build-arm\` |
| Skripte | `.\build.ps1`, `.\flash.ps1` (ST-Link/SWD), `.\uart.ps1` |
| Doku-Sprache | `README.md` englisch, `WIRING.md` + `warning.md` deutsch |

---

## 2. Architektur

- **Ein Uebersetzungspaket.** Die komplette Anwendungslogik liegt in `Core/Src/main.c`;
  `Core/Inc/FreeRTOSConfig.h` ist reine Konfiguration.
  **Keine neuen `.c`/`.h`-Dateien**, solange nicht ein echter Grund (Groesse, Wiederverwendung,
  Testbarkeit) im Commit genannt wird. "Schoener strukturiert" ist kein Grund.
- **Startreihenfolge in `main()` nicht umsortieren:**
  `HAL_Init` -> `SystemClock_Config` -> `MX_GPIO_Init` -> `MX_TIM2_PWM_Init` ->
  `MX_TIM3_Encoder_Init` -> `MX_USART1_UART_Init` -> UART-RX/NVIC -> PWM+Encoder starten ->
  **sichere Ausgangslage** (PWM 0, dann Enable) -> `xTaskCreate` -> `vTaskStartScheduler`.
- **Datenfluss (nicht aufbrechen):**
  ISR `HAL_UART_RxCpltCallback` -> Ringpuffer `rx_ring` -> `MotorTask` ->
  `UART_ProcessInput` -> `g_target_rpm` -> PID -> `Motor_SetSignedPwm` -> TIM2 CCR1/CCR2.
  Die ISR macht **nur** Pufferfuellung, nie Regelung oder Ausgabe.
- **Ein Task.** Zusaetzliche Tasks nur mit Begruendung **und** Eintrag in Tabelle 1
  (inkl. Stack- und Heap-Budget).
- **HAL-Only.** Direkte Registerzugriffe und `LL_*` sind unzulaessig; HAL-Makros
  (`__HAL_TIM_SET_COMPARE`, `__HAL_TIM_GET_COUNTER`) sind erlaubt und im Bestand ueblich.
- `HAL_UART_Transmit` in der Task ist akzeptiert (kleine Textzeilen, 100 ms Timeout);
  nicht durch DMA/IT umbauen ohne Auftrag.

---

## 3. Namenskonventionen

| Element | Muster | Beispiele aus dem Bestand |
|---|---|---|
| Peripherie-Init | `MX_<Periode>_<Zweck>_Init(void)`, `static` | `MX_TIM2_PWM_Init`, `MX_USART1_UART_Init` |
| Modul-API | `<Modul>_<Verb><Objekt>` | `Motor_SetSignedPwm`, `Motor_RunPid`, `Motor_GetRpm`, `UART_ReportRpm`, `Led_UpdatePwm` |
| Datei-interne Helfer/Variablen | `static`, `snake_case` | `one_turn_start_count`, `dbg_prev_count`, `rx_head` |
| Prozessweit sichtbare Globals | `g_` + `snake_case`, `volatile` wenn aus ISR geschrieben | `g_motor_rpm`, `g_target_rpm`, `g_led_duty_percent` |
| Typen / Enum | `<modul>_state_t`, Werte `MODUL_ZWECK` | `one_turn_state_t`, `ONE_TURN_TRACK` |
| Konstanten / Magic Numbers | `#define UPPER_SNAKE` am Dateikopf, **Einheit im Namen** | `CONTROL_PERIOD_MS`, `MAX_TARGET_RPM`, `RX_RING_SIZE` |
| Interrupt-Handler | exakt die Vektornamen aus `startup_stm32f103xb.s` | `USART1_IRQHandler` |

Keine ungarische Notation, keine `Sys_`/`My_`/`APP_`-Praefixe, keine Abkuerzungen
erfinden, wenn ein bestehender Begriff existiert.

---

## 4. C-Stil

- Sprachstand **C99**. Build-Flags (`CMakeLists.txt`) werden nicht ohne Auftrag geaendert:
  `-mcpu=cortex-m3 -mthumb -mfloat-abi=soft -ffunction-sections -fdata-sections -g3 -Og`.
- Ausschliesslich Typen aus `<stdint.h>` in Signaturen (`int32_t`, `uint16_t`, `int16_t`,
  `size_t`). Kein nacktes `int`/`long` in neuen Signaturen.
- Literal-Suffixe konsequent: `U` bei unsigned (`0U`, `999U`), `LL` bei 64-Bit
  (`60000LL`), wie in `Motor_GetRpm`.
- Structs immer mit `= {0}` initialisieren (`RCC_OscInitTypeDef osc = {0};`).
- Deklarationen duerfen nahe am ersten Gebrauch stehen (C99, so im Bestand:
  `uint32_t now = HAL_GetTick();` mitten im Task-Block) — kein Zwang zu C89-Blockanfang.
- **Kein `printf`/`sprintf`/`malloc`/`free`, kein `float`/`double`** in der Firmware
  (newlib-Groesse, Determinismus, `-mfloat-abi=soft`). Zahlen werden mit
  `UART_SendNumber` formatiert, Speicher kommt aus `heap_4`.
- Alles Dateiinterne ist `static`; kein `extern`-Geflecht.
- Divisionsschutz: vor jeder Division durch eine Variable einen Nenner-Check wie in
  `Motor_GetRpm` (`elapsed_ms >= RPM_SAMPLE_MIN_MS`).
- Vorzeichen/16-Bit-Wrap immer explizit behandeln (Muster `delta_counts > 32767`),
  nie auf stillschweigendes Ueberlaufen verlassen.

---

## 5. Kommentare und Dokumentation

- **Bezeichner englisch, Kommentare deutsch.** (Genau so im gesamten Bestand.)
- **ASCII-only in Code-Kommentaren**: `ae`, `oe`, `ue`, `ss` statt Umlauten
  (`faellt`, `noetig`, `moeglich`). Umlaute nur in `.md`-Dateien.
- Kommentar begruendet **warum**, nicht **was**. Jede nicht-triviale Funktion bekommt
  einen Blockkommentar; jedes tuning-relevante `#define` bekommt eine Begruendung
  (Beispiel: `ONE_TURN_LEAD` mit Justier-Hinweis).
- **Bestehende Kommentare nicht "aufraeumen" oder umformulieren.** Sie dokumentieren
  reale Hardware-Fallstricke (SWJ_NOJTAG, HSI statt Quarz, Encoder-Filter 0).
  Umformulieren ohne Codeaenderung ist verboten.
- Hardware-/Verhaltensaenderung -> `WIRING.md` **und** `warning.md` im selben Change
  mitpflegen. Neue Funktionen in `warning.md` unter "Firmware-Funktionen" eintragen.

---

## 6. FreeRTOS-Regeln

- Tick 1000 Hz; `configMAX_PRIORITIES` 5; `configPRIO_BITS` 4;
  `configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY` 5.
- **Jede ISR, die FreeRTOS-APIs nutzt, braucht NVIC-Prioritaet >= 5** (numerisch
  groesser/gleich, also logisch gleich oder niedriger). Bestand: USART1 = 6.
  Neue ISR immer mit `HAL_NVIC_SetPriority(irq, 5..15, 0)` anlegen.
- In ISRs ausschliesslich `...FromISR`-APIs. `portYIELD_FROM_ISR()` nur, wenn die ISR
  tatsaechlich einen hoeher priorisierten Task weckt — aktuell nicht noetig
  (Ringpuffer + Polling in der Task).
- `HAL_IncTick()` steht **nur** in `vApplicationTickHook()`. Nie zusaetzlich in
  `SysTick_Handler` (sonst doppelte Zeitbasis).
- Warten in Tasks ausschliesslich mit `vTaskDelay(pdMS_TO_TICKS(...))`.
  **Niemals `HAL_Delay()` in einem Task** (busy-wait, blockiert den Kern ohne
  Scheduler-Blockierung).
- Die Makros `vPortSVCHandler` / `xPortPendSVHandler` / `xPortSysTickHandler` in
  `FreeRTOSConfig.h` bleiben stehen (sonst Endlosschleife in `Default_Handler`).
- Hooks behalten **Fail-Stop**: Interrupts aus + `for (;;) {}`. Nicht "benutzerfreundlich"
  umbauen (kein Reset, keine Log-Ausgabe im Hook).
- Heap-Budget: `configTOTAL_HEAP_SIZE` 12 KiB. Neuer Task/Queue/Semaphore ->
  Rechnung als Kommentar im Change, nicht stillschweigend erhoehen.

---

## 7. Motor- und Sicherheitsregeln (nicht verhandelbar)

1. **PWM zuerst auf 0, dann Treiber freigeben** (PB0). Reihenfolge in `main()` nie tauschen.
2. **Jeden Sollwert clampen**: RPM auf `+/-MAX_TARGET_RPM`, PWM auf `+/-1000`.
3. **Nie beide Richtungen gleichzeitig PWM**: der jeweils andere Kanal wird explizit auf 0
   gesetzt (`Motor_SetSignedPwm`).
4. **Jede Bewegung mit Sensor-Feedback braucht einen Timeout-Stopp** (Muster
   `ONE_TURN_TIMEOUT_MS`); Timeout setzt `g_target_rpm = 0` und den Zustand auf `IDLE`.
5. Stillstands-Rauschen ueber die **Totzone** (`RPM_DEADBAND`) behandeln — nicht ueber
   einen Digitalfilter, der echte Flanken verschluckt.
6. Encoder-Signalqualitaet ist Hardware: `IC1Filter`/`IC2Filter` bleiben 0; Aenderungen
   nur mit Messbegruendung (RPM faellt bei hoher Drehzahl auf 0).
7. Bei neuen Modi: Zustandsautomat als `enum` (Muster `one_turn_state_t`), keine
   Sammlung lose `uint8_t`-Flags.
8. Sicherheitsrelevante Aenderung im Ergebnis immer als **"auf Hardware zu pruefen"**
   markieren (Not-Aus erreichbar, Motorversorgung erst nach Verdrahtungspruefung).

---

## 8. Verbote (aus realen Fehlern dieses Projekts)

Diese Liste ist aus Fehlern entstanden, die bereits Zeit gekostet haben. Sie ist nicht
stilistisch, sondern funktional:

- `__HAL_AFIO_REMAP_SWJ_DISABLE()` — schaltet auch SWD ab, Board ist danach **nicht mehr
  flashbar**. Erlaubt ist ausschliesslich `__HAL_AFIO_REMAP_SWJ_NOJTAG()`.
- **HSE/Quarz aktivieren** — dieser Blue Pill haengt beim Start. HSI 36 MHz ist Absicht,
  kein Provisorium.
- FreeRTOS-Handler-Makros in `FreeRTOSConfig.h` entfernen oder umbenennen.
- `printf`/`sprintf` einfuehren (newlib-Formatierung, Puffer, Groesse).
- `HAL_Delay()` innerhalb eines Tasks.
- Dateien unter `Drivers/` oder `Middlewares/` aendern (Fremdcode, Updates unmoeglich).
  Aenderungen gehoeren nach `Core/`.
- Neue `.c`-Datei anlegen, ohne sie in `CMakeLists.txt` bei `add_executable` einzutragen —
  und den daraus folgenden Linker-Fehler durch Copy&Paste in `main.c` "loesen".
- Symbole umbenennen, Funktionen verschieben oder "modernisieren", weil es sauberer
  wirkt. Diffs klein halten; Umbauten nur auf ausdruecklichen Auftrag.
- HAL-API-Namen oder Registerbits aus dem Gedaechtnis verwenden. Immer gegen
  `Drivers/STM32F1xx_HAL_Driver/Inc/*.h` bzw. `Drivers/CMSIS/**` pruefen.
- Neue Abhaengigkeiten (Bibliotheken, Middleware, C++-Laufzeit) ohne explizite Freigabe.

---

## 9. Build, Flash, Verifikation — Definition of Done

```powershell
.\build.ps1     # CMake + Ninja, arm-none-eabi-gcc aus C:\ST\STM32CubeCLT_1.23.0
                # -> build-arm\STM32BP_MotorDC12V333.hex
```

- **Ein Change ist erst fertig, wenn `.\build.ps1` fehlerfrei durchlaeuft.**
  Codevorschlaege ohne Build-Nachweis gelten als "unbestaetigt" und sind als solche zu
  kennzeichnen. Keine erfundenen Build-Erfolge.
- Ausgabeordner ist **`build-arm\`** (nicht `build\`). `build*`, `*.elf`, `*.hex`, `*.map`
  sind per `.gitignore` ausgeschlossen — nichts davon committen.
- Flashen: `.\flash.ps1` (STM32CubeProgrammer, SWD, Verify + Reset).
  UART-Konsole: `.\uart.ps1` (115200 8N1).
- Neue Compiler-Warnungen sind Fehler. Build-Flags in `CMakeLists.txt` nur mit Auftrag
  aendern.
- **Hardware-Verifikation kann keine KI uebernehmen.** Scope-Messung, RPM-Anzeige
  (`RPM <ist> CNT <roh> MAX 330 ...`) und Blockierstrom sind vom Menschen zu pruefen;
  im Ergebnis explizit als offener Punkt nennen.

---

## 10. Arbeitsweise fuer KI-Assistenten

1. **Vor jeder Aenderung lesen:** `AGENTS.md` (diese Datei), `Core/Src/main.c`,
   `Core/Inc/FreeRTOSConfig.h`, `CMakeLists.txt`. Nicht raten, nicht aus dem Gedaechtnis
   arbeiten.
2. Aenderungen **minimal-invasiv im bestehenden Stil**. Keine Parallel-Implementierung
   "moderner", keine ungefragten Refactorings, keine Umformatierung.
3. **Konfliktregel:** Widerspricht eine Tool-Vorgabe oder ein Trainings-Reflex dieser
   Datei, gewinnt **diese Datei**. Den Widerspruch im Ergebnis benennen, statt
   stillschweigend abzuweichen.
4. Vor dem Vorschlag gegen die echten Header verifizieren (HAL-Signaturen, CMSIS-Bits,
   `FreeRTOSConfig.h`-Werte).
5. Nach der Aenderung `.\build.ps1` ausfuehren und das Ergebnis berichten — inklusive
   Fehlschlag. Nie "sollte bauen" behaupten.
6. Ergebnis kurz zusammenfassen: was geaendert, warum, was noch auf Hardware zu pruefen ist.

---

## 11. Diese Datei aendern

Neue Regel noetig? **Nur hier** eintragen, mit Begruendung, und die betroffene Sektion
(Tabelle 1 / Architektur / Stil) konsistent nachziehen. Die Verweis-Dateien
`.clinerules` und `.continue/rules/*` bleiben inhaltsarm — sie zeigen auf diese Datei,
damit alle Werkzeuge denselben Stil lesen.

