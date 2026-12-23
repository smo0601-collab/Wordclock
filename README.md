# WordClock 16x16 – Firmware mit Web-Oberfläche

Eigene Firmware für die **WordClock 16x16 (2024/2025)** mit NodeMCU-ESP32 und 16x16-LED-Matrix.
Gleiche Hardware, gleiche Verkabelung, gleiche deutsche Front wie das Original-Projekt von AWSW –
aber mit eigener, komplett im Browser bedienbarer Oberfläche.

> Die fertigen Dateien zum Flashen gibt es unter **[Releases](../../releases)**.

## Funktionen

- **Uhrzeit in Worten** (deutsche Front), z. B. „ES IST FÜNF VOR HALB ELF“, optional mit „+ 1–4 MINUTEN“
- **Digitalanzeige** dauerhaft oder **10 s zu jeder vollen Stunde** (abschaltbar, Dauer einstellbar)
- **Farben & Helligkeit** für Uhrzeit, Hintergrund und jedes Extra-Wort einzeln, Zufallsfarbe, weiche Übergänge
- **Nachtmodus** mit eigener Uhrzeit, Helligkeit und Farbe
- **Extra-Wörter** (ALARM, GEBURTSTAG, MÜLL RAUS BRINGEN, AUTO, FEIERTAG, GELBER SACK, URLAUB, WERKSTATT, FRISEUR, TERMIN …)
  - sofort ein/aus oder per **Zeitplan**: täglich, wöchentlich an Wochentagen, alle 2–8 Wochen, monatlich, jährlich, einmalig – auch über Mitternacht (z. B. Di 18:00–08:00)
  - **Urlaub** als Zeitraum, **Geburtstage** als Liste (mit Alter und Glückwunsch-Laufschrift)
  - **Feiertage automatisch** nach Bundesland (inkl. Ostern, Pfingsten, Fronleichnam, Buß- und Bettag; Bayern mit/ohne Mariä Himmelfahrt, Augsburg, Teilgebiete Sachsen/Thüringen)
- **Laufschrift** über das ganze Display (mit Umlauten, €, ♥) – sofort oder nach Zeitplan
- **Animationen** über 16x16: pochendes Herz, Feuerwerk, Schnee, Regenbogen, Konfetti, Matrix, Weihnachtsbaum, Kaminfeuer, Plasma, Sternenhimmel, Geburtstagstorte – sofort oder nach Zeitplan
- **Überall testen und stoppen**: ▶-Vorschau direkt auf der Uhr, Stopp-Leiste solange etwas läuft
- **WLAN**: Einrichtung über offenen Hotspot „WordClock-Setup“, WLAN jederzeit neu eingeben, automatische Wiederverbindung
- **Offline-Modus** ohne Heimnetz/Internet: eigenes WLAN „WordClock“, Uhrzeit vom Handy/PC übernehmen oder manuell stellen
- **Zugriffsschutz** (Benutzer `admin`, Passwort standardmäßig leer = kein Schutz)
- **Updates über WLAN**: per Web-Oberfläche (.bin hochladen) oder direkt aus der Arduino IDE (Netzwerk-Port)
- **Timer** mit großem Countdown, **Silvester-Countdown** mit Feuerwerk
- **MQTT mit Home-Assistant-Erkennung**: Licht, Extra-Wörter, Laufschrift, Animationen und Timer erscheinen von selbst
- **Sicherung** aller Einstellungen und Listen als Datei
- **Smart-Home-Befehle** per HTTP (Home Assistant, ioBroker, iOS-Kurzbefehle …)

## Hardware & Verkabelung

| Teil | Hinweis |
|---|---|
| NodeMCU ESP32 (USB-C) | wie im Original-Projekt |
| 16x16 WS2812B LED-Matrix | 256 LEDs |
| Netzteil 5 V / 3 A | über USB-C-Buchse |

| USB-C-Buchse | ESP32 | LED-Matrix |
|---|---|---|
| 5V | VIN | 5V |
| GND | GND | GND |
| – | **D32 (GPIO 32)** | DIN |

Gehäuse, Front und Aufbau: [WordClock 16x16 – 2024 von AWSW auf Printables](https://www.printables.com/model/768062-wordclock-16x16-2024).

## Installation

### Variante A: Fertige Datei flashen (ohne Arduino IDE)

1. Aus dem neuesten [Release](../../releases) `WordClock_Komplett_USB_0x0.bin` herunterladen.
2. ESP32 per USB anschließen und flashen:
   ```
   esptool write_flash 0x0 WordClock_Komplett_USB_0x0.bin
   ```
   Klappt der Verbindungsaufbau nicht („Wrong boot mode“): beim `Connecting…` die **BOOT**-Taste gedrückt halten.

### Variante B: Arduino IDE

1. *Datei → Einstellungen → Zusätzliche Boardverwalter-URLs*:
   `https://espressif.github.io/arduino-esp32/package_esp32_index.json`
2. Boardverwalter: **esp32** von Espressif installieren (getestet mit 3.2.0).
3. Bibliotheksverwaltung: **Adafruit NeoPixel** (getestet mit 1.15.5) und **PubSubClient** von Nick O’Leary (getestet mit 2.8) installieren.
4. Ordner `firmware/WordClock16x16_WebUI` öffnen (`font.h` und `web_ui.h` müssen im selben Ordner liegen).
5. Board **ESP32 Dev Module**, Partition Scheme **Default 4MB with spiffs**, hochladen.

## Erste Einrichtung

1. Nach dem Flashen leuchtet **WLAN** rot.
2. Mit dem WLAN **WordClock-Setup** verbinden (ohne Passwort) – die Einrichtungsseite öffnet sich, sonst `http://192.168.4.1`.
3. Heimnetz wählen, Passwort eingeben, speichern. Die Uhr startet neu und zeigt ihre IP-Adresse als Laufschrift.
4. Web-Oberfläche: `http://wordclock.local` oder `http://<IP-Adresse>`.
5. Falls falsche Buchstaben leuchten: *System → LED-Ausrichtung → Testbild* und Startecke anpassen.

Ohne Heimnetz: auf der Einrichtungsseite **„Ohne Heimnetz nutzen (Offline-Modus)“** wählen.

## Updates

- **Web-Oberfläche:** *System → Firmware-Update* → `WordClock_Update_WLAN.bin` hochladen.
- **Arduino IDE:** *Werkzeuge → Port → Netzwerk-Ports → „wordclock at …“*, Passwort `wordclock` – oder das Admin-Passwort, falls eines gesetzt ist.

Einstellungen bleiben bei Updates erhalten.

## Smart-Home-Befehle (Auszug)

**Alle Befehle mit Parametern und Beispielen für Home Assistant, ioBroker, Node-RED und iOS-Kurzbefehle: [API.md](API.md)**


| Befehl | Wirkung |
|---|---|
| `/api/extra?n=GEBURTSTAG&on=1&color=FFB400` | Extra-Wort ein/aus, Farbe optional |
| `/api/scroll?text=Hallo&color=FF0000&passes=2` | Laufschrift |
| `/api/anim?id=0&sec=10` | Animation (0 Herz, 1 Feuerwerk, 2 Schnee, 3 Regenbogen, 4 Konfetti, 5 Matrix) |
| `/api/digital?sec=10` | Digitalanzeige |
| `/api/preview?n=TERMIN&sec=10` | Vorschau eines Worts |
| `/api/stop` | alles stoppen |
| `/api/power?on=0` · `/api/bri?v=80` | LEDs aus/an, Helligkeit |
| `/api/settime?epoch=1793520000` | Uhrzeit setzen (z. B. im Offline-Modus) |
| `/api/holidays?r=2&y=2027` | Feiertagsliste einer Region |

Mit gesetztem Passwort: `http://admin:PASSWORT@wordclock.local/api/…`

## Passwort vergessen?

Per USB `esptool erase_flash` ausführen und `WordClock_Komplett_USB_0x0.bin` neu flashen (alle Einstellungen werden gelöscht).

## Projektstruktur

```
firmware/WordClock16x16_WebUI/   Arduino-Sketch (.ino + font.h)
web/                             Web-Oberfläche (HTML); danach tools/gen_web.py ausführen
tools/gen_web.py                 packt web/ nach web_ui.h
tools/gen_font.py                erzeugt font.h aus DejaVu Sans Bold
sim/                             Simulator: Firmware auf dem PC (Linux) ausführen und testen
```

## Simulator und Tests

`sim/` führt die unveränderte Firmware auf einem Linux-PC aus, mit Web-Oberfläche unter `http://localhost:8080`:

```
arduino-cli compile --preprocess --fqbn esp32:esp32:esp32 firmware/WordClock16x16_WebUI > sketch.cpp
sim/build.sh sketch.cpp ~/Arduino/libraries/PubSubClient/src
sim/wordclock-sim          # von Hand ausprobieren
python3 sim/test.py        # alle Tests
```
WLAN-Funk, LED-Timing und Speicherverbrauch des ESP32 bildet der Simulator nicht nach.

## Hinweise

- Hardware-Design, Gehäuse und Front stammen von **AWSW** ([Printables](https://www.printables.com/model/768062-wordclock-16x16-2024)). Diese Firmware ist eine eigenständige Neuentwicklung und kein offizielles AWSW-Projekt.
- Die Pixelschrift für die Laufschrift ist aus **DejaVu Sans Bold** erzeugt (DejaVu-Fonts-Lizenz).
- Feiertagsregeln Stand 2026 (Abgleich mit der Übersicht des DGB).
