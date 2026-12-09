---
name: STM32BP Motor - Projektkonventionen
description: Verbindlicher Coding-Style, Architektur und Motor-Sicherheitsregeln; verweist auf AGENTS.md
alwaysApply: true
---

Die verbindlichen Konventionen stehen in **`AGENTS.md`** im Projekt-Root.

Lies `AGENTS.md` vollstaendig, bevor du Code aenderst, und halte dich daran.
Neue Regeln werden ausschliesslich dort eingetragen — nicht hier. Diese Datei ist
absichtlich inhaltsarm, damit Continue, Cline und andere Werkzeuge nicht
auseinanderlaufen.

Merksatz fuer den Alltag (Details und Begruendungen: `AGENTS.md`):

- **Build-Gate:** `.\build.ps1` muss fehlerfrei laufen, Ausgabe in `build-arm\`.
- **Stil:** HAL + FreeRTOS, Logik in `Core/Src/main.c`, Bezeichner englisch,
  Kommentare deutsch in ASCII, kein `printf`, keine Floats.
- **Sicherheit:** PWM = 0 vor Treiber-Enable, Sollwerte clampen, Timeout-Stopp.
- **Verboten:** `SWJ_DISABLE`, HSE/Quarz, `HAL_Delay()` im Task, Aenderungen unter
  `Drivers/` und `Middlewares/`.

Bei Widerspruch zwischen dieser Kurzfassung und `AGENTS.md` gilt `AGENTS.md`.
