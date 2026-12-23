/*
  ============================================================================
   WordClock 16x16 – eigene Firmware mit Web-Oberfläche          Version 3.0.0
  ============================================================================
   Hardware (identisch zur AWSW WordClock 16x16 – 2024):
     - NodeMCU ESP32 (USB-C)
     - 16x16 WS2812B LED-Matrix (256 LEDs)
     - Verkabelung:   ESP32 D32 (GPIO 32) -> DIN der Matrix
                      ESP32 VIN           -> 5V
                      ESP32 GND           -> GND
     - Netzteil 5V / 3A

   Arduino IDE:
     - Boardpaket "esp32" von Espressif, Board "ESP32 Dev Module"
     - Partition Scheme: "Default 4MB with spiffs"  (nötig für Updates über WLAN)
     - Bibliothek: "Adafruit NeoPixel" (Bibliotheksverwaltung)
     - Bibliothek: "PubSubClient" von Nick O'Leary (für MQTT / Home Assistant)
     - font.h und web_ui.h müssen im selben Ordner liegen (weitere Reiter).
       web_ui.h wird aus dem Ordner web erzeugt: python3 tools/gen_web.py

   Erste Einrichtung:
     1. Per USB flashen (ggf. BOOT-Taste halten, bis "Writing..." erscheint).
     2. Das Wort "WLAN" leuchtet rot -> mit WLAN "WordClock-Setup" verbinden
        (ohne Passwort), Heimnetz auswählen, speichern.
     3. Die IP-Adresse läuft als Laufschrift über die Uhr.
        Web-Oberfläche: http://wordclock.local oder http://<IP-Adresse>

   Offline-Modus (ohne Heimnetz/Internet):
     - Einrichtungsseite -> "Ohne Heimnetz nutzen" oder System -> Offline-Modus.
     - Die Uhr öffnet das offene WLAN "WordClock" (ohne Passwort), Seite http://192.168.4.1
     - Die Uhrzeit wird beim Öffnen der Seite vom Handy/PC übernommen, manuell
       gesetzt oder per /api/settime?epoch=... von einem anderen Gerät.
     - Nach Stromausfall leuchten "ZEIT" und "WLAN": Seite einmal öffnen genügt.

   Zugriffsschutz:
     - System -> Zugriffsschutz: Benutzername (Standard "admin") und Passwort
       (Standard leer = kein Schutz). Mit Passwort fragt der Browser danach.
     - Passwort vergessen? Per USB "esptool erase_flash" ausführen und die
       Komplettdatei neu flashen (alle Einstellungen werden gelöscht).

   Updates über WLAN:
     a) Arduino IDE: Werkzeuge -> Port -> Netzwerk-Ports -> "wordclock at ..."
        -> Hochladen, Passwort: wordclock (OTA_PASS)
     b) Web-Oberfläche: System -> Firmware-Update -> .bin-Datei hochladen
        (Arduino IDE: Sketch -> Kompilierte Binärdatei exportieren)
  ============================================================================
*/

#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <Update.h>
#include <ArduinoOTA.h>
#include <LittleFS.h>
#include <PubSubClient.h>
#include <esp_ota_ops.h>
#include <esp_task_wdt.h>
#include <esp_sntp.h>
#include <time.h>
#include <vector>
#include <algorithm>
#include <Adafruit_NeoPixel.h>
#include "font.h"
#include "web_ui.h"

// ---------------------------------------------------------------------------
// Feste Hardware-Einstellungen (wie beim Original)
// ---------------------------------------------------------------------------
#define LED_PIN        32      // D32 -> DIN
#define GRID           16
#define NUM_LEDS       (GRID * GRID)
#define MAX_CURRENT_MA 2500    // Sicherheitsgrenze für 5V/3A-Netzteil

#define FW_VERSION     "3.0.0"
#define AP_SSID        "WordClock-Setup"
#define HOSTNAME       "wordclock"
#define OTA_PASS       "wordclock"   // Passwort für Updates aus der Arduino IDE (nur solange kein Admin-Passwort gesetzt ist)

Adafruit_NeoPixel strip(NUM_LEDS, LED_PIN, NEO_GRB + NEO_KHZ800);
WebServer server(80);
DNSServer dns;
Preferences prefs;

// ---------------------------------------------------------------------------
// Frontlayout (Deutsch)
// ---------------------------------------------------------------------------
const char* const LAYOUT[GRID] = {
  "ALARMGEBURTSTAGW",
  "MÜLLAUTOFEIERTAG",
  "AFORMEL1DOWNLOAD",
  "WLANUPDATERAUSES",
  "BRINGENISTGELBER",
  "SACKZEITZWANZIGF",
  "HALBGURLAUBGENAU",
  "ZEHNWERKSTATTZUM",
  "FÜNFRISEURZOCKEN",
  "WORDCLOCKVIERTEL",
  "VORNEUSTARTERMIN",
  "NACHLHALBVSIEBEN",
  "SECHSNEUNZEHNELF",
  "EINSDREIVIERZWEI",
  "ACHTZWÖLFÜNFUUHR",
  "S+1234OKMINUTENW"
};

struct Word { uint8_t row, col, len; };

const Word W_ES      = { 3, 14, 2 };
const Word W_IST     = { 4,  7, 3 };
const Word W_M_FUENF = { 8,  0, 4 };
const Word W_M_ZEHN  = { 7,  0, 4 };
const Word W_ZWANZIG = { 5,  8, 7 };
const Word W_VIERTEL = { 9,  9, 7 };
const Word W_HALB    = {11,  5, 4 };   // "FÜNF VOR HALB ELF"
const Word W_VOR     = {10,  0, 3 };
const Word W_NACH    = {11,  0, 4 };
const Word W_UHR     = {14, 13, 3 };
const Word W_PLUS    = {15,  1, 1 };
const Word W_MINUTE  = {15,  8, 6 };
const Word W_MINUTEN = {15,  8, 7 };
const Word W_DIGIT[4]= { {15,2,1}, {15,3,1}, {15,4,1}, {15,5,1} };

const Word W_HOUR[12] = {   // 0 = zwölf, 1 = eins ... 11 = elf
  {14, 4, 5}, {13, 0, 4}, {13,12, 4}, {13, 4, 4}, {13, 8, 4}, {14, 8, 4},
  {12, 0, 5}, {11,10, 6}, {14, 0, 4}, {12, 5, 4}, {12, 9, 4}, {12,13, 3}
};
const Word W_EIN = {13, 0, 3};
const Word W_GENAU = {6, 11, 5};
const Word W_ZEIT = {5, 4, 4};   // Hinweis im Offline-Modus: Zeit stellen

struct ExtraWord { const char* name; Word w1; Word w2; Word w3; };   // bis zu 3 Teile
const ExtraWord EXTRAS[] = {
  { "ALARM",       { 0, 0, 5}, {0,0,0}, {0,0,0} },   // 0
  { "GEBURTSTAG",  { 0, 5,10}, {0,0,0}, {0,0,0} },   // 1
  { "MÜLL RAUS BRINGEN", { 1, 0, 4}, {3,10,4}, {4,0,7} },  // 2  MÜLL + RAUS + BRINGEN
  { "AUTO",        { 1, 4, 4}, {0,0,0}, {0,0,0} },   // 3
  { "FEIERTAG",    { 1, 8, 8}, {0,0,0}, {0,0,0} },   // 4
  { "FORMEL1",     { 2, 1, 7}, {0,0,0}, {0,0,0} },   // 5
  { "DOWNLOAD",    { 2, 8, 8}, {0,0,0}, {0,0,0} },   // 6
  { "WLAN",        { 3, 0, 4}, {0,0,0}, {0,0,0} },   // 7
  { "UPDATE",      { 3, 4, 6}, {0,0,0}, {0,0,0} },   // 8
  { "GELBER SACK", { 4,10, 6}, {5,0,4}, {0,0,0} },   // 9
  { "URLAUB",      { 6, 5, 6}, {0,0,0}, {0,0,0} },   // 10
  { "WERKSTATT",   { 7, 4, 9}, {0,0,0}, {0,0,0} },   // 11
  { "FRISEUR",     { 8, 3, 7}, {0,0,0}, {0,0,0} },   // 12
  { "ZOCKEN",      { 8,10, 6}, {0,0,0}, {0,0,0} },   // 13
  { "WORDCLOCK",   { 9, 0, 9}, {0,0,0}, {0,0,0} },   // 14
  { "NEUSTART",    {10, 3, 8}, {0,0,0}, {0,0,0} },   // 15
  { "TERMIN",      {10,10, 6}, {0,0,0}, {0,0,0} },   // 16
};
const uint8_t NUM_EXTRAS = sizeof(EXTRAS) / sizeof(EXTRAS[0]);
enum { X_ALARM = 0, X_GEBURTSTAG = 1, X_FEIERTAG = 4, X_WLAN = 7, X_UPDATE = 8, X_URLAUB = 10, X_WORDCLOCK = 14 };

// ---------------------------------------------------------------------------
// Gesetzliche Feiertage nach Bundesland (Regionen mit Teil-Feiertagen extra)
// ---------------------------------------------------------------------------
const char* const REGIONS[] = {
  "– keine Feiertage –", "Baden-Württemberg", "Bayern (mit Mariä Himmelfahrt)", "Bayern (ohne Mariä Himmelfahrt)",
  "Bayern – Stadt Augsburg", "Berlin", "Brandenburg", "Bremen", "Hamburg", "Hessen", "Mecklenburg-Vorpommern",
  "Niedersachsen", "Nordrhein-Westfalen", "Rheinland-Pfalz", "Saarland", "Sachsen",
  "Sachsen (mit Fronleichnam, sorbisches Gebiet)", "Sachsen-Anhalt", "Schleswig-Holstein", "Thüringen",
  "Thüringen (mit Fronleichnam, Eichsfeld u. a.)"
};
const uint8_t NUM_REGIONS = sizeof(REGIONS) / sizeof(REGIONS[0]);
#define RB(x) (1UL << (x))
const uint32_t R_ALL = 0x1FFFFEUL;                 // Regionen 1..20
const uint32_t R_BY  = RB(2) | RB(3) | RB(4);
const uint32_t R_SN  = RB(15) | RB(16);
const uint32_t R_TH  = RB(19) | RB(20);

struct Holiday { const char* name; uint8_t type; int8_t a; int8_t b; uint32_t regions; };
// type 0: festes Datum (a = Monat, b = Tag), 1: Ostersonntag + a Tage, 2: Buß- und Bettag
const Holiday HOLIDAYS[] = {
  { "Neujahr",                   0,  1,  1, R_ALL },
  { "Heilige Drei Könige",       0,  1,  6, RB(1) | R_BY | RB(17) },
  { "Internationaler Frauentag", 0,  3,  8, RB(5) | RB(10) },
  { "Karfreitag",                1, -2,  0, R_ALL },
  { "Ostersonntag",              1,  0,  0, RB(6) },
  { "Ostermontag",               1,  1,  0, R_ALL },
  { "Tag der Arbeit",            0,  5,  1, R_ALL },
  { "Christi Himmelfahrt",       1, 39,  0, R_ALL },
  { "Pfingstsonntag",            1, 49,  0, RB(6) },
  { "Pfingstmontag",             1, 50,  0, R_ALL },
  { "Fronleichnam",              1, 60,  0, RB(1) | R_BY | RB(9) | RB(12) | RB(13) | RB(14) | RB(16) | RB(20) },
  { "Augsburger Friedensfest",   0,  8,  8, RB(4) },
  { "Mariä Himmelfahrt",         0,  8, 15, RB(2) | RB(4) | RB(14) },
  { "Weltkindertag",             0,  9, 20, R_TH },
  { "Tag der Deutschen Einheit", 0, 10,  3, R_ALL },
  { "Reformationstag",           0, 10, 31, RB(6) | RB(7) | RB(8) | RB(10) | RB(11) | R_SN | RB(17) | RB(18) | R_TH },
  { "Allerheiligen",             0, 11,  1, RB(1) | R_BY | RB(12) | RB(13) | RB(14) },
  { "Buß- und Bettag",           2,  0,  0, R_SN },
  { "1. Weihnachtstag",          0, 12, 25, R_ALL },
  { "2. Weihnachtstag",          0, 12, 26, R_ALL },
};

const char* const ANIM_NAMES[] = { "Herz (pochend)", "Feuerwerk", "Schnee", "Regenbogen", "Konfetti", "Matrix",
                                   "Weihnachtsbaum", "Kaminfeuer", "Plasma", "Sternenhimmel", "Geburtstagstorte" };
const uint8_t NUM_ANIMS = sizeof(ANIM_NAMES) / sizeof(ANIM_NAMES[0]);

// Ziffern 6x7 für die Digitalanzeige (Bit 5 = linke Spalte)
const uint8_t DIGITS[10][7] = {
  {0x1E,0x33,0x33,0x33,0x33,0x33,0x1E}, // 0
  {0x0C,0x1C,0x0C,0x0C,0x0C,0x0C,0x1E}, // 1
  {0x1E,0x33,0x03,0x06,0x0C,0x18,0x3F}, // 2
  {0x3E,0x03,0x03,0x1E,0x03,0x03,0x3E}, // 3
  {0x06,0x0E,0x16,0x26,0x3F,0x06,0x06}, // 4
  {0x3F,0x30,0x3E,0x03,0x03,0x33,0x1E}, // 5
  {0x1E,0x30,0x30,0x3E,0x33,0x33,0x1E}, // 6
  {0x3F,0x03,0x06,0x0C,0x0C,0x18,0x18}, // 7
  {0x1E,0x33,0x33,0x1E,0x33,0x33,0x1E}, // 8
  {0x1E,0x33,0x33,0x1F,0x03,0x03,0x1E}, // 9
};

// ---------------------------------------------------------------------------
// Einstellungen
// ---------------------------------------------------------------------------
struct Config {
  String   ssid, pass;
  String   ntp     = "de.pool.ntp.org";
  String   tz      = "CET-1CEST,M3.5.0,M10.5.0/3";
  uint32_t colTime = 0x00C8FF;
  uint32_t colBg   = 0x000000;
  uint32_t colExtra= 0xFF3CC8;
  uint32_t colTimeN= 0xFF7800;
  uint8_t  briDay  = 120;
  uint8_t  briBg   = 30;
  uint8_t  briNight= 15;
  bool     nightOn = true;
  uint16_t nightFrom = 22 * 60;
  uint16_t nightTo   = 6 * 60;
  bool     quietNight = true;    // nachts keine Laufschrift/Animationen
  bool     showEsIst = true;
  bool     showMinutes = true;
  bool     smooth    = true;
  uint8_t  rainbow   = 0;        // 0 = feste Farbe, 1 = Zufallsfarbe alle 5 min, 2 = Regenbogen-Verlauf
  bool     power     = true;
  uint8_t  dispMode  = 0;        // 0 = Wörter, 1 = Digital
  bool     hourDig   = true;     // Digitalanzeige zur vollen Stunde
  uint8_t  hourDigSec= 10;
  uint8_t  scrollMs  = 70;       // ms pro Pixel Laufschrift
  bool     showIp    = true;     // IP-Adresse beim Start als Laufschrift
  bool     bdGreet   = true;     // Geburtstagsgruß als Laufschrift
  uint16_t bdEvery   = 60;
  uint16_t bdFrom    = 8 * 60;
  uint16_t bdTo      = 21 * 60;
  uint8_t  bdAnim    = 0;        // 255 = keine
  uint32_t bdColor   = 0xFFB400;
  uint8_t  startCorner = 1;
  bool     byColumns   = true;
  bool     serpentine  = true;
  uint32_t extrasMask  = 0;      // manuell eingeschaltete Extra-Wörter
  uint8_t  holRegion   = 0;      // Feiertage: Region aus REGIONS (0 = aus)
  bool     holScroll   = false;  // Feiertagsgruß stündlich als Laufschrift
  bool     offline     = false;  // Offline-Modus: eigenes WLAN, Zeit vom Gerät
  String   apName      = "WordClock";
  String   apPass      = "";         // leer = offenes WLAN ohne Passwort
  bool     autoTime    = true;   // Zeit beim Öffnen der Web-Oberfläche automatisch übernehmen
  uint8_t  twenty      = 0;      // 0 = ZWANZIG NACH ZEHN, 1 = ZEHN VOR HALB ELF
  uint8_t  quarter     = 0;      // 0 = VIERTEL NACH ZEHN, 1 = VIERTEL ELF
  bool     genau       = false;  // "ES IST GENAU ..." wenn die Minute exakt passt
  bool     nyShow      = true;   // Silvester: Countdown, Feuerwerk, Neujahrsgruß
  String   mqHost, mqUser, mqPass;   // MQTT, leerer Host = aus
  uint16_t mqPort      = 1883;
  String   mqTopic     = "wordclock";
  bool     mqHa        = true;   // Home-Assistant-Erkennung (MQTT Discovery)
  String   adminUser   = "admin";  // Zugriffsschutz: Benutzername
  String   adminPass   = "";       // leer = kein Schutz
} cfg;

// Eigene Farbe je Extra-Wort (0 = Standardfarbe cfg.colExtra)
uint32_t exColors[NUM_EXTRAS] = {};

// Listen (als Text gespeichert, Felder mit | getrennt, Einträge mit Zeilenumbruch)
String rawWr, rawVac, rawBd, rawSh;

struct Rule { uint8_t kind = 0, mask = 0; uint32_t date = 0; uint16_t from = 0, to = 0; };
// kind: 0 täglich, 1 wöchentlich an Wochentagen (mask Bit0 = Mo ... Bit6 = So), 2 jährlich (date = MMTT),
//       3 einmalig (date = JJJJMMTT), 4 alle <mask> Wochen ab Startdatum (date = JJJJMMTT), 5 monatlich (date = Tag)
struct WordRule { uint8_t word; Rule r; };
struct Vac      { uint32_t from, to; };
struct Bday     { String name; uint16_t mmdd; uint16_t year; };
struct ShowE    { uint8_t type, anim; uint32_t color; Rule r; uint16_t every, dur; String text; };
// Warteschlange für Laufschrift/Animation/Digitalanzeige
enum { P_TEXT = 0, P_ANIM = 1, P_DIGI = 2, P_PREVIEW = 3, P_FLASH = 4 };   // PREVIEW: color = Wortmaske, anim Bit0 = Nachtansicht
struct Play { uint8_t type; uint8_t anim; uint32_t color; uint16_t dur; String text; bool loud; };   // loud: Taghelligkeit auch nachts
struct Particle { float x, y, vx, vy; uint32_t c; int16_t life; };
struct Flake { float x, y, v; };

std::vector<WordRule> wordRules;
std::vector<Vac>      vacs;
std::vector<Bday>     bdays;
std::vector<ShowE>    shows;

int splitFields(const String& s, String* f, int maxF) {
  int n = 0, start = 0;
  while (n < maxF) {
    int p = s.indexOf('|', start);
    if (p < 0 || n == maxF - 1) { f[n++] = s.substring(start); break; }
    f[n++] = s.substring(start, p);
    start = p + 1;
  }
  return n;
}

// Liefert die nächste nicht-leere Zeile ab pos (false am Ende)
bool nextLine(const String& s, int& pos, String& line) {
  while (pos < (int)s.length()) {
    int p = s.indexOf('\n', pos);
    if (p < 0) p = s.length();
    line = s.substring(pos, p); line.trim();
    pos = p + 1;
    if (line.length()) return true;
  }
  return false;
}

void parseLists() {
  String f[11], l;
  int pos;
  wordRules.clear(); vacs.clear(); bdays.clear(); shows.clear();
  pos = 0;
  while (nextLine(rawWr, pos, l)) {
    if (splitFields(l, f, 6) < 6) continue;
    WordRule w; w.word = f[0].toInt();
    w.r.kind = f[1].toInt(); w.r.mask = f[2].toInt(); w.r.date = f[3].toInt();
    w.r.from = f[4].toInt(); w.r.to = f[5].toInt();
    if (w.word < NUM_EXTRAS) wordRules.push_back(w);
  }
  pos = 0;
  while (nextLine(rawVac, pos, l)) {
    if (splitFields(l, f, 2) < 2) continue;
    vacs.push_back({ (uint32_t)f[0].toInt(), (uint32_t)f[1].toInt() });
  }
  pos = 0;
  while (nextLine(rawBd, pos, l)) {
    if (splitFields(l, f, 3) < 3) continue;
    bdays.push_back({ f[0], (uint16_t)f[1].toInt(), (uint16_t)f[2].toInt() });
  }
  pos = 0;
  while (nextLine(rawSh, pos, l)) {
    if (splitFields(l, f, 11) < 11) continue;
    ShowE e; e.type = f[0].toInt(); e.anim = f[1].toInt(); e.color = f[2].toInt();
    e.r.kind = f[3].toInt(); e.r.mask = f[4].toInt(); e.r.date = f[5].toInt();
    e.r.from = f[6].toInt(); e.r.to = f[7].toInt();
    e.every = f[8].toInt(); e.dur = f[9].toInt(); e.text = f[10];
    shows.push_back(e);
  }
}

// ---------------------------------------------------------------------------
// Listen liegen als Dateien im Flash-Dateisystem. Der Einstellungsspeicher (NVS)
// hat nur 20 kB – vier große Listen passten dort nicht sicher hinein.
// ---------------------------------------------------------------------------
#define MAX_LIST 8000
bool fsOk = false;

String readList(const char* k) {
  String path = String("/") + k + ".txt";
  if (fsOk && LittleFS.exists(path)) {
    File f = LittleFS.open(path, "r");
    if (f) { String s = f.readString(); f.close(); return s; }
  }
  prefs.begin("wc", true);                    // Bestand aus Version 2.x übernehmen
  String key = String("L") + k;
  String s = prefs.isKey(key.c_str()) ? prefs.getString(key.c_str(), "") : String("");
  prefs.end();
  return s;
}

bool writeList(const char* k, const String& body) {
  if (fsOk) {                                 // erst komplett schreiben, dann austauschen
    String path = String("/") + k + ".txt", tmp = path + ".neu";
    File f = LittleFS.open(tmp, "w");
    if (!f) return false;
    size_t n = f.print(body); f.close();
    if (n != body.length()) { LittleFS.remove(tmp); return false; }
    return LittleFS.rename(tmp, path);
  }
  if (body.length() > 3800) return false;
  prefs.begin("wc", false);
  size_t n = prefs.putString((String("L") + k).c_str(), body);
  prefs.end();
  return n == body.length();
}

void loadConfig() {
  prefs.begin("wc", true);
  cfg.ssid      = prefs.getString("ssid", "");
  cfg.pass      = prefs.getString("pass", "");
  cfg.ntp       = prefs.getString("ntp", cfg.ntp);
  cfg.tz        = prefs.getString("tz", cfg.tz);
  cfg.colTime   = prefs.getUInt("cT", cfg.colTime);
  cfg.colBg     = prefs.getUInt("cB", cfg.colBg);
  cfg.colExtra  = prefs.getUInt("cE", cfg.colExtra);
  cfg.colTimeN  = prefs.getUInt("cN", cfg.colTimeN);
  cfg.briDay    = prefs.getUChar("bD", cfg.briDay);
  cfg.briBg     = prefs.getUChar("bB", cfg.briBg);
  cfg.briNight  = prefs.getUChar("bN", cfg.briNight);
  cfg.nightOn   = prefs.getBool("nOn", cfg.nightOn);
  cfg.nightFrom = prefs.getUShort("nF", cfg.nightFrom);
  cfg.nightTo   = prefs.getUShort("nT", cfg.nightTo);
  cfg.quietNight= prefs.getBool("qN", cfg.quietNight);
  cfg.showEsIst = prefs.getBool("esI", cfg.showEsIst);
  cfg.showMinutes = prefs.getBool("min", cfg.showMinutes);
  cfg.smooth    = prefs.getBool("smo", cfg.smooth);
  cfg.rainbow   = prefs.getUChar("rnd", cfg.rainbow);
  cfg.power     = prefs.getBool("pwr", cfg.power);
  cfg.dispMode  = prefs.getUChar("dM", cfg.dispMode);
  cfg.hourDig   = prefs.getBool("hD", cfg.hourDig);
  cfg.hourDigSec= prefs.getUChar("hS", cfg.hourDigSec);
  cfg.scrollMs  = prefs.getUChar("sM", cfg.scrollMs);
  cfg.showIp    = prefs.getBool("sI", cfg.showIp);
  cfg.bdGreet   = prefs.getBool("bG", cfg.bdGreet);
  cfg.bdEvery   = prefs.getUShort("bE", cfg.bdEvery);
  cfg.bdFrom    = prefs.getUShort("bF", cfg.bdFrom);
  cfg.bdTo      = prefs.getUShort("bT", cfg.bdTo);
  cfg.bdAnim    = prefs.getUChar("bA", cfg.bdAnim);
  cfg.bdColor   = prefs.getUInt("bdC", cfg.bdColor);
  cfg.startCorner = prefs.getUChar("sC", cfg.startCorner);
  cfg.byColumns = prefs.getBool("bC", cfg.byColumns);
  cfg.serpentine= prefs.getBool("sp", cfg.serpentine);
  cfg.extrasMask= prefs.getUInt("ex", cfg.extrasMask);
  cfg.holRegion = prefs.getUChar("hol", cfg.holRegion);
  cfg.holScroll = prefs.getBool("holS", cfg.holScroll);
  memset(exColors, 0, sizeof(exColors));
  prefs.getBytes("exC", exColors, sizeof(exColors));
  cfg.offline   = prefs.getBool("off", cfg.offline);
  cfg.apName    = prefs.getString("apN", cfg.apName);
  cfg.apPass    = prefs.getString("apP2", cfg.apPass);
  cfg.autoTime  = prefs.getBool("aT", cfg.autoTime);
  cfg.adminUser = prefs.getString("aU", cfg.adminUser);
  cfg.adminPass = prefs.getString("aPw", cfg.adminPass);
  cfg.twenty    = prefs.getUChar("tw", cfg.twenty);
  cfg.quarter   = prefs.getUChar("qu", cfg.quarter);
  cfg.genau     = prefs.getBool("gen", cfg.genau);
  cfg.nyShow    = prefs.getBool("ny", cfg.nyShow);
  cfg.mqHost    = prefs.getString("mH", cfg.mqHost);
  cfg.mqUser    = prefs.getString("mU", cfg.mqUser);
  cfg.mqPass    = prefs.getString("mP", cfg.mqPass);
  cfg.mqPort    = prefs.getUShort("mO", cfg.mqPort);
  cfg.mqTopic   = prefs.getString("mT", cfg.mqTopic);
  cfg.mqHa      = prefs.getBool("mA", cfg.mqHa);
  prefs.end();
  rawWr = readList("wr"); rawVac = readList("vac"); rawBd = readList("bd"); rawSh = readList("sh");
  parseLists();
}

void saveConfig() {
  prefs.begin("wc", false);
  prefs.putString("ssid", cfg.ssid);
  prefs.putString("pass", cfg.pass);
  prefs.putString("ntp", cfg.ntp);
  prefs.putString("tz", cfg.tz);
  prefs.putUInt("cT", cfg.colTime);
  prefs.putUInt("cB", cfg.colBg);
  prefs.putUInt("cE", cfg.colExtra);
  prefs.putUInt("cN", cfg.colTimeN);
  prefs.putUChar("bD", cfg.briDay);
  prefs.putUChar("bB", cfg.briBg);
  prefs.putUChar("bN", cfg.briNight);
  prefs.putBool("nOn", cfg.nightOn);
  prefs.putUShort("nF", cfg.nightFrom);
  prefs.putUShort("nT", cfg.nightTo);
  prefs.putBool("qN", cfg.quietNight);
  prefs.putBool("esI", cfg.showEsIst);
  prefs.putBool("min", cfg.showMinutes);
  prefs.putBool("smo", cfg.smooth);
  prefs.putUChar("rnd", cfg.rainbow);
  prefs.putBool("pwr", cfg.power);
  prefs.putUChar("dM", cfg.dispMode);
  prefs.putBool("hD", cfg.hourDig);
  prefs.putUChar("hS", cfg.hourDigSec);
  prefs.putUChar("sM", cfg.scrollMs);
  prefs.putBool("sI", cfg.showIp);
  prefs.putBool("bG", cfg.bdGreet);
  prefs.putUShort("bE", cfg.bdEvery);
  prefs.putUShort("bF", cfg.bdFrom);
  prefs.putUShort("bT", cfg.bdTo);
  prefs.putUChar("bA", cfg.bdAnim);
  prefs.putUInt("bdC", cfg.bdColor);
  prefs.putUChar("sC", cfg.startCorner);
  prefs.putBool("bC", cfg.byColumns);
  prefs.putBool("sp", cfg.serpentine);
  prefs.putUInt("ex", cfg.extrasMask);
  prefs.putUChar("hol", cfg.holRegion);
  prefs.putBool("holS", cfg.holScroll);
  prefs.putBytes("exC", exColors, sizeof(exColors));
  prefs.putBool("off", cfg.offline);
  prefs.putString("apN", cfg.apName);
  prefs.putString("apP2", cfg.apPass);
  prefs.putBool("aT", cfg.autoTime);
  prefs.putString("aU", cfg.adminUser);
  prefs.putString("aPw", cfg.adminPass);
  prefs.putUChar("tw", cfg.twenty);
  prefs.putUChar("qu", cfg.quarter);
  prefs.putBool("gen", cfg.genau);
  prefs.putBool("ny", cfg.nyShow);
  prefs.putString("mH", cfg.mqHost);
  prefs.putString("mU", cfg.mqUser);
  prefs.putString("mP", cfg.mqPass);
  prefs.putUShort("mO", cfg.mqPort);
  prefs.putString("mT", cfg.mqTopic);
  prefs.putBool("mA", cfg.mqHa);
  prefs.end();
}

// Änderungen gesammelt speichern (schont den Flash bei Schiebereglern und Automationen)
unsigned long cfgDirtyAt = 0;
void markDirty() { cfgDirtyAt = millis() | 1; }
void flushConfig() { if (cfgDirtyAt) { cfgDirtyAt = 0; saveConfig(); } }

void reboot(uint32_t waitMs) {
  flushConfig();
  delay(waitMs);
  esp_ota_mark_app_valid_cancel_rollback();   // gewollter Neustart ist kein Absturz
  ESP.restart();
}

// ---------------------------------------------------------------------------
// Laufzeit-Zustand
// ---------------------------------------------------------------------------
enum Mode { MODE_CLOCK, MODE_CONNECTING, MODE_SETUP_AP, MODE_UPDATE, MODE_TEST };
Mode mode = MODE_CONNECTING;

uint32_t target[NUM_LEDS];
uint32_t shown[NUM_LEDS];
bool     timeValid = false;
bool     everSynced = false;
bool     needRedraw = true;
int      lastMinute = -1;
long     lastTrigKey = -1;
uint32_t randomColor = 0;
uint8_t  testStep = 0;
unsigned long testTimer = 0;
uint8_t  updatePct = 0;
uint32_t ledMa = 0;                 // geschätzter LED-Strom
bool     apOpen = false;            // Einrichtungs-WLAN läuft (auch neben der Uhr)
bool     netReady = false;          // mDNS/OTA gestartet
volatile time_t lastNtp = 0;        // letzter Abgleich mit dem Zeitserver
bool     timerOn = false;           // Countdown
uint8_t  timerKind = 0;             // 0 = Kurzzeitwecker, 1 = Silvester
unsigned long countEnd = 0;
String   timerText;

void setupArduinoOTA();   // weiter unten definiert

// Woher die Uhrzeit stammt (Anzeige in der Web-Oberfläche)
const char* timeSource = "keine";

// WLAN-Überwachung (Ereignisse kommen aus einem anderen Task)
volatile bool     wifiGotIp = false;        // gerade (wieder) verbunden
volatile uint8_t  wifiLastReason = 0;       // Grund der letzten Trennung
uint32_t          wifiDropCount = 0;        // Anzahl Verbindungsabbrüche
unsigned long     wifiLostSince = 0;        // 0 = verbunden
unsigned long     wifiLastDrop = 0;

inline void requestRedraw() { needRedraw = true; }

// Aktuelle Ortszeit (ohne Wartezeit – behebt das kurze Aufblitzen von "WORDCLOCK")
bool nowTm(struct tm& t) {
  time_t n = time(nullptr);
  localtime_r(&n, &t);
  return t.tm_year > 120;
}

// ---------------------------------------------------------------------------
// LED-Zuordnung
// ---------------------------------------------------------------------------
uint16_t ledIndex(uint8_t row, uint8_t col) {
  uint8_t r = row, c = col;
  if (cfg.startCorner == 1 || cfg.startCorner == 3) c = GRID - 1 - c;
  if (cfg.startCorner == 2 || cfg.startCorner == 3) r = GRID - 1 - r;
  uint8_t major = cfg.byColumns ? c : r;
  uint8_t minor = cfg.byColumns ? r : c;
  if (cfg.serpentine && (major & 1)) minor = GRID - 1 - minor;
  return major * GRID + minor;
}

// ---------------------------------------------------------------------------
// Farben
// ---------------------------------------------------------------------------
inline uint8_t R(uint32_t c) { return (c >> 16) & 0xFF; }
inline uint8_t G(uint32_t c) { return (c >> 8) & 0xFF; }
inline uint8_t B(uint32_t c) { return c & 0xFF; }
inline uint32_t RGB(uint8_t r, uint8_t g, uint8_t b) { return ((uint32_t)r << 16) | ((uint32_t)g << 8) | b; }

uint32_t scaleColor(uint32_t c, uint8_t s) {
  return RGB((R(c) * s) / 255, (G(c) * s) / 255, (B(c) * s) / 255);
}
uint32_t blend(uint32_t a, uint32_t b, uint8_t t) {
  return RGB(R(a) + ((int)(R(b) - R(a)) * t) / 255,
             G(a) + ((int)(G(b) - G(a)) * t) / 255,
             B(a) + ((int)(B(b) - B(a)) * t) / 255);
}
uint32_t hsvColor(uint16_t hue, uint8_t sat = 255, uint8_t val = 255) {
  return Adafruit_NeoPixel::ColorHSV(hue, sat, val) & 0xFFFFFF;
}

// ---------------------------------------------------------------------------
// Bild aufbauen
// ---------------------------------------------------------------------------
void clearTarget(uint32_t bg) { for (int i = 0; i < NUM_LEDS; i++) target[i] = bg; }

void setWord(const Word& w, uint32_t color) {
  if (w.len == 0) return;
  for (uint8_t i = 0; i < w.len; i++) target[w.row * GRID + w.col + i] = color;
}

void setPx(int x, int y, uint32_t c) {
  if (x >= 0 && x < GRID && y >= 0 && y < GRID) target[y * GRID + x] = c;
}

bool inWindow(uint16_t from, uint16_t to, uint16_t now) {
  if (from == to) return true;                     // gleich = ganzer Tag
  if (from < to) return now >= from && now < to;
  return now >= from || now < to;                  // über Mitternacht
}

bool isNight(const struct tm& t) {
  if (!cfg.nightOn || cfg.nightFrom == cfg.nightTo) return false;
  return inWindow(cfg.nightFrom, cfg.nightTo, t.tm_hour * 60 + t.tm_min);
}

inline uint16_t mmdd(const struct tm& t) { return (t.tm_mon + 1) * 100 + t.tm_mday; }
inline uint32_t ymd(const struct tm& t)  { return (t.tm_year + 1900) * 10000UL + mmdd(t); }

// Tage seit 1970-01-01 (für Wochenabstände und Feiertage)
long daysFromCivil(int y, int m, int d) {
  y -= m <= 2;
  long era = (y >= 0 ? y : y - 399) / 400;
  long yoe = y - era * 400;
  long doy = (153L * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + doe - 719468;
}

void civilFromDays(long z, int& y, int& m, int& d) {
  z += 719468;
  long era = (z >= 0 ? z : z - 146096) / 146097;
  long doe = z - era * 146097;
  long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  long doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  long mp = (5 * doy + 2) / 153;
  d = doy - (153 * mp + 2) / 5 + 1;
  m = mp < 10 ? mp + 3 : mp - 9;
  y = yoe + era * 400 + (m <= 2);
}

bool leapYear(int y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; }
int  daysInMonth(int y, int m) { return m == 2 ? (leapYear(y) ? 29 : 28) : (m == 4 || m == 6 || m == 9 || m == 11) ? 30 : 31; }

// Jahrestag: Termine am 29.02. gelten in Nicht-Schaltjahren am 28.02.
bool yearlyMatch(uint16_t md, const struct tm& t) {
  if (md == mmdd(t)) return true;
  return md == 229 && mmdd(t) == 228 && !leapYear(t.tm_year + 1900);
}

long dayNumYmd(uint32_t v) { return daysFromCivil(v / 10000, (v / 100) % 100, v % 100); }

bool dayMatch(const Rule& r, const struct tm& t) {
  switch (r.kind) {
    case 0: return true;
    case 1: return r.mask & (1 << ((t.tm_wday + 6) % 7));
    case 2: return yearlyMatch(r.date % 10000, t);
    case 3: return r.date == ymd(t);
    case 4: {                                   // alle N Wochen ab Startdatum
      long diff = dayNumYmd(ymd(t)) - dayNumYmd(r.date);
      long n = r.mask ? r.mask : 1;
      return diff >= 0 && diff % (7 * n) == 0;
    }
    case 5:                                     // monatlich am Tag X, sonst am Monatsletzten
      return t.tm_mday == min<int>(r.date % 100, daysInMonth(t.tm_year + 1900, t.tm_mon + 1));
  }
  return false;
}

// Regel aktiv? Zeitfenster über Mitternacht (z. B. Di 18:00 – 08:00) gehören zum Starttag.
bool ruleActive(const Rule& r, const struct tm& t) {
  uint16_t now = t.tm_hour * 60 + t.tm_min;
  if (r.from == r.to) return dayMatch(r, t);                       // ganzer Tag
  if (r.from < r.to)  return now >= r.from && now < r.to && dayMatch(r, t);
  if (now >= r.from)  return dayMatch(r, t);                       // Abend des Starttags
  if (now < r.to) {                                                // Morgen danach
    struct tm y = t; y.tm_mday -= 1; y.tm_isdst = -1; mktime(&y);
    return dayMatch(r, y);
  }
  return false;
}

// --- Feiertage ---
long easterSunday(int y) {   // Gaußsche Osterformel (gregorianisch)
  int a = y % 19, b = y / 100, c = y % 100, d = b / 4, e = b % 4, f = (b + 8) / 25, g = (b - f + 1) / 3;
  int h = (19 * a + b - d - g + 15) % 30, i = c / 4, k = c % 4, l = (32 + 2 * e + 2 * i - h - k) % 7;
  int m = (a + 11 * h + 22 * l) / 451;
  return daysFromCivil(y, (h + l - 7 * m + 114) / 31, ((h + l - 7 * m + 114) % 31) + 1);
}

long holidayDay(const Holiday& h, int y) {
  if (h.type == 0) return daysFromCivil(y, h.a, h.b);
  if (h.type == 1) return easterSunday(y) + h.a;
  long d23 = daysFromCivil(y, 11, 23);              // Buß- und Bettag: Mittwoch vor dem 23.11.
  int back = ((int)((d23 + 4) % 7) - 3 + 7) % 7;
  return d23 - (back ? back : 7);
}

const char* holidayOn(int y, int m, int d, uint8_t region) {
  if (region == 0 || region >= NUM_REGIONS) return nullptr;
  long dn = daysFromCivil(y, m, d);
  for (auto& h : HOLIDAYS)
    if ((h.regions & RB(region)) && holidayDay(h, y) == dn) return h.name;
  return nullptr;
}

const char* holidayToday(const struct tm& t) {
  return holidayOn(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, cfg.holRegion);
}

String holidayGreeting(const char* n) {
  String s = n;
  if (s == "Neujahr") return "Frohes neues Jahr!";
  if (s.startsWith("Oster") || s == "Karfreitag") return "Frohe Ostern!";
  if (s.startsWith("Pfingst")) return "Frohe Pfingsten!";
  if (s.indexOf("Weihnacht") >= 0) return "Frohe Weihnachten!";
  return "Feiertag: " + s;
}

// Alle Teile eines Extra-Worts setzen (z. B. MÜLL + RAUS + BRINGEN)
void setExtra(uint8_t i, uint32_t c) {
  setWord(EXTRAS[i].w1, c); setWord(EXTRAS[i].w2, c); setWord(EXTRAS[i].w3, c);
}

uint32_t scheduledExtras(const struct tm& t) {
  uint32_t m = 0;
  uint16_t now = t.tm_hour * 60 + t.tm_min;
  (void)now;
  for (auto& w : wordRules)
    if (ruleActive(w.r, t)) m |= 1UL << w.word;
  uint32_t today = ymd(t);
  for (auto& v : vacs)  if (today >= v.from && today <= v.to) m |= 1UL << X_URLAUB;
  if (cfg.holRegion && holidayToday(t)) m |= 1UL << X_FEIERTAG;
  for (auto& b : bdays) if (yearlyMatch(b.mmdd, t)) m |= 1UL << X_GEBURTSTAG;
  return m;
}

void drawDigit(uint8_t d, int x0, int y0, uint32_t col) {
  for (uint8_t r = 0; r < 7; r++)
    for (uint8_t c = 0; c < 6; c++)
      if (DIGITS[d][r] & (0x20 >> c)) setPx(x0 + c, y0 + r, col);
}

void drawPair(uint8_t a, uint8_t b, uint32_t col, uint32_t bg) {   // zwei Zahlen übereinander
  clearTarget(bg);
  drawDigit(a / 10 % 10, 1, 0, col); drawDigit(a % 10, 9, 0, col);
  drawDigit(b / 10 % 10, 1, 9, col); drawDigit(b % 10, 9, 9, col);
}

void drawDigital(const struct tm& t, uint32_t col, uint32_t bg) {
  drawPair(t.tm_hour, t.tm_min, col, bg);
}

uint32_t extraColor(uint8_t i) { return exColors[i] ? exColors[i] : cfg.colExtra; }

// addMask: zusätzlich anzuzeigende Extra-Wörter (Vorschau), forceNight: Nachtansicht erzwingen
void buildClockEx(const struct tm& t, uint32_t addMask, bool forceNight) {
  bool night = forceNight || isNight(t);
  uint32_t col = night ? cfg.colTimeN : (cfg.rainbow == 1 ? randomColor : cfg.colTime);
  uint32_t bg  = night ? 0 : scaleColor(cfg.colBg, cfg.briBg);

  if (cfg.dispMode == 1 && !addMask) { drawDigital(t, col, bg); return; }   // Digitalanzeige dauerhaft

  clearTarget(bg);
  int m = t.tm_min;
  int step = m / 5, rest = m % 5;
  bool half4 = cfg.twenty == 1 && step == 4, quart3 = cfg.quarter == 1 && step == 3;
  int hour = t.tm_hour + (step >= 5 || half4 || quart3 ? 1 : 0);
  hour %= 12;

  if (cfg.showEsIst) { setWord(W_ES, col); setWord(W_IST, col); }
  if (cfg.genau && rest == 0) setWord(W_GENAU, col);

  switch (step) {
    case 1:  setWord(W_M_FUENF, col); setWord(W_NACH, col); break;
    case 2:  setWord(W_M_ZEHN, col);  setWord(W_NACH, col); break;
    case 3:  setWord(W_VIERTEL, col); if (!quart3) setWord(W_NACH, col); break;
    case 4:
      if (half4) { setWord(W_M_ZEHN, col); setWord(W_VOR, col); setWord(W_HALB, col); }
      else       { setWord(W_ZWANZIG, col); setWord(W_NACH, col); }
      break;
    case 5:  setWord(W_M_FUENF, col); setWord(W_VOR, col); setWord(W_HALB, col); break;
    case 6:  setWord(W_HALB, col); break;
    case 7:  setWord(W_M_FUENF, col); setWord(W_NACH, col); setWord(W_HALB, col); break;
    case 8:
      if (cfg.twenty == 1) { setWord(W_M_ZEHN, col); setWord(W_NACH, col); setWord(W_HALB, col); }
      else                 { setWord(W_ZWANZIG, col); setWord(W_VOR, col); }
      break;
    case 9:  setWord(W_VIERTEL, col); setWord(W_VOR, col); break;
    case 10: setWord(W_M_ZEHN, col);  setWord(W_VOR, col); break;
    case 11: setWord(W_M_FUENF, col); setWord(W_VOR, col); break;
  }

  if (step == 0) { setWord(hour == 1 ? W_EIN : W_HOUR[hour], col); setWord(W_UHR, col); }
  else           { setWord(W_HOUR[hour], col); }

  if (cfg.showMinutes && rest > 0) {
    setWord(W_PLUS, col);
    setWord(W_DIGIT[rest - 1], col);
    setWord(rest == 1 ? W_MINUTE : W_MINUTEN, col);
  }

  if (cfg.rainbow == 2 && !night)              // Regenbogen quer über die Uhrzeit
    for (int i = 0; i < NUM_LEDS; i++)
      if (target[i] != bg) target[i] = hsvColor((uint16_t)((i % GRID) * 3000 + (i / GRID) * 1500 + (t.tm_hour * 60 + m) * 400));

  uint32_t mask = cfg.extrasMask | scheduledExtras(t) | addMask;
  for (uint8_t i = 0; i < NUM_EXTRAS; i++) {
    if (mask & (1UL << i)) {
      setExtra(i, extraColor(i));
    }
  }
}

void buildClock(const struct tm& t) { buildClockEx(t, 0, false); }

void buildStatusScreen() {
  clearTarget(0);
  unsigned long ms = millis();
  if (mode == MODE_CONNECTING) {
    if ((ms / 500) % 2) setWord(EXTRAS[X_WLAN].w1, 0xFFB000);
  } else if (mode == MODE_SETUP_AP) {
    setWord(EXTRAS[X_WLAN].w1, 0xFF0000);
  } else if (mode == MODE_UPDATE) {
    setWord(EXTRAS[X_UPDATE].w1, 0x00A0FF);
    uint8_t n = (updatePct * GRID) / 100;
    for (uint8_t i = 0; i < n; i++) target[15 * GRID + i] = 0x00FF40;
  } else if (mode == MODE_CLOCK && !everSynced && cfg.offline) {
    // Offline ohne Uhrzeit: "ZEIT" + blinkendes "WLAN" = bitte Zeit per WLAN stellen
    setWord(W_ZEIT, 0xFF8000);
    if ((ms / 700) % 2) setWord(EXTRAS[X_WLAN].w1, 0x0080FF);
  } else if (mode == MODE_CLOCK && !everSynced && WiFi.status() != WL_CONNECTED) {
    if (apOpen || (ms / 500) % 2) setWord(EXTRAS[X_WLAN].w1, apOpen ? 0xFF0000 : 0xFFB000);
  } else if (mode == MODE_CLOCK && !everSynced) {
    setWord(EXTRAS[X_WORDCLOCK].w1, 0x0080FF);   // nur beim Start, bis die Zeit da ist
  }
}

void buildTest() {
  clearTarget(0);
  setWord(W_ES, 0xFFFFFF); setWord(W_IST, 0xFFFFFF);
  if (testStep == 0) {
    target[0] = 0xFF0000;
    target[GRID - 1] = 0x00FF00;
    target[(GRID - 1) * GRID] = 0x0000FF;
  } else {
    uint8_t h = (testStep - 1) % 12;
    setWord(h == 1 ? W_EIN : W_HOUR[h], 0xFFFFFF);
    setWord(W_UHR, 0xFFFFFF);
  }
}

// ---------------------------------------------------------------------------
// Laufschrift, Animationen, Digitalanzeige (Warteschlange)
// ---------------------------------------------------------------------------

std::vector<Play> playQueue;
bool playing = false;
Play cur;
unsigned long playStart = 0, lastStep = 0;
int scrollX = 0, textW = 0;
uint16_t passes = 0;
std::vector<uint8_t> glyphs;

void enqueue(uint8_t type, uint8_t anim, uint32_t color, uint16_t dur, const String& text = "", bool loud = false) {
  if (playQueue.size() >= 12) return;
  playQueue.push_back({ type, anim, color, dur, text, loud });
}

void startTimer(uint32_t ms, uint8_t kind, const String& text) {
  countEnd = millis() + ms; timerKind = kind; timerText = text; timerOn = true;
}

uint32_t timerLeft() {                         // verbleibende Sekunden, aufgerundet
  long ms = (long)(countEnd - millis());
  return ms > 0 ? (ms + 999) / 1000 : 0;
}

void stopPlay() { playQueue.clear(); playing = false; requestRedraw(); }

int findGlyph(uint32_t cp) {
  if (cp == 0x2764) cp = 0x2665;                   // ❤ -> ♥
  for (uint16_t i = 0; i < FONT_COUNT; i++) if (FONT_GLYPHS[i].cp == cp) return i;
  return -1;
}

void decodeText(const String& s) {
  glyphs.clear(); textW = 0;
  const uint8_t* p = (const uint8_t*)s.c_str();
  while (*p) {
    uint32_t cp;
    if (*p < 0x80) { cp = *p++; }
    else if ((*p & 0xE0) == 0xC0 && p[1]) { cp = ((p[0] & 0x1F) << 6) | (p[1] & 0x3F); p += 2; }
    else if ((*p & 0xF0) == 0xE0 && p[1] && p[2]) { cp = ((p[0] & 0x0F) << 12) | ((p[1] & 0x3F) << 6) | (p[2] & 0x3F); p += 3; }
    else if ((*p & 0xF8) == 0xF0 && p[1] && p[2] && p[3]) { cp = '?'; p += 4; }
    else { p++; continue; }
    int gi = findGlyph(cp);
    if (gi < 0) gi = findGlyph('?');
    glyphs.push_back(gi);
    textW += FONT_GLYPHS[gi].w + 1;
  }
}

void drawText(int x0, uint32_t col) {
  clearTarget(0);
  int x = x0;
  for (uint8_t gi : glyphs) {
    const Glyph& g = FONT_GLYPHS[gi];
    for (uint8_t c = 0; c < g.w; c++, x++) {
      if (x < 0 || x >= GRID) continue;
      uint16_t bits = pgm_read_word(&FONT_COLS[g.off + c]);
      uint32_t cc = col ? col : hsvColor((uint16_t)((x0 + x) * 2200 + millis() * 30));
      for (uint8_t y = 0; y < GRID; y++) if (bits & (1 << y)) target[y * GRID + x] = cc;
    }
    x++;
    if (x >= GRID) break;
  }
}

// --- Animationen -----------------------------------------------------------
uint8_t heat[NUM_LEDS + GRID];                 // Kaminfeuer: eine Glutzeile unter dem Bild
Particle parts[72];
Flake flakes[30];
float drops[GRID], dropV[GRID];
float rocketX, rocketY, rocketV, rocketTop;
bool  rocket = false;

void fadeTarget(uint8_t keep) {
  for (int i = 0; i < NUM_LEDS; i++) target[i] = scaleColor(target[i], keep);
}

float frand(float a, float b) { return a + (b - a) * (random(10000) / 10000.0f); }

void initAnim(uint8_t a) {
  clearTarget(0);
  for (auto& p : parts) p.life = 0;
  rocket = false;
  for (auto& f : flakes) { f.x = random(GRID); f.y = frand(-16, 15); f.v = frand(0.08f, 0.22f); }
  memset(heat, 0, sizeof(heat));
  for (int i = 0; i < GRID; i++) { drops[i] = frand(-20, 0); dropV[i] = frand(0.25f, 0.6f); }
  (void)a;
}

void animHeart(uint32_t t, uint32_t col) {
  if (!col) col = 0xFF1E3C;
  float ph = (t % 1100) / 1100.0f;
  float beat = expf(-powf((ph - 0.08f) / 0.06f, 2)) + 0.7f * expf(-powf((ph - 0.32f) / 0.06f, 2));
  if (beat > 1) beat = 1;
  float s = 0.62f + 0.20f * beat;
  uint8_t glow = 110 + 145 * beat;
  clearTarget(0);
  for (int y = 0; y < GRID; y++)
    for (int x = 0; x < GRID; x++) {
      float X = (x - 7.5f) / (6.4f * s), Y = (7.0f - y) / (6.4f * s) + 0.15f;
      float a = X * X + Y * Y - 1;
      if (a * a * a - X * X * Y * Y * Y <= 0) target[y * GRID + x] = scaleColor(col, glow);
    }
}

void animFireworks() {
  fadeTarget(185);
  if (!rocket && random(100) < 9) {
    rocket = true; rocketX = random(2, 14); rocketY = 15; rocketV = -frand(0.45f, 0.7f); rocketTop = frand(2, 7);
  }
  if (rocket) {
    rocketY += rocketV;
    setPx((int)rocketX, (int)rocketY, 0xFFA040);
    if (rocketY <= rocketTop) {
      rocket = false;
      uint32_t c = hsvColor(random(65536));
      int spawned = 0;
      for (auto& p : parts) {
        if (p.life > 0) continue;
        float ang = spawned * 6.2832f / 24 + frand(-0.1f, 0.1f), sp = frand(0.2f, 0.55f);
        p = { rocketX, rocketY, cosf(ang) * sp, sinf(ang) * sp, c, (int16_t)random(22, 34) };
        if (++spawned >= 24) break;
      }
    }
  }
  for (auto& p : parts) {
    if (p.life <= 0) continue;
    p.vy += 0.018f; p.vx *= 0.96f; p.vy *= 0.96f;
    p.x += p.vx; p.y += p.vy; p.life--;
    setPx((int)(p.x + 0.5f), (int)(p.y + 0.5f), scaleColor(p.c, min(255, p.life * 10)));
  }
}

void animSnow(uint32_t col) {
  if (!col) col = 0xFFFFFF;
  clearTarget(0);
  for (auto& f : flakes) {
    f.y += f.v;
    if (random(100) < 8) f.x += random(3) - 1;
    if (f.y > 16) { f.y = frand(-4, 0); f.x = random(GRID); f.v = frand(0.08f, 0.22f); }
    setPx(((int)f.x + GRID) % GRID, (int)f.y, scaleColor(col, 90 + (uint8_t)(f.v * 700)));
  }
}

void animRainbow(uint32_t t) {
  for (int y = 0; y < GRID; y++)
    for (int x = 0; x < GRID; x++)
      target[y * GRID + x] = hsvColor((uint16_t)(x * 2600 + y * 1300 + t * 25));
}

void animConfetti() {
  fadeTarget(215);
  for (int i = 0; i < 3; i++) target[random(NUM_LEDS)] = hsvColor(random(65536), 200);
}

void animMatrix(uint32_t col) {
  if (!col) col = 0x00FF40;
  fadeTarget(200);
  for (int x = 0; x < GRID; x++) {
    drops[x] += dropV[x];
    if (drops[x] > 22) { drops[x] = frand(-10, 0); dropV[x] = frand(0.25f, 0.6f); }
    int y = (int)drops[x];
    setPx(x, y, blend(col, 0xFFFFFF, 150));
    if (y - 1 >= 0 && y - 1 < GRID && R(target[(y - 1) * GRID + x]) + G(target[(y - 1) * GRID + x]) < 40)
      setPx(x, y - 1, col);
  }
}

// Bilder 16x16: Buchstabe -> Farbe
const char* const TREE[GRID] = {
  ".......**.......", ".......**.......", ".......gg.......", "......gggg......",
  ".....gogggg.....", "....ggggggbg....", "......gggg......", ".....ggggog.....",
  "....gbgggggg....", "...ggggggoggg...", ".....gggggg.....", "....goggggbg....",
  "...ggggggggggg..", "..gggbggggoggg..", ".......nn.......", ".......nn......." };
const char* const CAKE[GRID] = {
  "................", "....f..f..f.....", "....f..f..f.....", "....w..w..w.....",
  "....w..w..w.....", "....w..w..w.....", "...pppppppppp...", "...pppppppppp...",
  "...wpwwpwwpww...", "...nnnnnnnnnn...", ".pppppppppppppp.", ".pppppppppppppp.",
  ".wwpwwpwwpwwpww.", ".nnnnnnnnnnnnnn.", ".nnnnnnnnnnnnnn.", "cccccccccccccccc" };

void drawArt(const char* const* art, uint32_t t) {
  clearTarget(0);
  for (int y = 0; y < GRID; y++)
    for (int x = 0; x < GRID; x++) {
      uint32_t tw = (t / 250 + x * 7 + y * 13) % 4;     // versetztes Funkeln
      uint32_t c = 0;
      switch (art[y][x]) {
        case '*': c = (t / 400) % 2 ? 0xFFE060 : 0xFFB000; break;
        case 'g': c = 0x007010; break;
        case 'n': c = 0x703008; break;
        case 'o': c = tw < 2 ? 0xFF2010 : 0x500800; break;
        case 'b': c = tw < 2 ? 0x2060FF : 0x081850; break;
        case 'p': c = 0xFF3C90; break;
        case 'w': c = 0xD0D0D0; break;
        case 'c': c = 0x404048; break;
        case 'f': c = tw == 0 ? 0xFF6000 : 0xFFB020; break;
      }
      target[y * GRID + x] = c;
    }
}

void animTree(uint32_t t) { drawArt(TREE, t); }
void animCake(uint32_t t) { drawArt(CAKE, t); }

void animFire() {
  static uint8_t div = 0;
  if (++div % 2) return;                       // ~16 Bilder/s wirkt ruhiger
  static uint8_t src[GRID];                    // Glutnester, die langsam wandern: ergibt einzelne Zungen
  for (int x = 0; x < GRID; x++) {
    if (random(100) < 18) src[x] = random(100) < 45 ? random(225, 256) : random(60, 170);
    heat[NUM_LEDS + x] = src[x];
  }
  for (int y = 0; y < GRID; y++)
    for (int x = 0; x < GRID; x++) {
      int below = (y + 1) * GRID, l = x ? x - 1 : 0, r = x < GRID - 1 ? x + 1 : x;
      int h = (heat[below + l] + 4 * heat[below + x] + heat[below + r]) / 6 - random(2, 30);
      heat[y * GRID + x] = h < 0 ? 0 : h;
      h = heat[y * GRID + x];
      target[y * GRID + x] = RGB(min(255, h * 2), h > 90 ? min(190, (h - 90) * 3 / 2) : 0, h > 215 ? (h - 215) * 2 : 0);
    }
}

void animPlasma(uint32_t t) {
  float k = t / 900.0f;
  for (int y = 0; y < GRID; y++)
    for (int x = 0; x < GRID; x++) {
      float v = sinf(x * 0.45f + k) + sinf(y * 0.38f - k * 1.3f) + sinf((x + y) * 0.27f + k * 0.7f);
      target[y * GRID + x] = hsvColor((uint16_t)(int)(v * 9000 + t * 6));
    }
}

void animStars(uint32_t col) {
  if (!col) col = 0xFFF0D0;
  for (int i = 0; i < NUM_LEDS; i++) target[i] = scaleColor(target[i], 244);
  if (random(100) < 35) target[random(NUM_LEDS)] = scaleColor(col, random(90, 256));
}

void startNextPlay() {
  cur = playQueue.front();
  playQueue.erase(playQueue.begin());
  playing = true;
  playStart = lastStep = millis();
  if (cur.type == P_TEXT) { decodeText(cur.text); scrollX = GRID; passes = 0; }
  else if (cur.type == P_ANIM) initAnim(cur.anim);
}

// liefert false, wenn der aktuelle Eintrag fertig ist
bool stepPlay() {
  unsigned long now = millis();
  uint32_t t = now - playStart;
  if (cur.type == P_TEXT) {
    if (now - lastStep >= cfg.scrollMs) {
      lastStep = now;
      if (--scrollX < -textW) {
        if (++passes >= max<uint16_t>(1, cur.dur)) return false;
        scrollX = GRID;
      }
    }
    drawText(scrollX, cur.color);
    return true;
  }
  if (t > (uint32_t)max<uint16_t>(1, cur.dur) * 1000UL) return false;
  if (cur.type == P_PREVIEW) {               // Vorschau: Uhr mit Test-Wörtern / Nachtansicht
    if (now - lastStep < 200) return true;
    lastStep = now;
    struct tm tm;
    if (nowTm(tm)) buildClockEx(tm, cur.color, cur.anim & 1);
    else {
      clearTarget(0);
      for (uint8_t i = 0; i < NUM_EXTRAS; i++)
        if (cur.color & (1UL << i)) setExtra(i, extraColor(i));
    }
    return true;
  }
  if (cur.type == P_FLASH) {                 // Wecker abgelaufen: Rahmen und ALARM blinken
    clearTarget(0);
    uint32_t c = cur.color ? cur.color : 0xFF2000;
    if ((t / 400) % 2 == 0) {
      setWord(EXTRAS[X_ALARM].w1, c);
      for (int i = 0; i < GRID; i++) { setPx(0, i, c); setPx(15, i, c); setPx(i, 15, c); setPx(i, 0, c); }
    }
    return true;
  }
  if (cur.type == P_DIGI) {
    struct tm tm;
    if (!nowTm(tm)) return false;
    drawDigital(tm, cur.color ? cur.color : cfg.colTime, 0);
    return true;
  }
  if (now - lastStep < 30) return true;   // Animationen mit ~33 Bildern/s
  lastStep = now;
  switch (cur.anim) {
    case 0: animHeart(t, cur.color); break;
    case 1: animFireworks(); break;
    case 2: animSnow(cur.color); break;
    case 3: animRainbow(t); break;
    case 4: animConfetti(); break;
    case 5: animMatrix(cur.color); break;
    case 6: animTree(t); break;
    case 7: animFire(); break;
    case 8: animPlasma(t); break;
    case 9: animStars(cur.color); break;
    case 10: animCake(t); break;
    default: return false;
  }
  return true;
}

// Zeitgesteuerte Ereignisse – einmal pro Minute prüfen
void minuteTriggers(const struct tm& t) {
  if (cfg.nyShow && mmdd(t) == 1231 && t.tm_hour == 23 && t.tm_min == 59) {   // läuft auch in der Nachtruhe
    stopPlay();
    startTimer((60 - t.tm_sec) * 1000UL, 1, String(t.tm_year + 1901));
    return;
  }
  if (cfg.quietNight && isNight(t)) return;
  uint16_t now = t.tm_hour * 60 + t.tm_min;

  if (cfg.hourDig && cfg.dispMode == 0 && t.tm_min == 0)
    enqueue(P_DIGI, 0, 0, cfg.hourDigSec);

  if (cfg.bdGreet && inWindow(cfg.bdFrom, cfg.bdTo, now) &&
      ((now - cfg.bdFrom + 1440) % 1440) % max<uint16_t>(1, cfg.bdEvery) == 0) {
    for (auto& b : bdays) {
      if (!yearlyMatch(b.mmdd, t)) continue;
      if (cfg.bdAnim < NUM_ANIMS) enqueue(P_ANIM, cfg.bdAnim, 0, 6);
      String txt;
      int age = b.year ? (t.tm_year + 1900 - b.year) : 0;
      if (age > 0 && age < 130) txt = "Alles Gute zum " + String(age) + ". Geburtstag, " + b.name + "!";
      else txt = "Alles Gute zum Geburtstag, " + b.name + "!";
      enqueue(P_TEXT, 0, cfg.bdColor, 1, txt);
    }
  }

  if (cfg.holRegion && cfg.holScroll && t.tm_min == 0 && t.tm_hour >= 9 && t.tm_hour <= 20) {
    const char* h = holidayToday(t);
    if (h) enqueue(P_TEXT, 0, extraColor(X_FEIERTAG), 1, holidayGreeting(h));
  }

  for (auto& s : shows) {
    if (!ruleActive(s.r, t)) continue;
    uint16_t el = (now - s.r.from + 1440) % 1440;
    bool fire = s.every ? (el % s.every == 0) : (now == s.r.from);
    if (fire) enqueue(s.type ? P_ANIM : P_TEXT, s.anim, s.color, s.dur, s.text);
  }
}

// ---------------------------------------------------------------------------
// Ausgabe an die LEDs
// ---------------------------------------------------------------------------
uint8_t currentBrightness() {
  if (!cfg.power) return 0;
  if (mode != MODE_CLOCK) return 60;
  if ((playing && cur.loud) || (timerOn && !playing)) return cfg.briDay;   // Wecker und Silvester immer gut lesbar
  if (playing && cur.type == P_PREVIEW && (cur.anim & 1)) return cfg.briNight;   // Test Nachtansicht
  struct tm t;
  if (nowTm(t) && isNight(t)) return cfg.briNight;
  return cfg.briDay;
}

void render() {
  static unsigned long lastFrame = 0;
  unsigned long now = millis();
  if (now - lastFrame < 20) return;
  lastFrame = now;

  uint8_t speed = (cfg.smooth && !playing) ? 24 : 255;
  bool changed = false;
  for (int i = 0; i < NUM_LEDS; i++) {
    if (shown[i] != target[i]) {
      uint32_t n = blend(shown[i], target[i], speed);
      if (n == shown[i]) n = target[i];
      shown[i] = n;
      changed = true;
    }
  }

  uint8_t bri = currentBrightness();
  static uint8_t lastBri = 0;
  static uint32_t lastMap = 0;
  static unsigned long lastShow = 0;
  uint32_t mapKey = cfg.startCorner | (cfg.byColumns << 2) | (cfg.serpentine << 3);
  if (!changed && bri == lastBri && mapKey == lastMap && now - lastShow < 1000) return;
  lastBri = bri; lastMap = mapKey; lastShow = now;

  uint32_t sum = 0;
  for (int i = 0; i < NUM_LEDS; i++) sum += R(shown[i]) + G(shown[i]) + B(shown[i]);
  uint32_t estMa = (sum * bri / 255) * 20 / 255 + NUM_LEDS;
  ledMa = min<uint32_t>(estMa, MAX_CURRENT_MA);
  if (estMa > MAX_CURRENT_MA) bri = (uint32_t)bri * (MAX_CURRENT_MA - NUM_LEDS) / (estMa - NUM_LEDS);

  for (uint8_t r = 0; r < GRID; r++)
    for (uint8_t c = 0; c < GRID; c++) {
      uint32_t col = scaleColor(shown[r * GRID + c], bri);
      strip.setPixelColor(ledIndex(r, c), R(col), G(col), B(col));
    }
  strip.show();
}

// ---------------------------------------------------------------------------
// Web-Oberfläche
// ---------------------------------------------------------------------------




// ---------------------------------------------------------------------------
// Web-Server
// ---------------------------------------------------------------------------
String jsonEscape(const String& s) {
  String o; o.reserve(s.length() + 8);
  for (size_t i = 0; i < s.length(); i++) {
    char c = s[i];
    if (c == '"' || c == '\\') { o += '\\'; o += c; }
    else if (c == '\n') o += "\\n";
    else if ((uint8_t)c < 0x20) o += ' ';
    else o += c;
  }
  return o;
}

uint32_t parseColorArg(const String& s, uint32_t def) {
  if (!s.length()) return def;
  String h = s; if (h[0] == '#') h = h.substring(1);
  return strtoul(h.c_str(), nullptr, 16);
}

// Farbe in /api/set: Dezimalzahl, "#RRGGBB" oder "0xRRGGBB"
uint32_t parseColorAny(const String& s) {
  if (s.startsWith("#")) return strtoul(s.c_str() + 1, nullptr, 16) & 0xFFFFFF;
  if (s.startsWith("0x") || s.startsWith("0X")) return strtoul(s.c_str() + 2, nullptr, 16) & 0xFFFFFF;
  return strtoul(s.c_str(), nullptr, 10) & 0xFFFFFF;
}

String htmlEscape(String s) {
  s.replace("&", "&amp;"); s.replace("<", "&lt;"); s.replace(">", "&gt;"); s.replace("\"", "&quot;"); s.replace("'", "&#39;");
  return s;
}

void handleConfig() {
  String j; j.reserve(4000 + rawWr.length() + rawVac.length() + rawBd.length() + rawSh.length());
  j = "{\"version\":\"" FW_VERSION "\",\"cfg\":{";
  auto add = [&](const char* k, long v) { j += "\""; j += k; j += "\":"; j += String(v); j += ","; };
  add("colTime", cfg.colTime); add("colBg", cfg.colBg); add("colExtra", cfg.colExtra); add("colTimeN", cfg.colTimeN);
  add("briDay", cfg.briDay); add("briBg", cfg.briBg); add("briNight", cfg.briNight);
  add("nightOn", cfg.nightOn); add("nightFrom", cfg.nightFrom); add("nightTo", cfg.nightTo); add("quietNight", cfg.quietNight);
  add("showEsIst", cfg.showEsIst); add("showMinutes", cfg.showMinutes); add("smooth", cfg.smooth);
  add("rainbow", cfg.rainbow); add("power", cfg.power); add("dispMode", cfg.dispMode);
  add("hourDig", cfg.hourDig); add("hourDigSec", cfg.hourDigSec); add("scrollMs", cfg.scrollMs); add("showIp", cfg.showIp);
  add("bdGreet", cfg.bdGreet); add("bdEvery", cfg.bdEvery); add("bdFrom", cfg.bdFrom); add("bdTo", cfg.bdTo);
  add("bdAnim", cfg.bdAnim); add("bdColor", cfg.bdColor);
  add("startCorner", cfg.startCorner); add("byColumns", cfg.byColumns); add("serpentine", cfg.serpentine);
  add("extrasMask", cfg.extrasMask);
  add("twenty", cfg.twenty); add("quarter", cfg.quarter); add("genau", cfg.genau); add("nyShow", cfg.nyShow);
  add("mqPort", cfg.mqPort); add("mqHa", cfg.mqHa); add("mqHasPass", cfg.mqPass.length() > 0);
  j += "\"mqHost\":\"" + jsonEscape(cfg.mqHost) + "\",\"mqUser\":\"" + jsonEscape(cfg.mqUser) + "\",\"mqTopic\":\"" + jsonEscape(cfg.mqTopic) + "\",";
  j += "\"exColors\":[";
  for (uint8_t i = 0; i < NUM_EXTRAS; i++) { if (i) j += ","; j += String(exColors[i]); }
  j += "],";
  add("holRegion", cfg.holRegion); add("holScroll", cfg.holScroll);
  add("authOn", cfg.adminPass.length() > 0);
  j += "\"adminUser\":\"" + jsonEscape(cfg.adminUser) + "\",";
  add("offline", cfg.offline); add("autoTime", cfg.autoTime); add("apHasPass", cfg.apPass.length() > 0);
  j += "\"apName\":\"" + jsonEscape(cfg.apName) + "\",";
  j += "\"ntp\":\"" + jsonEscape(cfg.ntp) + "\",\"tz\":\"" + jsonEscape(cfg.tz) + "\"},\"layout\":[";
  for (uint8_t r = 0; r < GRID; r++) { if (r) j += ","; j += "\"" + String(LAYOUT[r]) + "\""; }
  j += "],\"extras\":[";
  for (uint8_t i = 0; i < NUM_EXTRAS; i++) { if (i) j += ","; j += "\"" + String(EXTRAS[i].name) + "\""; }
  j += "],\"anims\":[";
  for (uint8_t i = 0; i < NUM_ANIMS; i++) { if (i) j += ","; j += "\"" + String(ANIM_NAMES[i]) + "\""; }
  j += "],\"regions\":[";
  for (uint8_t i = 0; i < NUM_REGIONS; i++) { if (i) j += ","; j += "\"" + String(REGIONS[i]) + "\""; }
  j += "],\"lists\":{\"wr\":\"" + jsonEscape(rawWr) + "\",\"vac\":\"" + jsonEscape(rawVac) +
       "\",\"bd\":\"" + jsonEscape(rawBd) + "\",\"sh\":\"" + jsonEscape(rawSh) + "\"}}";
  server.send(200, "application/json", j);
}

void applyTime() {
  if (cfg.offline) { setenv("TZ", cfg.tz.c_str(), 1); tzset(); return; }   // nur Zeitzone, kein Internet
  configTzTime(cfg.tz.c_str(), cfg.ntp.c_str(), "pool.ntp.org");
}

// Uhrzeit von außen setzen: ?epoch=<Unix-Sekunden UTC>  oder  ?y=&mo=&d=&h=&mi=&s= (Ortszeit)
void handleSetTime() {
  time_t e;
  if (server.hasArg("epoch")) {
    e = (time_t)strtoll(server.arg("epoch").c_str(), nullptr, 10);
    timeSource = server.hasArg("src") ? "vom Gerät" : "per Befehl";
  } else {
    struct tm t = {};
    t.tm_year = server.arg("y").toInt() - 1900; t.tm_mon = server.arg("mo").toInt() - 1;
    t.tm_mday = server.arg("d").toInt(); t.tm_hour = server.arg("h").toInt();
    t.tm_min = server.arg("mi").toInt(); t.tm_sec = server.arg("s").toInt();
    t.tm_isdst = -1;                       // Sommer-/Winterzeit selbst bestimmen
    e = mktime(&t);
    timeSource = "manuell";
  }
  if (e < 1700000000) { server.send(400, "text/plain", "Ungültige Zeit"); return; }
  struct timeval tv = { e, 0 };
  settimeofday(&tv, nullptr);
  lastTrigKey = -1;                        // kein Nachholen verpasster Ereignisse
  requestRedraw();
  server.send(200, "text/plain", "OK");
}

bool mqttRestart = false;

// Eine Einstellung setzen (Web und MQTT). Rückgabe: Fehlertext, leer = in Ordnung
String applySetting(const String& k, String v) {
  long n = v.toInt();
  if      (k == "colTime")    cfg.colTime = parseColorAny(v);
  else if (k == "colBg")      cfg.colBg = parseColorAny(v);
  else if (k == "colExtra")   cfg.colExtra = parseColorAny(v);
  else if (k == "colTimeN")   cfg.colTimeN = parseColorAny(v);
  else if (k == "briDay")     cfg.briDay = constrain(n, 1, 255);
  else if (k == "briBg")      cfg.briBg = constrain(n, 0, 255);
  else if (k == "briNight")   cfg.briNight = constrain(n, 0, 255);
  else if (k == "nightOn")    cfg.nightOn = n;
  else if (k == "nightFrom")  cfg.nightFrom = constrain(n, 0, 1439);
  else if (k == "nightTo")    cfg.nightTo = constrain(n, 0, 1439);
  else if (k == "quietNight") cfg.quietNight = n;
  else if (k == "showEsIst")  cfg.showEsIst = n;
  else if (k == "showMinutes")cfg.showMinutes = n;
  else if (k == "smooth")     cfg.smooth = n;
  else if (k == "rainbow")    cfg.rainbow = constrain(n, 0, 2);
  else if (k == "power")      cfg.power = n;
  else if (k == "dispMode")   cfg.dispMode = constrain(n, 0, 1);
  else if (k == "hourDig")    cfg.hourDig = n;
  else if (k == "hourDigSec") cfg.hourDigSec = constrain(n, 3, 60);
  else if (k == "scrollMs")   cfg.scrollMs = constrain(n, 20, 250);
  else if (k == "showIp")     cfg.showIp = n;
  else if (k == "bdGreet")    cfg.bdGreet = n;
  else if (k == "bdEvery")    cfg.bdEvery = constrain(n, 1, 1440);
  else if (k == "bdFrom")     cfg.bdFrom = constrain(n, 0, 1439);
  else if (k == "bdTo")       cfg.bdTo = constrain(n, 0, 1439);
  else if (k == "bdAnim")     cfg.bdAnim = constrain(n, 0, 255);
  else if (k == "bdColor")    cfg.bdColor = parseColorAny(v);
  else if (k == "startCorner")cfg.startCorner = constrain(n, 0, 3);
  else if (k == "byColumns")  cfg.byColumns = n;
  else if (k == "serpentine") cfg.serpentine = n;
  else if (k == "ntp")        { cfg.ntp = v; applyTime(); }
  else if (k == "tz")         { cfg.tz = v;  applyTime(); }
  else if (k == "autoTime")   cfg.autoTime = n;
  else if (k == "holRegion")  cfg.holRegion = constrain(n, 0, NUM_REGIONS - 1);
  else if (k == "holScroll")  cfg.holScroll = n;
  else if (k == "apName")     { v.trim(); if (v.length() >= 1 && v.length() <= 32) cfg.apName = v; }
  else if (k == "apPass")     { if (v.length() && (v.length() < 8 || v.length() > 63)) return "Passwort: leer oder 8 bis 63 Zeichen"; cfg.apPass = v; }
  else if (k == "extrasMask") cfg.extrasMask = (uint32_t)n & ((1UL << NUM_EXTRAS) - 1);
  else if (k == "exColors") {                       // 17 Dezimalzahlen, mit Komma getrennt (Sicherung einspielen)
    int pos = 0;
    for (uint8_t i = 0; i < NUM_EXTRAS && pos >= 0; i++) {
      exColors[i] = strtoul(v.c_str() + pos, nullptr, 10) & 0xFFFFFF;
      int c = v.indexOf(',', pos); pos = c < 0 ? -1 : c + 1;
    }
  }
  else if (k == "twenty")     cfg.twenty = constrain(n, 0, 1);
  else if (k == "quarter")    cfg.quarter = constrain(n, 0, 1);
  else if (k == "genau")      cfg.genau = n;
  else if (k == "nyShow")     cfg.nyShow = n;
  else if (k == "mqHost")     { v.trim(); cfg.mqHost = v; mqttRestart = true; }
  else if (k == "mqUser")     { cfg.mqUser = v; mqttRestart = true; }
  else if (k == "mqPass")     { cfg.mqPass = v; mqttRestart = true; }
  else if (k == "mqPort")     { cfg.mqPort = constrain(n, 1, 65535); mqttRestart = true; }
  else if (k == "mqTopic")    { v.trim(); while (v.endsWith("/")) v.remove(v.length() - 1);
                                if (!v.length() || v.length() > 40 || v.indexOf('#') >= 0 || v.indexOf('+') >= 0) return "Ungültiges MQTT-Thema";
                                cfg.mqTopic = v; mqttRestart = true; }
  else if (k == "mqHa")       { cfg.mqHa = n; mqttRestart = true; }
  else return "Unbekannte Einstellung: " + k;
  markDirty();
  requestRedraw();
  return "";
}

void handleSet() {
  String err; int ok = 0;
  for (int i = 0; i < server.args(); i++) {
    if (server.argName(i) == "plain") continue;
    String e = applySetting(server.argName(i), server.arg(i));
    if (e.length()) { if (!err.length()) err = e; } else ok++;
  }
  if (err.length()) server.send(400, "text/plain; charset=utf-8", err + (ok ? " (übrige Werte übernommen)" : ""));
  else server.send(200, "text/plain", "OK");
}

void handleList() {
  String k = server.arg("k"), body = server.arg("plain");
  String* raw = k == "wr" ? &rawWr : k == "vac" ? &rawVac : k == "bd" ? &rawBd : k == "sh" ? &rawSh : nullptr;
  if (!raw) { server.send(400, "text/plain", "Unbekannte Liste"); return; }
  if (body.length() > MAX_LIST) { server.send(413, "text/plain", "Liste zu lang"); return; }
  if (!writeList(k.c_str(), body)) { server.send(507, "text/plain", "Speichern fehlgeschlagen - Speicher voll?"); return; }
  *raw = body;
  parseLists();
  requestRedraw();
  server.send(200, "text/plain", "OK");
}

const char* bootReason() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON:  return "Strom eingeschaltet";
    case ESP_RST_SW:       return "Neustart (gewollt)";
    case ESP_RST_PANIC:    return "Absturz";
    case ESP_RST_INT_WDT: case ESP_RST_TASK_WDT: case ESP_RST_WDT: return "Programm hing (Watchdog)";
    case ESP_RST_BROWNOUT: return "Unterspannung - Netzteil prüfen";
    default:               return "sonstiger";
  }
}

const char* mqttState();   // weiter unten definiert

void handleState() {
  struct tm t;
  String ts = "";
  if (nowTm(t)) { char b[32]; strftime(b, sizeof(b), "%d.%m.%Y %H:%M:%S", &t); ts = b; }
  String j; j.reserve(1900);
  j = "{\"time\":\"" + ts + "\",\"px\":\"";
  bool on = currentBrightness() > 0;
  char h[8];
  for (int i = 0; i < NUM_LEDS; i++) {
    snprintf(h, sizeof(h), "%06lX", (unsigned long)(on ? target[i] : 0));
    j += h;
  }
  const char* m = mode == MODE_CLOCK ? (playing ? "Laufschrift/Animation" : "Uhr") : mode == MODE_SETUP_AP ? "Einrichtung" :
                  mode == MODE_TEST ? "Testbild" : mode == MODE_UPDATE ? "Update" : "Verbinde";
  bool ap = mode == MODE_SETUP_AP || cfg.offline;
  if (cfg.offline) j += "\",\"ssid\":\"" + jsonEscape(cfg.apName) + " (eigenes WLAN, " + String(WiFi.softAPgetStationNum()) + " Geräte)\",\"rssi\":0";
  else j += "\",\"ssid\":\"" + jsonEscape(WiFi.SSID()) + "\",\"rssi\":" + String(WiFi.RSSI());
  j += ",\"ip\":\"" + (ap ? WiFi.softAPIP().toString() : WiFi.localIP().toString()) + "\"";
  j += ",\"offline\":" + String(cfg.offline);
  j += ",\"epoch\":" + String((long)(t.tm_year > 120 ? time(nullptr) : 0));
  j += ",\"tsrc\":\"" + String(timeSource) + "\"";
  j += ",\"mode\":\"" + String(m) + "\"";
  j += ",\"up\":" + String(millis() / 1000);
  j += ",\"heap\":" + String(ESP.getFreeHeap());
  j += ",\"ma\":" + String(ledMa);
  j += ",\"ntpAgo\":" + String(lastNtp ? (long)((time(nullptr) - lastNtp) / 60) : -1L);
  j += ",\"boot\":\"" + String(bootReason()) + "\"";
  j += ",\"ap\":" + String(apOpen ? 1 : 0);
  j += ",\"mqtt\":\"" + String(mqttState()) + "\"";
  j += ",\"timer\":" + String(timerOn ? (long)timerLeft() : 0L);
  String what = "";
  if (mode == MODE_TEST) what = "LED-Testbild";
  else if (timerOn && !playing) {
    char b[24]; snprintf(b, sizeof(b), "Timer %02u:%02u", (unsigned)(timerLeft() / 60), (unsigned)(timerLeft() % 60)); what = b;
  }
  else if (playing) {
    if (cur.type == P_TEXT) what = "Laufschrift „" + cur.text + "“";
    else if (cur.type == P_ANIM) what = String("Animation ") + (cur.anim < NUM_ANIMS ? ANIM_NAMES[cur.anim] : "");
    else if (cur.type == P_DIGI) what = "Digitalanzeige";
    else if (cur.type == P_FLASH) what = "Timer abgelaufen";
    else what = (cur.anim & 1) ? "Vorschau Nachtansicht" : "Vorschau Extra-Wörter";
  }
  if (what.length() && playQueue.size()) what += " (+" + String(playQueue.size()) + " danach)";
  j += ",\"busy\":" + String(what.length() ? 1 : 0) + ",\"what\":\"" + jsonEscape(what) + "\"";
  j += ",\"drops\":" + String(wifiDropCount);
  j += ",\"reason\":" + String(wifiLastReason);
  j += ",\"dropAgo\":" + String(wifiLastDrop ? (long)((millis() - wifiLastDrop) / 60000UL) : -1L);
  j += "}";
  server.send(200, "application/json", j);
}

String normWord(String s) { s.replace(" ", ""); s.replace("ä", "Ä"); s.replace("ö", "Ö"); s.replace("ü", "Ü"); s.toUpperCase(); return s; }

int findExtra(const String& name) {
  String q = normWord(name);
  if (!q.length()) return -1;
  for (uint8_t i = 0; i < NUM_EXTRAS; i++) if (q == normWord(EXTRAS[i].name)) return i;
  for (uint8_t i = 0; i < NUM_EXTRAS; i++) if (q.length() >= 4 && normWord(EXTRAS[i].name).startsWith(q)) return i;
  return -1;
}

void handleExtra() {
  int i = server.hasArg("i") ? server.arg("i").toInt() : findExtra(server.arg("n"));
  if (i < 0 || i >= NUM_EXTRAS) { server.send(400, "text/plain", "Unbekanntes Wort"); return; }
  if (server.hasArg("color")) exColors[i] = parseColorArg(server.arg("color"), 0) & 0xFFFFFF;   // 0 = Standardfarbe
  if (server.hasArg("on")) {
    if (server.arg("on").toInt()) cfg.extrasMask |= (1UL << i); else cfg.extrasMask &= ~(1UL << i);
  }
  markDirty(); requestRedraw();
  server.send(200, "text/plain", "OK");
}

void handleScan() {
  int n = WiFi.scanNetworks();
  String j = "[";
  for (int i = 0; i < n; i++) {
    if (WiFi.SSID(i).length() == 0) continue;
    if (j.length() > 1) j += ",";
    j += "{\"s\":\"" + jsonEscape(WiFi.SSID(i)) + "\",\"r\":" + String(WiFi.RSSI(i)) + "}";
  }
  j += "]";
  WiFi.scanDelete();
  server.send(200, "application/json", j);
}

void handleWifiSave() {
  String s = server.arg("m"); s.trim();
  if (s.length() == 0) s = server.arg("s");
  if (s.length() == 0) { server.send(400, "text/plain", "Kein WLAN angegeben"); return; }
  cfg.ssid = s; cfg.pass = server.arg("p");
  cfg.offline = false;                     // Heimnetz eingerichtet -> Offline-Modus aus
  saveConfig();
  server.send(200, "text/html; charset=utf-8",
    "<meta charset='utf-8'><body style='font:18px system-ui;padding:30px'>Gespeichert. Die Uhr verbindet sich jetzt mit <b>" + htmlEscape(s) +
    "</b> und zeigt danach ihre IP-Adresse als Laufschrift.<br><br>Erreichbar unter <b>http://wordclock.local</b></body>");
  reboot(1500);
}

void handlePlayLine() {   // Test eines Zeitplan-Eintrags aus der Web-Oberfläche
  String f[11];
  if (splitFields(server.arg("plain"), f, 11) < 11) { server.send(400, "text/plain", "Ungültig"); return; }
  uint8_t type = f[0].toInt();
  stopPlay();                              // Test startet sofort
  enqueue(type ? P_ANIM : P_TEXT, f[1].toInt(), f[2].toInt(), max<long>(1, f[9].toInt()), f[10]);
  server.send(200, "text/plain", "OK");
}

// ---------------------------------------------------------------------------
// Zugriffsschutz (HTTP-Anmeldung). Leeres Passwort = kein Schutz.
// ---------------------------------------------------------------------------
const char* otaPass();   // weiter unten definiert

bool authOk() {
  if (cfg.adminPass.length() == 0) return true;
  if (server.authenticate(cfg.adminUser.c_str(), cfg.adminPass.c_str())) return true;
  server.requestAuthentication(BASIC_AUTH, "WordClock", "Anmeldung erforderlich");
  return false;
}

// Fremde Webseiten dürfen die Uhr nicht über den Browser des Besuchers fernsteuern
bool originOk() {
  String o = server.header("Origin");
  if (!o.length()) o = server.header("Referer");
  if (!o.length()) return true;                 // Smart Home, curl, Adresszeile
  int a = o.indexOf("://");
  if (a >= 0) { o = o.substring(a + 3); int e = o.indexOf('/'); if (e >= 0) o = o.substring(0, e); }
  if (o.equalsIgnoreCase(server.hostHeader())) return true;
  server.send(403, "text/plain; charset=utf-8", "Aufruf von fremder Seite abgelehnt (Origin/Host passen nicht zusammen)");
  return false;
}

void secOn(const char* uri, HTTPMethod m, std::function<void()> fn) {
  bool page = !strcmp(uri, "/") || !strcmp(uri, "/ui");
  server.on(uri, m, [fn, page]() { if (authOk() && (page || originOk())) fn(); });
}

void secOn(const char* uri, HTTPMethod m, std::function<void()> fn, std::function<void()> ufn) {
  server.on(uri, m, [fn]() { if (authOk() && originOk()) fn(); }, ufn);
}

bool uploadDone = false;
bool uploadAllowed = false;   // Firmware-Upload nur nach erfolgreicher Anmeldung

void sendGz(const uint8_t* data, size_t len) {
  if (server.header("If-None-Match") == WEB_ETAG) { server.send(304, "text/html", ""); return; }
  server.sendHeader("Content-Encoding", "gzip");
  server.sendHeader("Cache-Control", "no-cache");
  server.sendHeader("ETag", WEB_ETAG);
  server.send_P(200, "text/html; charset=utf-8", (PGM_P)data, len);
}

// Kommt der Aufruf über das Einrichtungs-WLAN (und nicht aus dem Heimnetz)?
bool viaSetupAp() { return apOpen && server.client().localIP() == WiFi.softAPIP(); }

void stopEverything() {
  timerOn = false;
  stopPlay();
  if (mode == MODE_TEST) mode = MODE_CLOCK;
}

void setupWeb() {
  secOn("/", HTTP_GET, []() {
    if (viaSetupAp()) sendGz(SETUP_GZ, sizeof(SETUP_GZ));
    else sendGz(INDEX_GZ, sizeof(INDEX_GZ));
  });
  secOn("/ui", HTTP_GET, []() { sendGz(INDEX_GZ, sizeof(INDEX_GZ)); });
  secOn("/api/config", HTTP_GET, handleConfig);
  secOn("/api/set", HTTP_ANY, handleSet);
  secOn("/api/list", HTTP_POST, handleList);
  secOn("/api/state", HTTP_GET, handleState);
  secOn("/api/extra", HTTP_GET, handleExtra);
  secOn("/api/scan", HTTP_GET, handleScan);
  secOn("/api/play", HTTP_POST, handlePlayLine);
  secOn("/wifi", HTTP_POST, handleWifiSave);
  secOn("/api/scroll", HTTP_GET, []() {
    String t = server.arg("text");
    if (!t.length()) { server.send(400, "text/plain", "text fehlt"); return; }
    if (server.hasArg("now")) stopPlay();
    enqueue(P_TEXT, 0, parseColorArg(server.arg("color"), 0xFFFFFF), max<long>(1, server.arg("passes").toInt()), t);
    server.send(200, "text/plain", "OK");
  });
  secOn("/api/anim", HTTP_GET, []() {
    long id = server.arg("id").toInt();
    if (id < 0 || id >= NUM_ANIMS) { server.send(400, "text/plain", ("id 0-" + String(NUM_ANIMS - 1)).c_str()); return; }
    long sec = server.hasArg("sec") ? server.arg("sec").toInt() : 10;
    if (server.hasArg("now")) stopPlay();
    enqueue(P_ANIM, id, parseColorArg(server.arg("color"), 0), constrain(sec, 1, 600));
    server.send(200, "text/plain", "OK");
  });
  secOn("/api/digital", HTTP_GET, []() {
    long sec = server.hasArg("sec") ? server.arg("sec").toInt() : 10;
    if (server.hasArg("now")) stopPlay();
    enqueue(P_DIGI, 0, parseColorArg(server.arg("color"), 0), constrain(sec, 1, 600));
    server.send(200, "text/plain", "OK");
  });
  secOn("/api/stop", HTTP_GET, []() {       // stoppt alles: Laufschrift, Animation, Vorschau, Timer, Testbild
    stopEverything();
    server.send(200, "text/plain", "OK");
  });
  secOn("/api/timer", HTTP_GET, []() {      // Kurzzeitwecker: ?min=5&sec=30&text=Pizza  (0 = abbrechen)
    long sec = server.arg("min").toInt() * 60 + server.arg("sec").toInt();
    if (sec < 0 || sec > 5999) { server.send(400, "text/plain", "höchstens 99:59"); return; }
    if (mode == MODE_TEST) mode = MODE_CLOCK;
    stopPlay();
    if (sec) startTimer(sec * 1000UL, 0, server.arg("text")); else timerOn = false;
    server.send(200, "text/plain", "OK");
  });
  secOn("/api/preview", HTTP_GET, []() {    // ?mask=<Bits> oder ?n=WORT, &night=1, &sec=10
    uint32_t mask = strtoul(server.arg("mask").c_str(), nullptr, 10);
    if (server.hasArg("n")) { int i = findExtra(server.arg("n")); if (i >= 0) mask |= 1UL << i; }
    long sec = server.hasArg("sec") ? server.arg("sec").toInt() : 10;
    if (mode == MODE_TEST) mode = MODE_CLOCK;
    stopPlay();
    enqueue(P_PREVIEW, server.arg("night").toInt() ? 1 : 0, mask, constrain(sec, 1, 120));
    server.send(200, "text/plain", "OK");
  });
  secOn("/api/bdtest", HTTP_GET, []() {     // Geburtstagsgruß testen: ?name=&year=
    String name = server.arg("name"); if (!name.length()) name = "Max";
    int year = server.arg("year").toInt();
    struct tm t; int age = (year && nowTm(t)) ? t.tm_year + 1900 - year : 0;
    if (mode == MODE_TEST) mode = MODE_CLOCK;
    stopPlay();
    enqueue(P_PREVIEW, 0, 1UL << X_GEBURTSTAG, 4);
    if (cfg.bdAnim < NUM_ANIMS) enqueue(P_ANIM, cfg.bdAnim, 0, 6);
    enqueue(P_TEXT, 0, cfg.bdColor, 1, (age > 0 && age < 130) ? "Alles Gute zum " + String(age) + ". Geburtstag, " + name + "!"
                                                                : "Alles Gute zum Geburtstag, " + name + "!");
    server.send(200, "text/plain", "OK");
  });
  secOn("/api/settime", HTTP_GET, handleSetTime);
  secOn("/api/holidays", HTTP_GET, []() {       // Feiertage eines Jahres + Folgejahr: ?r=Region&y=Jahr
    int r = server.hasArg("r") ? server.arg("r").toInt() : cfg.holRegion;
    int y = server.arg("y").toInt();
    if (y < 2000 || y > 2200) { struct tm t; y = nowTm(t) ? t.tm_year + 1900 : 2026; }
    struct HE { long dn; const char* n; };
    std::vector<HE> v;
    if (r > 0 && r < NUM_REGIONS)
      for (int yy = y; yy <= y + 1; yy++)
        for (auto& h : HOLIDAYS) if (h.regions & RB(r)) v.push_back({ holidayDay(h, yy), h.name });
    std::sort(v.begin(), v.end(), [](const HE& a, const HE& b) { return a.dn < b.dn; });
    String j = "[";
    for (auto& e : v) {
      int yy, mm, dd; civilFromDays(e.dn, yy, mm, dd);
      char b[12]; snprintf(b, sizeof(b), "%04d-%02d-%02d", yy, mm, dd);
      if (j.length() > 1) j += ",";
      j += "{\"d\":\"" + String(b) + "\",\"n\":\"" + String(e.n) + "\",\"g\":\"" + holidayGreeting(e.n) + "\"}";
    }
    j += "]";
    server.send(200, "application/json", j);
  });
  secOn("/api/auth", HTTP_POST, []() {          // Benutzername/Passwort ändern (u, p)
    String u = server.arg("u"); u.trim();
    String p = server.arg("p");
    if (u.length() < 1 || u.length() > 32 || p.length() > 64) {
      server.send(400, "text/plain", "Benutzername 1-32, Passwort höchstens 64 Zeichen"); return;
    }
    cfg.adminUser = u; cfg.adminPass = p;
    saveConfig();
    ArduinoOTA.setPassword(otaPass());
    server.send(200, "text/plain", "OK");
  });
  secOn("/api/offline", HTTP_GET, []() {
    cfg.offline = server.arg("on").toInt();
    markDirty();
    server.send(200, "text/plain", "OK");
    reboot(800);
  });
  secOn("/api/power", HTTP_GET, []() {
    cfg.power = server.arg("on").toInt(); markDirty(); server.send(200, "text/plain", "OK");
  });
  secOn("/api/bri", HTTP_GET, []() {
    cfg.briDay = constrain(server.arg("v").toInt(), 1, 255); markDirty(); server.send(200, "text/plain", "OK");
  });
  secOn("/api/test", HTTP_GET, []() {
    if (server.arg("on").toInt()) { stopPlay(); mode = MODE_TEST; testStep = 0; testTimer = millis(); }
    else { mode = MODE_CLOCK; requestRedraw(); }
    server.send(200, "text/plain", "OK");
  });
  secOn("/api/restart", HTTP_GET, []() { server.send(200, "text/plain", "OK"); reboot(500); });
  // Löschbefehle nur per POST, damit kein Link sie auslösen kann
  secOn("/api/wifireset", HTTP_POST, []() {
    cfg.ssid = ""; cfg.pass = ""; markDirty();
    server.send(200, "text/plain", "OK"); reboot(500);
  });
  secOn("/api/factory", HTTP_POST, []() {
    prefs.begin("wc", false); prefs.clear(); prefs.end();
    cfgDirtyAt = 0;
    if (fsOk) for (const char* f : { "/wr.txt", "/vac.txt", "/bd.txt", "/sh.txt" }) if (LittleFS.exists(f)) LittleFS.remove(f);
    server.send(200, "text/plain", "OK"); reboot(500);
  });

  // Firmware-Update über den Browser
  secOn("/update", HTTP_POST, []() {
    bool ok = uploadDone && !Update.hasError();
    server.send(ok ? 200 : 500, "text/plain", ok ? "OK" : Update.hasError() ? Update.errorString() : "Keine gültige Datei");
    if (ok) { flushConfig(); delay(800); ESP.restart(); }
    mode = MODE_CLOCK; requestRedraw();
  }, []() {
    HTTPUpload& up = server.upload();
    feedLoopWDT();
    if (up.status == UPLOAD_FILE_START) {
      uploadDone = false;
      uploadAllowed = cfg.adminPass.length() == 0 ||
                      server.authenticate(cfg.adminUser.c_str(), cfg.adminPass.c_str());
      if (uploadAllowed && !originOk()) uploadAllowed = false;
      if (!uploadAllowed) return;            // ohne Anmeldung wird nichts geschrieben
      stopPlay();
      mode = MODE_UPDATE; updatePct = 0;
      Update.begin(UPDATE_SIZE_UNKNOWN);
    } else if (!uploadAllowed) {
      return;
    } else if (up.status == UPLOAD_FILE_WRITE) {
      Update.write(up.buf, up.currentSize);
      size_t total = server.header("Content-Length").toInt();
      if (total) updatePct = min(100, (int)(Update.progress() * 100 / total));
      buildStatusScreen(); render();
    } else if (up.status == UPLOAD_FILE_END) {
      uploadDone = Update.end(true);
    } else if (up.status == UPLOAD_FILE_ABORTED) {   // Verbindung weg: zurück zur Uhr statt ewig "UPDATE"
      Update.abort();
      mode = MODE_CLOCK; requestRedraw();
    }
  });

  server.onNotFound([]() {
    if (viaSetupAp() || cfg.offline) {            // Handy öffnet die Seite automatisch
      server.sendHeader("Location", "http://192.168.4.1/", true);
      server.send(302, "text/plain", "");
    } else {
      server.send(404, "text/plain", "Nicht gefunden");
    }
  });

  const char* hdrs[] = { "Content-Length", "Origin", "Referer", "If-None-Match" };
  server.collectHeaders(hdrs, 4);
  server.begin();
}

// ---------------------------------------------------------------------------
// WLAN
// ---------------------------------------------------------------------------
void openSetupAP() {
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(AP_SSID);                // offenes WLAN ohne Passwort
  dns.start(53, "*", WiFi.softAPIP());
  apOpen = true;
  Serial.printf("Einrichtungs-WLAN '%s' (ohne Passwort) aktiv, http://%s\n",
                AP_SSID, WiFi.softAPIP().toString().c_str());
}

void closeSetupAP() {
  dns.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  apOpen = false;
}

// Offline-Modus: eigenes WLAN, kein Heimnetz, kein Internet
void startOfflineAP() {
  mode = MODE_CLOCK;
  WiFi.persistent(false);
  WiFi.mode(WIFI_AP_STA);            // STA bleibt unverbunden, nur damit "WLAN suchen" funktioniert
  WiFi.softAP(cfg.apName.c_str(), cfg.apPass.length() ? cfg.apPass.c_str() : nullptr);   // ohne Passwort = offen
  WiFi.setSleep(false);
  dns.start(53, "*", WiFi.softAPIP());
  startNetServices();
  Serial.printf("Offline-Modus: WLAN '%s', http://%s\n", cfg.apName.c_str(), WiFi.softAPIP().toString().c_str());
  struct tm t;
  if (!nowTm(t))   // nach Stromausfall: Hinweis, wie die Zeit gestellt wird
    enqueue(P_TEXT, 0, 0xFFFFFF, 1, "Offline - WLAN " + cfg.apName + " - " + WiFi.softAPIP().toString());
  else
    timeSource = "vor Neustart gestellt";   // Software-Neustart: die Zeit läuft weiter
}

// --- WLAN-Überwachung ------------------------------------------------------
// Ereignisse kommen aus einem anderen Task -> nur Variablen setzen, Arbeit im loop()

void onWifiEvent(WiFiEvent_t ev, WiFiEventInfo_t info) {
  if (ev == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
    wifiLastReason = info.wifi_sta_disconnected.reason;
  } else if (ev == ARDUINO_EVENT_WIFI_STA_GOT_IP) {
    wifiGotIp = true;
  }
}

void startWifiSta() {
  WiFi.persistent(false);         // Zugangsdaten nicht zusätzlich im WLAN-Treiber speichern
  WiFi.mode(WIFI_STA);
  WiFi.setHostname(HOSTNAME);
  WiFi.setSleep(false);           // Stromsparmodus aus: häufigste Ursache für Abbrüche
  WiFi.setAutoReconnect(true);
  WiFi.begin(cfg.ssid.c_str(), cfg.pass.c_str());
}

// Dienste beim ersten Verbinden starten, nach jeder Wiederverbindung neu anmelden
void startNetServices() {
  if (netReady) MDNS.end();
  if (MDNS.begin(HOSTNAME)) MDNS.addService("http", "tcp", 80);
  if (!netReady) { setupArduinoOTA(); applyTime(); }
  MDNS.enableArduino(3232, true);
  netReady = true;
}

// Wird im loop() aufgerufen. Die Uhr läuft bei WLAN-Ausfall immer weiter:
//   ab 30 s alle 30 s neu verbinden, alle 10 min den WLAN-Treiber neu starten,
//   ab 3 min zusätzlich das Einrichtungs-WLAN öffnen (falls der Router neue Daten hat).
void wifiWatchdog() {
  static unsigned long lastAction = 0, lastDriver = 0;
  unsigned long now = millis();

  if (WiFi.status() == WL_CONNECTED) {
    if (wifiLostSince) {
      Serial.printf("WLAN wieder verbunden nach %lu s\n", (now - wifiLostSince) / 1000);
      wifiLostSince = 0;
    }
    if (apOpen) closeSetupAP();
    if (wifiGotIp) { wifiGotIp = false; startNetServices(); }
    return;
  }

  if (!wifiLostSince) {                       // gerade getrennt
    wifiLostSince = now | 1; wifiLastDrop = now; wifiDropCount++;
    lastAction = lastDriver = now;
    Serial.printf("WLAN getrennt, Grund %u\n", wifiLastReason);
    return;                                   // erst der automatischen Wiederverbindung Zeit geben
  }

  long lost = (long)(now - wifiLostSince);    // mit Vorzeichen: der Startwert kann 1 ms voraus sein
  if (!apOpen && lost > (netReady ? 180000L : 30000L)) openSetupAP();
  if (apOpen && WiFi.softAPgetStationNum() > 0) return;   // jemand richtet gerade ein: nicht dazwischenfunken

  if (now - lastDriver > 600000UL) {
    lastDriver = lastAction = now;
    Serial.println("WLAN: Treiber-Neustart");
    bool ap = apOpen;
    if (ap) closeSetupAP();
    WiFi.disconnect(true, false);
    WiFi.mode(WIFI_OFF);
    delay(300);
    startWifiSta();
    if (ap) openSetupAP();
  } else if (now - lastAction > 30000UL) {
    lastAction = now;
    WiFi.disconnect(false, false);
    WiFi.begin(cfg.ssid.c_str(), cfg.pass.c_str());
  }
}

bool connectWifi() {
  if (cfg.ssid.length() == 0) return false;
  mode = MODE_CONNECTING;
  WiFi.onEvent(onWifiEvent);
  startWifiSta();
  Serial.printf("Verbinde mit '%s' ", cfg.ssid.c_str());
  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 25000) {
    buildStatusScreen(); render();
    delay(20);
  }
  Serial.println();
  if (WiFi.status() != WL_CONNECTED) return false;
  Serial.printf("Verbunden. IP-Adresse: %s  ->  http://%s.local\n",
                WiFi.localIP().toString().c_str(), HOSTNAME);
  return true;
}

// ---------------------------------------------------------------------------
// Update über WLAN direkt aus der Arduino IDE (ArduinoOTA)
// ---------------------------------------------------------------------------
// Mit gesetztem Admin-Passwort gilt dieses auch für Updates aus der Arduino IDE.
const char* otaPass() { return cfg.adminPass.length() ? cfg.adminPass.c_str() : OTA_PASS; }

void setupArduinoOTA() {
  ArduinoOTA.setHostname(HOSTNAME);
  ArduinoOTA.setPassword(otaPass());
  ArduinoOTA.setMdnsEnabled(false);
  ArduinoOTA.onStart([]() { flushConfig(); timerOn = false; stopPlay(); mode = MODE_UPDATE; updatePct = 0; });
  ArduinoOTA.onProgress([](unsigned int done, unsigned int total) {
    feedLoopWDT();
    updatePct = total ? (uint64_t)done * 100 / total : 0;
    buildStatusScreen(); render();
  });
  ArduinoOTA.onError([](ota_error_t err) {
    Serial.printf("OTA-Fehler %u\n", err);
    mode = MODE_CLOCK; requestRedraw();
  });
  ArduinoOTA.begin();
}

// ---------------------------------------------------------------------------
// MQTT mit Home-Assistant-Erkennung
//   <thema>/status            online / offline
//   <thema>/state             JSON (retained)
//   <thema>/light/set         JSON {"state":"ON","brightness":120,"color":{"r":..,"g":..,"b":..}}
//   <thema>/extra/<nr>/set    ON / OFF         <thema>/extra/<nr>  aktueller Zustand
//   <thema>/text/set          Laufschrift      <thema>/anim/set    Name oder Nummer
//   <thema>/timer/set         Minuten          <thema>/digital/set, <thema>/stop/set
//   <thema>/set/<schlüssel>   jede Einstellung aus /api/set
// ---------------------------------------------------------------------------
WiFiClient   mqNet;
PubSubClient mqtt(mqNet);
uint32_t     mqLastMask = 0;
String       mqLastState;

const char* mqttState() { return !cfg.mqHost.length() ? "aus" : mqtt.connected() ? "verbunden" : "nicht verbunden"; }

String devId() {
  char b[16]; snprintf(b, sizeof(b), "wc%06lx", (unsigned long)((ESP.getEfuseMac() >> 24) & 0xFFFFFF));
  return b;
}

// Kleine Helfer für {"state":"ON","brightness":120,"color":{"r":1,...}}
long jsonNum(const String& j, const char* key, long def) {
  int p = j.indexOf(String("\"") + key + "\"");
  if (p < 0) return def;
  p = j.indexOf(':', p);
  return p < 0 ? def : atol(j.c_str() + p + 1);
}

void mqttMessage(char* topicC, uint8_t* data, unsigned int len) {
  String t = topicC, v; v.reserve(len);
  for (unsigned int i = 0; i < len; i++) v += (char)data[i];
  if (!t.startsWith(cfg.mqTopic + "/")) return;
  t = t.substring(cfg.mqTopic.length() + 1);
  bool on = v == "ON" || v == "1" || v == "true";
  if (t == "light/set") {
    if (v.indexOf("\"OFF\"") >= 0) cfg.power = false;
    else if (v.indexOf("\"ON\"") >= 0) cfg.power = true;
    long b = jsonNum(v, "brightness", -1);
    if (b > 0) cfg.briDay = min(255L, b);
    if (v.indexOf("\"color\"") >= 0)
      cfg.colTime = RGB(constrain(jsonNum(v, "r", 0), 0, 255), constrain(jsonNum(v, "g", 0), 0, 255), constrain(jsonNum(v, "b", 0), 0, 255));
    markDirty(); requestRedraw();
  } else if (t.startsWith("extra/") && t.endsWith("/set")) {
    int i = t.substring(6).toInt();
    if (i < 0 || i >= NUM_EXTRAS) return;
    if (on) cfg.extrasMask |= 1UL << i; else cfg.extrasMask &= ~(1UL << i);
    markDirty(); requestRedraw();
  } else if (t == "text/set") {
    if (v.length()) enqueue(P_TEXT, 0, 0xFFFFFF, 1, v);
  } else if (t == "anim/set") {
    int id = -1;
    for (uint8_t i = 0; i < NUM_ANIMS; i++) if (v == ANIM_NAMES[i]) id = i;
    if (id < 0 && v.length() && isDigit(v[0])) id = v.toInt();
    if (id >= 0 && id < NUM_ANIMS) enqueue(P_ANIM, id, 0, 15);
  } else if (t == "timer/set") {
    long m = v.toInt();
    if (m <= 0) timerOn = false; else if (m <= 99) startTimer(m * 60000UL, 0, "");
  } else if (t == "digital/set") enqueue(P_DIGI, 0, 0, cfg.hourDigSec);
  else if (t == "stop/set") stopEverything();
  else if (t.startsWith("set/")) {
    String e = applySetting(t.substring(4), v);
    if (e.length()) Serial.println("MQTT: " + e);
  }
}

void haEntity(const char* comp, const String& id, const String& name, const String& extra) {
  String d = devId(), base = cfg.mqTopic;
  String j = "{\"name\":\"" + name + "\",\"uniq_id\":\"" + d + "_" + id + "\",\"avty_t\":\"" + base + "/status\"," + extra +
             ",\"dev\":{\"ids\":[\"" + d + "\"],\"name\":\"WordClock\",\"mf\":\"DIY\",\"mdl\":\"WordClock 16x16\",\"sw\":\"" FW_VERSION "\"}}";
  mqtt.publish(("homeassistant/" + String(comp) + "/" + d + "/" + id + "/config").c_str(), (const uint8_t*)j.c_str(), j.length(), true);
  feedLoopWDT();
}

void haDiscovery() {
  String b = cfg.mqTopic, st = "\"stat_t\":\"" + b + "/state\",";
  haEntity("light", "light", "Anzeige", "\"schema\":\"json\",\"cmd_t\":\"" + b + "/light/set\",\"stat_t\":\"" + b + "/light\",\"brightness\":true,\"sup_clrm\":[\"rgb\"]");
  for (uint8_t i = 0; i < NUM_EXTRAS; i++) {
    String t = b + "/extra/" + String(i);
    haEntity("switch", "extra" + String(i), EXTRAS[i].name, "\"stat_t\":\"" + t + "\",\"cmd_t\":\"" + t + "/set\",\"ic\":\"mdi:alphabetical-variant\"");
  }
  haEntity("switch", "night", "Nachtmodus", st + "\"val_tpl\":\"{{ value_json.night }}\",\"stat_on\":\"1\",\"stat_off\":\"0\",\"pl_on\":\"1\",\"pl_off\":\"0\",\"cmd_t\":\"" + b + "/set/nightOn\"");
  haEntity("switch", "digital", "Digitalanzeige", st + "\"val_tpl\":\"{{ value_json.digital }}\",\"stat_on\":\"1\",\"stat_off\":\"0\",\"pl_on\":\"1\",\"pl_off\":\"0\",\"cmd_t\":\"" + b + "/set/dispMode\"");
  haEntity("text", "text", "Laufschrift", "\"cmd_t\":\"" + b + "/text/set\",\"max\":200");
  haEntity("number", "timer", "Timer (Minuten)", st + "\"val_tpl\":\"{{ value_json.timer }}\",\"cmd_t\":\"" + b + "/timer/set\",\"min\":0,\"max\":99,\"mode\":\"box\"");
  for (uint8_t i = 0; i < NUM_ANIMS; i++)
    haEntity("button", "anim" + String(i), String("Animation ") + ANIM_NAMES[i], "\"cmd_t\":\"" + b + "/anim/set\",\"pl_prs\":\"" + String(i) + "\"");
  haEntity("button", "stop", "Stopp", "\"cmd_t\":\"" + b + "/stop/set\"");
  haEntity("sensor", "what", "Läuft gerade", st + "\"val_tpl\":\"{{ value_json.what }}\"");
  haEntity("sensor", "rssi", "WLAN-Signal", st + "\"val_tpl\":\"{{ value_json.rssi }}\",\"unit_of_meas\":\"dBm\",\"dev_cla\":\"signal_strength\",\"ent_cat\":\"diagnostic\"");
  haEntity("sensor", "drops", "WLAN-Abbrüche", st + "\"val_tpl\":\"{{ value_json.drops }}\",\"ent_cat\":\"diagnostic\"");
}

void mqttPublishState(bool force) {
  String b = cfg.mqTopic + "/";
  uint32_t diff = force ? 0xFFFFFFFFUL : (cfg.extrasMask ^ mqLastMask);
  for (uint8_t i = 0; i < NUM_EXTRAS; i++)
    if (diff & (1UL << i)) mqtt.publish((b + "extra/" + String(i)).c_str(), cfg.extrasMask & (1UL << i) ? "ON" : "OFF", true);
  mqLastMask = cfg.extrasMask;

  String what = playing ? (cur.type == P_TEXT ? "Laufschrift" : cur.type == P_ANIM ? ANIM_NAMES[cur.anim % NUM_ANIMS] : cur.type == P_DIGI ? "Digitalanzeige" : cur.type == P_FLASH ? "Timer abgelaufen" : "Vorschau")
                        : timerOn ? "Timer" : "Uhr";
  String light = "{\"state\":\"" + String(cfg.power ? "ON" : "OFF") + "\",\"brightness\":" + String(cfg.briDay) +
                 ",\"color_mode\":\"rgb\",\"color\":{\"r\":" + String(R(cfg.colTime)) + ",\"g\":" + String(G(cfg.colTime)) + ",\"b\":" + String(B(cfg.colTime)) + "}}";
  String st = "{\"what\":\"" + what + "\",\"night\":" + String(cfg.nightOn) + ",\"digital\":" + String(cfg.dispMode) +
              ",\"timer\":" + String(timerOn ? (timerLeft() + 59) / 60 : 0) + ",\"drops\":" + String(wifiDropCount) +
              ",\"rssi\":" + String(WiFi.RSSI() / 5 * 5) + "}";        // grob, damit nicht jede Schwankung sendet
  if (force || light + st != mqLastState) {
    mqLastState = light + st;
    mqtt.publish((b + "light").c_str(), light.c_str(), true);
    mqtt.publish((b + "state").c_str(), st.c_str(), true);
  }
}

void mqttLoop() {
  static unsigned long lastTry = 0, lastPub = 0;
  static bool tried = false;
  if (mqttRestart) { mqttRestart = false; tried = false; if (mqtt.connected()) mqtt.disconnect(); mqNet.stop(); }
  if (!cfg.mqHost.length() || WiFi.status() != WL_CONNECTED) return;
  if (mqtt.connected()) {
    mqtt.loop();
    if (millis() - lastPub > 1000) { lastPub = millis(); mqttPublishState(false); }
    return;
  }
  if (playing || timerOn || (tried && millis() - lastTry < 60000UL)) return;   // Verbindungsaufbau hält kurz an: nicht mitten in der Laufschrift
  tried = true; lastTry = millis();
  mqtt.setBufferSize(1024);
  mqtt.setSocketTimeout(3);
  mqtt.setServer(cfg.mqHost.c_str(), cfg.mqPort);
  mqtt.setCallback(mqttMessage);
  if (!mqNet.connect(cfg.mqHost.c_str(), cfg.mqPort, 1500)) return;
  String will = cfg.mqTopic + "/status";
  bool ok = mqtt.connect(devId().c_str(), cfg.mqUser.length() ? cfg.mqUser.c_str() : nullptr,
                         cfg.mqUser.length() ? cfg.mqPass.c_str() : nullptr, will.c_str(), 0, true, "offline");
  if (!ok) { Serial.printf("MQTT: Anmeldung fehlgeschlagen (%d)\n", mqtt.state()); return; }
  for (const char* t : { "/light/set", "/extra/+/set", "/text/set", "/anim/set", "/timer/set", "/digital/set", "/stop/set", "/set/+" })
    mqtt.subscribe((cfg.mqTopic + t).c_str());
  if (cfg.mqHa) haDiscovery();
  mqtt.publish(will.c_str(), "online", true);
  mqttPublishState(true);
}

// Nach einem Update gilt die neue Firmware erst als gut, wenn sie 30 s läuft.
// Stürzt sie vorher ab, startet der Bootloader automatisch wieder die alte Version.
extern "C" bool verifyRollbackLater() { return true; }

void onNtpSync(struct timeval* tv) { lastNtp = tv->tv_sec; timeSource = "Internet (NTP)"; }

// ---------------------------------------------------------------------------
// Setup & Loop
// ---------------------------------------------------------------------------
void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println("\nWordClock 16x16 – Firmware " FW_VERSION);

  fsOk = LittleFS.begin(true);                // beim ersten Start wird einmalig formatiert
  if (!fsOk) Serial.println("Dateisystem fehlt (Partition Scheme prüfen) - Listen liegen im NVS");
  loadConfig();
  setenv("TZ", cfg.tz.c_str(), 1); tzset();   // Zeit läuft über Neustarts weiter, auch ohne WLAN
  sntp_set_time_sync_notification_cb(onNtpSync);
  strip.begin();
  strip.clear();
  strip.show();
  for (int i = 0; i < NUM_LEDS; i++) { target[i] = 0; shown[i] = 0; }
  randomSeed(esp_random());
  randomColor = hsvColor(random(65536));

  if (cfg.offline) {
    startOfflineAP();
  } else if (!cfg.ssid.length()) {
    mode = MODE_SETUP_AP;                     // noch nie eingerichtet
    openSetupAP();
  } else {
    if (connectWifi()) {
      startNetServices();
      wifiGotIp = false;
      if (cfg.showIp) enqueue(P_TEXT, 0, 0xFFFFFF, 1, "IP " + WiFi.localIP().toString());
    } else wifiLostSince = millis() | 1;      // Router noch nicht da: Uhr läuft, wifiWatchdog() verbindet
    mode = MODE_CLOCK;
  }
  setupWeb();

  // Hängt das Programm länger als 30 s, startet die Uhr von selbst neu
  esp_task_wdt_config_t wdt = { .timeout_ms = 30000, .idle_core_mask = 0, .trigger_panic = true };
  esp_task_wdt_reconfigure(&wdt);
  enableLoopWDT();
}

void loop() {
  server.handleClient();
  if (netReady) ArduinoOTA.handle();
  mqttLoop();
  if (cfgDirtyAt && (long)(millis() - cfgDirtyAt) > 2000) flushConfig();
  static bool marked = false;
  if (!marked && millis() > 30000) { marked = true; esp_ota_mark_app_valid_cancel_rollback(); }

  if (apOpen || cfg.offline) dns.processNextRequest();
  if (!cfg.offline && (mode == MODE_CLOCK || mode == MODE_TEST)) wifiWatchdog();

  // Speicherschutz: wird der freie Arbeitsspeicher knapp (z. B. nach Wochen
  // Laufzeit), nachts bzw. ohne laufende Anzeige sauber neu starten.
  static unsigned long lastHeapCheck = 0;
  if (millis() - lastHeapCheck > 60000UL) {
    lastHeapCheck = millis();
    if (ESP.getMaxAllocHeap() < 12000 && !playing && mode == MODE_CLOCK) {
      Serial.println("Arbeitsspeicher knapp -> Neustart");
      reboot(200);
    }
  }

  if (mode == MODE_TEST) {
    if (millis() - testTimer > 2500) { testTimer = millis(); testStep = (testStep + 1) % 13; }
    buildTest();
  } else if (mode == MODE_CLOCK) {
    struct tm t;
    timeValid = nowTm(t);
    if (timeValid) {
      everSynced = true;
      long key = (long)t.tm_yday * 1440 + t.tm_hour * 60 + t.tm_min;
      if (key != lastTrigKey) {
        bool first = lastTrigKey < 0;
        lastTrigKey = key;
        if (!first && t.tm_min % 5 == 0) randomColor = hsvColor(random(65536));
        if (!first) minuteTriggers(t);
        requestRedraw();
      }
    }

    if (timerOn && (long)(millis() - countEnd) >= 0) {
      timerOn = false;
      stopPlay();
      if (timerKind == 1) {                   // Silvester
        enqueue(P_ANIM, 1, 0, 60, "", true);
        enqueue(P_TEXT, 0, 0, 3, "Frohes neues Jahr " + timerText + "! ♥", true);
      } else {
        enqueue(P_FLASH, 0, 0, 12, "", true);
        if (timerText.length()) enqueue(P_TEXT, 0, 0xFFFFFF, 2, timerText, true);
      }
    }

    if (!playing && !playQueue.empty()) startNextPlay();
    if (playing) {
      if (!stepPlay()) {
        playing = false;
        if (!playQueue.empty()) startNextPlay();
        else requestRedraw();
      }
    }
    if (!playing && timerOn) {
      uint32_t left = timerLeft();
      if (left >= 60) drawPair(left / 60, left % 60, cfg.colTime, 0);
      else {                                  // letzte Minute: nur noch Sekunden, ab 10 rot
        uint32_t c = left <= 10 ? 0xFF2000 : timerKind == 1 ? 0xFFB400 : cfg.colTime;
        clearTarget(0);
        drawDigit(left / 10, 1, 4, c); drawDigit(left % 10, 9, 4, c);
      }
      needRedraw = true;                      // danach die Uhr neu zeichnen
    } else if (!playing) {
      if (timeValid) { if (needRedraw) { needRedraw = false; buildClock(t); } }
      else buildStatusScreen();
    }
  } else if (mode != MODE_UPDATE) {
    buildStatusScreen();
  }

  render();
}
