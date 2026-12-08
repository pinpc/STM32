# Verdrahtung: Blue Pill, IBT-2 und Encoder-Motor

Diese Anleitung entspricht der Pinbelegung in `Core/Src/main.c` und dem
IBT-2/BTS7960-H-Brueckentreiber aus dem Projekt-README. Vor dem Anschliessen
der Motorversorgung zuerst alle Verbindungen bei ausgeschalteter Versorgung
herstellen.

## Signale zwischen Blue Pill und IBT-2

| Blue Pill STM32F103C8T6 | IBT-2 | Funktion im Programm |
|---|---|---|
| PA0 | Lrpm PWM | TIM2_CH1, PWM fuer Drehrichtung 1 |
| PA1 | RPWM | TIM2_CH2, PWM fuer Drehrichtung 2 |
| PB0 | R_EN und L_EN | Gemeinsamer Enable-Ausgang; wird beim Start auf HIGH gesetzt |
| PB1 | — | Nicht angeschlossen und nicht von der Firmware verwendet |
| GND | GND | Gemeinsame Signalmasse |
| — | R_IS, L_IS | Strommess-Ausgaenge; derzeit nicht verwendet, isoliert lassen |

## UART-Drehzahlvorgabe

Die Firmware nimmt ueber USART1 mit **115200 Baud, 8N1** eine vorzeichenbehaftete
RPM-Vorgabe entgegen. USB-UART anschliessen: **PB6 = TX des Blue Pill**, **PB7 =
RX des Blue Pill**, GND gemeinsam. Der USB-UART-Adapter muss mit 3.3-V-Pegeln
arbeiten.

Eine RPM-Zahl mit Zeilenende senden:

| Kommando | Funktion |
|---|---|
| `150` | 150 RPM in eine Richtung |
| `-150` | 150 RPM in die Gegenrichtung |
| `0` | Stopp |

Der PID-Regler verwendet den Encoder-Istwert fuer die Nachregelung. Die
Startparameter in `Core/Src/main.c` muessen je nach Motor, Getriebe und Last
eingestellt werden. Vor dem ersten Test den Sollwert klein waehlen und einen
Not-Aus bzw. die Enable-Leitung erreichbar halten.

PA0/PA1 liefern ein PWM-Signal mit etwa 1 kHz. Die Firmware haelt beide
PWM-Ausgaenge beim Start auf 0 (Motor steht) und setzt beim Start PB0 auf HIGH
(gemeinsamer R_EN/L_EN). PB1 ist nicht angeschlossen und wird nicht verwendet.
Sobald per UART ein Sollwert ungleich 0 gesendet wird, greift der PID-Regler und
der Motor laeuft an. Die EN-Leitungen muessen vor dem Einschalten des Motors
passend zum IBT-2-Modul angeschlossen sein.

## Motor und Versorgung

| Anschluss | Verbindung |
|---|---|
| IBT-2 B+ / VM / +12 V | Plus der passenden Motorversorgung (Motor-Nennspannung beachten) |
| IBT-2 B- / GND | Minus der Motorversorgung |
| IBT-2 M+ und M- | Die beiden Motorleitungen |
| IBT-2 VCC | 5-V-Logikversorgung gemaess Beschriftung/Datenblatt des Moduls |
| IBT-2 GND | Gemeinsame Masse mit Blue Pill und Motorversorgung |

Die Motorversorgung nicht an den 3.3-V-Pin des Blue Pill anschliessen. Die
Motorversorgung muss den Anlauf- und Blockierstrom des Motors liefern koennen.
Die Masse des Blue Pill, die IBT-2-Logikmasse und B- der Motorversorgung
muessen verbunden sein. Den Blue Pill separat per USB oder geregelter 5-V-
Versorgung betreiben. Nicht gleichzeitig mehrere Versorgungen auf einen Pin
schalten.

## Encoder zum Blue Pill

| Encoder-Signal | Blue Pill STM32F103C8T6 | Funktion |
|---|---|---|
| Kanal A / C1 | PB4 | TIM3_CH1 (Partial Remap) |
| Kanal B / C2 | PB5 | TIM3_CH2 (Partial Remap) |
| Encoder-GND | GND | Gemeinsame Masse |
| Encoder-VCC | +5 V (bevorzugt) | Encoder-Versorgung |

PB4 und PB5 sind im Programm als Eingänge mit internem Pull-up konfiguriert und
werden von TIM3 (Partial Remap, CH1 -> PB4, CH2 -> PB5) im Quadratur-Encoder-Modus gelesen. **Empfohlen ist eine
5-V-Versorgung des Encoders:** Bei nur 3,3 V liefert der Hall-Encoder haeufig
unsaubere Flanken, sodass bei hoher Drehzahl Impulse verloren gehen und die
RPM-Anzeige auf 0 faellt. PB4 und PB5 sind beim STM32F103 FT-Pins
(5-V-tolerant), die 5-V-Signale duerfen also direkt anliegen; im Zweifel einen
Pegelwandler oder Spannungsteiler verwenden. Zusaetzlich **externe
Pull-up-Widerstaende (z. B. 4,7 kΩ) von A und B auf die Encoder-Versorgung**
anbringen, da die internen Pull-ups (~40 kΩ) zu schwach fuer schnelle Flanken
sind. Die Kabelfarben und die Encoder-Versorgung unterscheiden sich je nach
JGB37-520-Variante; Pinbelegung am konkreten Motor/Datenblatt pruefen.

Die Firmware berechnet den vorzeichenbehafteten RPM-Wert alle etwa 10 ms.
Im Debugger kann `g_motor_rpm` beobachtet werden; zusaetzlich sendet die
Firmware etwa jede Sekunde eine Textzeile ueber USART1, z. B.
`RPM 300 CNT 1234 MAX 3000` (RPM = Ist-Wert, CNT = roher TIM3-Zaehlerstand,
MAX = maximaler Sollwert). Der CNT-Wert eignet sich gut, um zu pruefen, ob der
Encoder beim Drehen ueberhaupt Impulse liefert. Eine kleine Totzone
(`RPM_DEADBAND`) blendet Encoder-Rauschen im Stillstand aus. In `Core/Src/main.c`
ist `ENCODER_COUNTS_PER_OUTPUT_REV` derzeit auf 1320 gesetzt (Annahme: 11
Encoder-Impulse pro Motorumdrehung, 30:1 Getriebe und x4-Quadraturzaehlung).
Diesen Wert anhand des Motordatenblatts oder einer Kalibrierung fuer die
tatsaechliche Variante anpassen; andernfalls ist der angezeigte RPM-Wert nicht
genau.

## Blue-Pill-LED

Die User-LED auf PC13 wird als softwarebasierte PWM mit einer Periodendauer von
1 s verwendet. `g_led_duty_percent` in `Core/Src/main.c` bestimmt den Anteil
der Periode, in dem die LED leuchtet: 0 = aus, 50 = halbe Periode an, 100 =
dauerhaft an. Die typische Blue-Pill-LED ist active-low; bei einer abweichenden
Board-Variante kann die Logik invertiert sein.

## ST-Link V2 zum Flashen und Debuggen

| ST-Link V2 | Blue Pill |
|---|---|
| SWDIO | PA13 / SWDIO |
| SWCLK | PA14 / SWCLK |
| GND | GND |
| 3.3 V / VTref | 3.3-V-Referenz des Targets; nur als Versorgung nutzen, wenn der ST-Link-Ausgang dafuer vorgesehen ist |

Fuer den normalen Flash-Vorgang genuegen SWDIO, SWCLK und GND; der Blue Pill
kann separat versorgt werden. Niemals 5 V an den 3.3-V-Pin des Boards legen.

## Erstinbetriebnahme

1. Motorversorgung ausgeschaltet lassen und alle Masseverbindungen herstellen.
2. Pinbelegung des konkreten IBT-2 und Encoders anhand der Beschriftung bzw. Datenblaetter pruefen.
3. Firmware flashen und pruefen, dass der Motor im Stillstand bleibt.
4. Motorversorgung einschalten und den Antrieb zuerst ohne mechanische Last testen.

Beim Start setzt die `MotorTask` den PWM-Sollwert auf 0, der Motor steht. Sobald
per UART ein Sollwert ungleich 0 gesendet wird, berechnet der PID-Regler den
PWM-Wert und uebergibt ihn an `Motor_SetSignedPwm()`, sodass der Motor anlaeuft
und die Drehzahl nachregelt.
