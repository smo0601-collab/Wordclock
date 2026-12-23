# Änderungen

## 3.0.0
**Zuverlässigkeit**
- WLAN-Ausfall: Die Uhr zeigt immer weiter die Zeit. Bisher startete sie nach 30 Minuten neu und zeigte nur noch „WLAN“
- Stromausfall: Startet der Router langsamer als die Uhr, verbindet sie sich nachträglich
- Abgebrochenes Browser-Update lässt die Uhr nicht mehr auf „UPDATE“ hängen
- Stürzt eine neue Firmware beim Start ab, kehrt die Uhr zur vorherigen zurück; hängt das Programm, startet sie nach 30 s neu
- Listen liegen im Dateisystem (je 8000 statt 3800 Zeichen), Speicherfehler werden gemeldet
- Einstellungen werden gesammelt gespeichert (schont den Flash)
- Geburtstag am 29.02. gilt in Nicht-Schaltjahren am 28.02., „monatlich am 31.“ am Monatsletzten

**Sicherheit**
- Admin-Passwort gilt auch für Updates aus der Arduino IDE
- Fremde Webseiten können die Uhr nicht mehr fernsteuern; Löschbefehle nur per POST

**Neu**
- MQTT mit Home-Assistant-Erkennung
- Timer, Silvester-Countdown
- Animationen: Weihnachtsbaum, Kaminfeuer, Plasma, Sternenhimmel, Geburtstagstorte
- Wortwahl: VIERTEL ELF, ZEHN VOR HALB ELF, GENAU; Uhrzeit im Regenbogen-Verlauf
- Sicherung und Wiederherstellung, Update-Prüfung, mehr Statuswerte
- `/api/set` versteht Hex-Farben; Wortnamen mit Umlauten auch klein geschrieben
- Simulator mit automatischen Tests

## 2.7.0
- „MÜLL RAUS BRINGEN“: Extra-Wort aus drei Teilen (MÜLL + RAUS + BRINGEN); alte Einstellungen und Befehle mit „MÜLL RAUS“ funktionieren weiter
- Zeitpläne: wöchentlich an Wochentagen, alle 2–8 Wochen ab Datum, monatlich am Tag X
- Fehlerbehebung: Zeitfenster über Mitternacht (z. B. Di 18:00–08:00) bleiben bis zum Morgen aktiv
- Feiertage automatisch nach Bundesland inkl. Teilregionen, Liste der nächsten Feiertage, optionaler Feiertagsgruß

## 2.6.0
- Zugriffsschutz mit Benutzer `admin`, Passwort standardmäßig leer (= kein Schutz)

## 2.5.0
- Überall testen (▶) und stoppen (■), Stopp-Leiste solange etwas läuft
- Vorschau-Befehle `/api/preview`, `/api/bdtest`

## 2.4.0
- Eigene Farbe für jedes Extra-Wort

## 2.3.0
- Einrichtungs- und Offline-WLAN ohne Passwort

## 2.2.0
- Offline-Modus (eigenes WLAN, Uhrzeit vom Gerät oder manuell)

## 2.1.0
- Stabilere WLAN-Verbindung: Stromsparmodus aus, gestufte Wiederverbindung, WLAN-Diagnose

## 2.0.0
- Zeitpläne für Extra-Wörter, Urlaub, Geburtstage
- Laufschrift und Animationen (sofort oder nach Zeitplan), Digitalanzeige
- WLAN neu eingeben, Update-Dateien für WLAN und USB

## 1.0.0
- Erste Version: Wortuhr mit Web-Oberfläche, WLAN-Einrichtung, NTP, Nachtmodus, Update über WLAN
