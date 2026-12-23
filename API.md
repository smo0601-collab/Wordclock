# WordClock 16x16 – alle Befehle (HTTP-API)

Für Home Assistant, ioBroker, Node-RED, FHEM, iOS-Kurzbefehle, `curl` usw. Gilt für Firmware **3.0.0**.

**Adresse:** `http://wordclock.local` oder `http://<IP-Adresse>`. Im Offline-Modus: `http://192.168.4.1`.
Alle Befehle sind einfache **HTTP-GET**-Aufrufe (Ausnahmen sind markiert). Antwort bei Erfolg: `OK`.

**Mit Zugriffsschutz** (Passwort gesetzt): HTTP-Basic-Auth mit Benutzer `admin`, z. B.
`http://admin:PASSWORT@wordclock.local/api/stop`.

**Farben** bei `/api/scroll`, `/api/anim`, `/api/digital` und `/api/extra` als **Hex ohne `#`**, z. B. `FF0000` für Rot.
Bei `/api/set` als `0xFF0000`, `%23FF0000` (kodiertes `#`) oder **Dezimalzahl** `16711680` (siehe [Farbtabelle](#farben-als-dezimalzahl)).

**Umlaute und Leerzeichen** in Adressen URL-kodieren: Leerzeichen `%20`, Ä `%C3%84`, Ö `%C3%96`, Ü `%C3%9C`, ä `%C3%A4`, ö `%C3%B6`, ü `%C3%BC`, ß `%C3%9F`, ♥ `%E2%99%A5`, `!` darf so bleiben. Die meisten Systeme (Home Assistant, Kurzbefehle) machen das automatisch.

---

## 1. Schnellübersicht

| Befehl | Wirkung |
|---|---|
| `/api/power?on=1` | LEDs an |
| `/api/power?on=0` | LEDs aus |
| `/api/bri?v=120` | Helligkeit tagsüber (1–255) |
| `/api/extra?n=MÜLL%20RAUS%20BRINGEN&on=1` | Extra-Wort einschalten |
| `/api/extra?n=MÜLL%20RAUS%20BRINGEN&on=0` | Extra-Wort ausschalten |
| `/api/scroll?text=Essen%20ist%20fertig!` | Laufschrift |
| `/api/anim?id=0&sec=10` | Animation (0 = Herz) |
| `/api/digital?sec=10` | Uhrzeit digital zeigen |
| `/api/timer?min=8&text=Pizza` | Kurzzeitwecker |
| `/api/stop` | Laufschrift/Animation/Vorschau sofort beenden |
| `/api/state` | Zustand abfragen (JSON) |

---

## 2. Anzeige steuern

### LEDs an/aus
```
/api/power?on=1        an
/api/power?on=0        aus
```

### Helligkeit (Tag)
```
/api/bri?v=120         1 … 255
```

### Extra-Wörter
```
/api/extra?n=<NAME>&on=1                 einschalten
/api/extra?n=<NAME>&on=0                 ausschalten
/api/extra?n=<NAME>&color=FFB400         nur Farbe ändern (Hex)
/api/extra?n=<NAME>&color=0              Farbe zurück auf Standard
/api/extra?n=<NAME>&on=1&color=00FF00    einschalten + Farbe
/api/extra?i=<NUMMER>&on=1               statt Name die Nummer
```
Der Name ist unabhängig von Groß-/Kleinschreibung, Leerzeichen dürfen fehlen (`n=MÜLLRAUSBRINGEN`, `n=gelbersack`).
Der alte Name `MÜLL RAUS` funktioniert weiterhin.

| Nr. | Name | Nr. | Name |
|---|---|---|---|
| 0 | ALARM | 9 | GELBER SACK |
| 1 | GEBURTSTAG | 10 | URLAUB |
| 2 | MÜLL RAUS BRINGEN | 11 | WERKSTATT |
| 3 | AUTO | 12 | FRISEUR |
| 4 | FEIERTAG | 13 | ZOCKEN |
| 5 | FORMEL1 | 14 | WORDCLOCK |
| 6 | DOWNLOAD | 15 | NEUSTART |
| 7 | WLAN | 16 | TERMIN |
| 8 | UPDATE | | |

Hinweis: Ein-/Ausschalten per Befehl ist dauerhaft (bleibt nach Neustart). Wörter aus Zeitplänen, Urlaub, Geburtstagen und Feiertagen leuchten zusätzlich automatisch.

---

## 3. Laufschrift, Animationen, Digitalanzeige

Mehrere Befehle hintereinander werden **nacheinander** abgespielt (Warteschlange, max. 12).
Mit `&now=1` wird alles Laufende abgebrochen und sofort gestartet.

### Laufschrift
```
/api/scroll?text=<TEXT>
/api/scroll?text=<TEXT>&color=FF0000&passes=2&now=1
```
| Parameter | Bedeutung | Standard |
|---|---|---|
| `text` | Text (Pflicht), mit Umlauten, €, °, ♥ | – |
| `color` | Farbe Hex, `0` = Regenbogen | `FFFFFF` |
| `passes` | Anzahl Durchläufe | 1 |
| `now` | `1` = sofort, Laufendes abbrechen | – |

### Animation
```
/api/anim?id=<ID>&sec=10
/api/anim?id=0&sec=15&color=FF1E3C&now=1
```
| `id` | Animation | `color` wirkt? |
|---|---|---|
| 0 | Herz (pochend) | ja (Standard Rot) |
| 1 | Feuerwerk | nein |
| 2 | Schnee | ja (Standard Weiß) |
| 3 | Regenbogen | nein |
| 4 | Konfetti | nein |
| 5 | Matrix | ja (Standard Grün) |
| 6 | Weihnachtsbaum | nein |
| 7 | Kaminfeuer | nein |
| 8 | Plasma | nein |
| 9 | Sternenhimmel | ja (Standard Warmweiß) |
| 10 | Geburtstagstorte | nein |

`sec` = Dauer 1–600 Sekunden (Standard 10).

### Digitalanzeige (HH oben, MM unten)
```
/api/digital?sec=10
/api/digital?sec=10&color=00C8FF&now=1
```

### Timer
```
/api/timer?min=8                    8 Minuten
/api/timer?min=1&sec=30&text=Tee    1:30, danach „Tee“ als Laufschrift
/api/timer?min=0                    abbrechen
```
Höchstens 99:59. Am Ende blinken Rahmen und ALARM 12 Sekunden, auch nachts in Taghelligkeit.

### Vorschau / Test
```
/api/preview?n=TERMIN&sec=10        Wort 10 s zusätzlich anzeigen
/api/preview?mask=528&sec=10        mehrere Wörter: Summe aus 2^Nummer (hier 16 + 512 = FEIERTAG + GELBER SACK)
/api/preview?night=1&sec=10         Nachtansicht testen
/api/bdtest?name=Anna&year=1990     Geburtstagsgruß testen (year optional)
/api/test?on=1                      LED-Testbild an
/api/test?on=0                      LED-Testbild aus
```

### Stoppen
```
/api/stop                           beendet alles inkl. Warteschlange, Timer und Testbild
```

---

## 4. Zustand abfragen

### `/api/state` (JSON, für Sensoren)
| Feld | Inhalt |
|---|---|
| `time` | Uhrzeit der Uhr als Text, z. B. `14.12.2026 07:30:12` |
| `epoch` | Unix-Zeit (0 = noch nicht gestellt) |
| `tsrc` | Quelle der Uhrzeit (Internet, vom Gerät, manuell …) |
| `mode` | `Uhr`, `Laufschrift/Animation`, `Testbild`, `Update`, `Einrichtung` … |
| `busy` | `1` solange Laufschrift/Animation/Vorschau läuft |
| `what` | was gerade läuft, z. B. `Laufschrift „Hallo“ (+1 danach)` |
| `ssid`, `rssi`, `ip` | WLAN-Name, Signalstärke (dBm), IP-Adresse |
| `offline` | `1` im Offline-Modus |
| `up` | Laufzeit in Sekunden |
| `heap` | freier Arbeitsspeicher (Bytes) |
| `drops`, `reason`, `dropAgo` | WLAN-Abbrüche seit Start, letzter Grund, vor wie vielen Minuten |
| `timer` | Restzeit des Timers in Sekunden (0 = aus) |
| `ma` | geschätzter LED-Strom in mA |
| `ntpAgo` | Minuten seit dem letzten Zeitabgleich (-1 = noch keiner) |
| `boot` | Grund des letzten Starts |
| `ap` | `1`, wenn das Einrichtungs-WLAN offen ist |
| `mqtt` | `aus`, `verbunden`, `nicht verbunden` |
| `px` | aktuelles Bild: 256 × 6 Hex-Zeichen (Zeile für Zeile) |

### `/api/config` (JSON)
Alle Einstellungen (`cfg`), Listen, Wort- und Animationsnamen, Regionen. Passwörter werden nicht ausgegeben.

### `/api/holidays?r=<REGION>&y=<JAHR>`
Feiertage des Jahres und des Folgejahres als JSON: `[{"d":"2026-12-25","n":"1. Weihnachtstag","g":"Frohe Weihnachten!"}, …]`.
Ohne `r` gilt die eingestellte Region, ohne `y` das aktuelle Jahr.

---

## 5. Uhrzeit stellen (z. B. Offline-Modus)
```
/api/settime?epoch=1797230000                      Unix-Zeit (Sekunden, UTC)
/api/settime?y=2026&mo=12&d=14&h=7&mi=30&s=0       Ortszeit
```
Sommer-/Winterzeit wird automatisch berücksichtigt.

---

## 6. Einstellungen ändern: `/api/set`

```
/api/set?<SCHLÜSSEL>=<WERT>
/api/set?briDay=80&nightOn=1                       mehrere auf einmal
```
Werte sind Zahlen (`0`/`1` für aus/an), Uhrzeiten in **Minuten seit Mitternacht** (22:00 = `1320`, 06:30 = `390`), Farben als **Dezimalzahl**.

| Schlüssel | Bedeutung | Werte |
|---|---|---|
| `power` | LEDs an/aus | 0/1 |
| `dispMode` | Anzeigeart | 0 = Wörter, 1 = Digital |
| `briDay` | Helligkeit Tag | 1–255 |
| `briBg` | Helligkeit Hintergrund | 0–255 |
| `colTime` | Farbe Uhrzeit | Dezimal |
| `colBg` | Hintergrundfarbe | Dezimal |
| `colExtra` | Standardfarbe Extra-Wörter | Dezimal |
| `rainbow` | Farbverlauf der Uhrzeit | 0 fest, 1 Zufall alle 5 Min., 2 Regenbogen |
| `quarter` | 10:15 Uhr | 0 VIERTEL NACH ZEHN, 1 VIERTEL ELF |
| `twenty` | 10:20 / 10:40 Uhr | 0 ZWANZIG NACH/VOR, 1 ZEHN VOR/NACH HALB |
| `genau` | „GENAU“ bei exakter Minute | 0/1 |
| `nyShow` | Silvester-Countdown | 0/1 |
| `smooth` | weiche Übergänge | 0/1 |
| `showEsIst` | „ES IST“ anzeigen | 0/1 |
| `showMinutes` | „+ 1–4 MINUTEN“ | 0/1 |
| `nightOn` | Nachtmodus | 0/1 |
| `nightFrom` / `nightTo` | Beginn/Ende Nacht | Minuten (0–1439) |
| `briNight` | Helligkeit Nacht | 0–255 (0 = aus) |
| `colTimeN` | Farbe Uhrzeit nachts | Dezimal |
| `quietNight` | nachts keine Laufschrift/Animation | 0/1 |
| `hourDig` | Digitalanzeige zur vollen Stunde | 0/1 |
| `hourDigSec` | deren Dauer | 3–60 s |
| `scrollMs` | Laufschrift-Tempo (ms pro Pixel, kleiner = schneller) | 20–250 |
| `showIp` | IP beim Start als Laufschrift | 0/1 |
| `bdGreet` | Geburtstagsgruß als Laufschrift | 0/1 |
| `bdEvery` | Gruß alle … Minuten | 1–1440 |
| `bdFrom` / `bdTo` | Gruß-Zeitraum | Minuten |
| `bdAnim` | Animation vor dem Gruß | 0–10, 255 = keine |
| `bdColor` | Farbe des Grußes | Dezimal |
| `holRegion` | Feiertage nach Region | siehe unten |
| `holScroll` | Feiertagsgruß stündlich 9–20 Uhr | 0/1 |
| `autoTime` | Offline: Zeit beim Öffnen der Seite übernehmen | 0/1 |
| `ntp` | Zeitserver | Text |
| `tz` | Zeitzone (POSIX) | Text, Standard `CET-1CEST,M3.5.0,M10.5.0/3` |
| `startCorner` | erste LED | 0 o. l., 1 o. r., 2 u. l., 3 u. r. |
| `byColumns` | Streifenrichtung | 1 senkrecht, 0 waagerecht |
| `serpentine` | Zickzack-Verdrahtung | 0/1 |
| `mqHost`, `mqPort`, `mqUser`, `mqPass` | MQTT-Broker (leerer Host = aus) | Text / Zahl |
| `mqTopic` | MQTT-Thema | Text, Standard `wordclock` |
| `mqHa` | Home-Assistant-Erkennung | 0/1 |
| `apName` | Name des eigenen WLANs (Offline) | Text (wirkt nach Neustart) |
| `apPass` | dessen Passwort | leer oder 8–63 Zeichen |

### Regionen für `holRegion`
| Nr. | Region | Nr. | Region |
|---|---|---|---|
| 0 | keine Feiertage | 11 | Niedersachsen |
| 1 | Baden-Württemberg | 12 | Nordrhein-Westfalen |
| 2 | Bayern (mit Mariä Himmelfahrt) | 13 | Rheinland-Pfalz |
| 3 | Bayern (ohne Mariä Himmelfahrt) | 14 | Saarland |
| 4 | Bayern – Stadt Augsburg | 15 | Sachsen |
| 5 | Berlin | 16 | Sachsen (mit Fronleichnam, sorbisches Gebiet) |
| 6 | Brandenburg | 17 | Sachsen-Anhalt |
| 7 | Bremen | 18 | Schleswig-Holstein |
| 8 | Hamburg | 19 | Thüringen |
| 9 | Hessen | 20 | Thüringen (mit Fronleichnam, Eichsfeld u. a.) |
| 10 | Mecklenburg-Vorpommern | | |

### Farben als Dezimalzahl
Dezimal = Rot × 65536 + Grün × 256 + Blau (oder Hex-Code in einen Rechner eingeben und in Dezimal umwandeln).

| Farbe | Hex | Dezimal |
|---|---|---|
| Rot | FF0000 | 16711680 |
| Orange | FF7800 | 16742400 |
| Gelb | FFE000 | 16769024 |
| Grün | 00FF00 | 65280 |
| Türkis | 00C8FF | 51455 |
| Blau | 0000FF | 255 |
| Lila | A000FF | 10486015 |
| Pink | FF3CC8 | 16727240 |
| Weiß | FFFFFF | 16777215 |
| Warmweiß | FFB464 | 16757860 |
| Schwarz / aus | 000000 | 0 |

---

## 7. System
```
/api/restart                    Neustart
/api/offline?on=1               Offline-Modus ein (Neustart)
/api/offline?on=0               Offline-Modus aus (Neustart)
/api/scan                       WLAN-Suche (JSON)
```
**POST-Befehle** (werden normalerweise nur von der Web-Oberfläche benutzt):
```
POST /api/wifireset                                     WLAN-Daten löschen (Neustart, Einrichtungs-WLAN öffnet)
POST /api/factory                                       ALLE Einstellungen löschen (Neustart)
POST /wifi          Formular: s=<WLAN>&p=<Passwort>     neues Heim-WLAN (Neustart)
POST /api/auth      Formular: u=<Benutzer>&p=<Passwort> Zugriffsschutz (leeres p = aus)
POST /api/list?k=…  Text: Zeitpläne (wr), Urlaub (vac), Geburtstage (bd), Laufschrift-/Animations-Zeitplan (sh)
POST /api/play      Text: einen Zeitplan-Eintrag sofort abspielen
POST /update        Datei-Upload: Firmware-Update (.bin)
```

---

## 8. MQTT

Broker unter *System → MQTT / Home Assistant* eintragen. Mit eingeschalteter Erkennung legt Home Assistant das Gerät „WordClock“ selbst an, die `rest_command`-Beispiele unten sind dann nicht nötig.
Standardthema ist `wordclock`, bei mehreren Uhren je Uhr ein anderes wählen.

| Thema | Nachricht |
|---|---|
| `wordclock/status` | `online` / `offline` (von der Uhr) |
| `wordclock/state`, `wordclock/light` | Zustand als JSON (von der Uhr) |
| `wordclock/light/set` | `{"state":"ON","brightness":120,"color":{"r":0,"g":200,"b":255}}` |
| `wordclock/extra/<Nr.>/set` | `ON` / `OFF`; Zustand unter `wordclock/extra/<Nr.>` |
| `wordclock/text/set` | Text für die Laufschrift |
| `wordclock/anim/set` | Nummer oder Name der Animation |
| `wordclock/timer/set` | Minuten, `0` = abbrechen |
| `wordclock/digital/set`, `wordclock/stop/set` | beliebig |
| `wordclock/set/<Schlüssel>` | jede Einstellung aus Abschnitt 6, z. B. `wordclock/set/briNight` = `10` |

Die Verbindung ist unverschlüsselt und nur für das Heimnetz gedacht.

## 9. Beispiele

### curl / Browser
```bash
curl "http://wordclock.local/api/scroll?text=Waschmaschine%20fertig&color=00FF00&now=1"
curl "http://wordclock.local/api/extra?n=GELBER%20SACK&on=1"
curl -u admin:PASSWORT "http://wordclock.local/api/power?on=0"      # mit Zugriffsschutz
```

### Home Assistant
`configuration.yaml`:
```yaml
rest_command:
  wordclock_text:
    url: "http://wordclock.local/api/scroll?now=1&color={{ color | default('FFFFFF') }}&text={{ text | urlencode }}"
    # username: admin          # nur mit Zugriffsschutz
    # password: !secret wordclock_pw
  wordclock_wort:
    url: "http://wordclock.local/api/extra?n={{ wort | urlencode }}&on={{ an }}"
  wordclock_anim:
    url: "http://wordclock.local/api/anim?id={{ id }}&sec={{ sec | default(10) }}"
  wordclock_power:
    url: "http://wordclock.local/api/power?on={{ an }}"
  wordclock_helligkeit:
    url: "http://wordclock.local/api/bri?v={{ wert }}"
  wordclock_stop:
    url: "http://wordclock.local/api/stop"

sensor:
  - platform: rest
    name: WordClock
    resource: http://wordclock.local/api/state
    value_template: "{{ value_json.mode }}"
    json_attributes: [time, ip, rssi, what, up, drops]
    scan_interval: 60
```
Automation (Beispiel: Waschmaschine fertig):
```yaml
action:
  - service: rest_command.wordclock_text
    data:
      text: "Waschmaschine fertig!"
      color: "00FF00"
  - service: rest_command.wordclock_wort
    data: { wort: "MÜLL RAUS BRINGEN", an: 1 }
```

### ioBroker
- **Blockly**: Baustein *„request“* bzw. *„exec“* mit `http://wordclock.local/api/scroll?text=...`
- **JavaScript-Adapter**:
  ```js
  httpGet('http://wordclock.local/api/scroll?now=1&text=' + encodeURIComponent('Post ist da!'));
  httpGet('http://wordclock.local/api/extra?n=GELBER%20SACK&on=1');
  ```

### Node-RED / FHEM / andere
Einfach einen HTTP-GET auf die gewünschte Adresse senden (Node-RED: Knoten *http request*, FHEM: `GetFileFromURL` oder `HttpUtils_NonblockingGet`).

### iOS-Kurzbefehle
Aktion **„Inhalte von URL abrufen“** mit z. B. `http://wordclock.local/api/anim?id=0&sec=10`.
Mit Zugriffsschutz die Adresse als `http://admin:PASSWORT@wordclock.local/...` eintragen.

---

## Hinweise
- **Neu in 3.0:** `wifireset` und `factory` gehen nur noch per POST. Aufrufe von fremden Webseiten werden mit 403 abgelehnt; hinter einem Reverse-Proxy muss dieser den ursprünglichen `Host` weitergeben.
- `wordclock.local` funktioniert nicht in jedem Netz (z. B. manche Android-Geräte). Dann die IP-Adresse verwenden – am besten im Router eine feste IP für die Uhr vergeben.
- Befehle, die Einstellungen ändern (`/api/set`, `/api/extra`, `/api/power`, `/api/bri`), werden dauerhaft gespeichert. Sehr häufiges Schalten (z. B. jede Sekunde) bitte vermeiden, um den Flash-Speicher zu schonen.
