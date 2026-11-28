# Blue Pill UART-Test

## Anschluss

| Blue Pill | USB-TTL-Adapter |
|---|---|
| PB6 / USART1_TX (remapped) | RX |
| PB7 / USART1_RX (remapped) | TX |
| GND | GND |

Der Adapter muss mit **3,3-V-TTL-Pegel** arbeiten. 5-V-TTL kann den STM32 beschaedigen.

## Flashen mit ST-LINK V2

ST-LINK V2 wird ueber SWD angeschlossen:

| ST-LINK V2 | Blue Pill |
|---|---|
| SWDIO | PA13 / SWDIO |
| SWCLK | PA14 / SWCLK |
| GND | GND |
| 3.3V | 3.3V (nur bei Versorgung ueber ST-LINK) |
| NRST | NRST (optional, empfohlen) |

In PlatformIO ist `upload_protocol = stlink` eingestellt. Nach Anschluss des
ST-LINK V2 flashen mit:

```text
pio run -t upload
```

Oder in VS Code: PlatformIO-Seitenleiste -> Project Tasks -> bluepill_f103c8 -> Upload.

## Test

Seriellen Monitor mit **115200 Baud, 8 Datenbits, keine Paritaet, 1 Stopbit** oeffnen.
Die Firmware sendet nach dem Start `UART READY - send PING` und danach jede Sekunde
`CYCLIC TEST`.

Fuer den `PING`/`PONG`-Test `ENABLE_UART_RESPONSE` in `src/main.c` auf `1U` setzen
und neu flashen. Dann `PING` mit Zeilenende senden; das Board antwortet mit `PONG`
und blinkt die Onboard-LED auf PC13.

Ein UART kann keine eingesteckte PC-Verbindung elektrisch erkennen. Der `PING`/`PONG`-
Handshake dient deshalb als Verbindungsnachweis.

## UART-Konfiguration

Die funktionierende Konfiguration ist in `platformio.ini` und `src/main.c` aufeinander
abgestimmt:

| Einstellung | Wert |
|---|---|
| UART | USART1 |
| TX / RX | PB6 / PB7 (USART1 remapped) |
| Baudrate | 115200 |
| Datenformat | 8 Datenbits, keine Paritaet, 1 Stopbit (8N1) |
| Hardware-Flow-Control | Keine |
| PlatformIO Monitor | 115200 Baud |
| Upload | ST-LINK (`upload_protocol = stlink`) |

In `platformio.ini` ist dafuer insbesondere folgende Einstellung wichtig:

```ini
monitor_speed = 115200
```

Die Baudrate im Serial Monitor muss mit `BAUDRATE` in `src/main.c` uebereinstimmen.
`monitor_echo = yes` zeigt eingegebene Zeichen lokal im Monitor an; es bestaetigt nicht,
dass der STM32 die Zeichen ueber RX empfangen hat.

### Verdrahtung fuer TX und RX

Die Leitungen werden gekreuzt angeschlossen:

- USB-TTL-Adapter TX -> Blue Pill PB7 / USART1_RX
- USB-TTL-Adapter RX -> Blue Pill PB6 / USART1_TX
- USB-TTL-Adapter GND -> Blue Pill GND

Der Adapter muss 3,3-V-TTL-Pegel verwenden. Ausserdem muessen der richtige COM-Port,
115200 Baud und ein Zeilenende (`CR`, `LF` oder `CRLF`) im Serial Monitor ausgewaehlt
sein. Zum Testen `PING` senden; bei korrektem RX erscheinen `PONG` und ein LED-Blinken.

## Verwendung in einem anderen Projektordner

Wenn dieselbe UART-Konfiguration in einem anderen PlatformIO-Projekt verwendet werden
soll, muessen diese Punkte uebernommen werden:

1. In `platformio.ini`: `monitor_speed = 115200` setzen.
2. Im Firmware-Code USART1 mit 115200 Baud und Format 8N1 initialisieren.
3. USART1 auf PB6/PB7 remappen: PB6 als TX und PB7 als RX konfigurieren.
4. TX und RX am USB-TTL-Adapter gekreuzt anschliessen.
5. Den korrekten COM-Port und ein Zeilenende im Serial Monitor einstellen.

Die UART-Konfiguration ist unabhaengig vom Ordnernamen. Entscheidend sind die
PlatformIO-Umgebung, die Firmware-Initialisierung und die physische Verdrahtung.
