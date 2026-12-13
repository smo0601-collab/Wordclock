/*
  ============================================================================
   WordClock 16x16 – eigene Firmware mit Web-Oberfläche          Version 2.7.0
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
     - Die Datei font.h muss im selben Ordner liegen (erscheint als 2. Reiter).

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
#include <time.h>
#include <vector>
#include <algorithm>
#include <Adafruit_NeoPixel.h>
#include "font.h"

// ---------------------------------------------------------------------------
// Feste Hardware-Einstellungen (wie beim Original)
// ---------------------------------------------------------------------------
#define LED_PIN        32      // D32 -> DIN
#define GRID           16
#define NUM_LEDS       (GRID * GRID)
#define MAX_CURRENT_MA 2500    // Sicherheitsgrenze für 5V/3A-Netzteil

#define FW_VERSION     "2.7.0"
#define AP_SSID        "WordClock-Setup"
#define HOSTNAME       "wordclock"
#define OTA_PASS       "wordclock"   // Passwort für Updates aus der Arduino IDE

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
enum { X_GEBURTSTAG = 1, X_FEIERTAG = 4, X_WLAN = 7, X_UPDATE = 8, X_URLAUB = 10, X_WORDCLOCK = 14 };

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

const char* const ANIM_NAMES[] = { "Herz (pochend)", "Feuerwerk", "Schnee", "Regenbogen", "Konfetti", "Matrix" };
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
  bool     rainbow   = false;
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
enum { P_TEXT = 0, P_ANIM = 1, P_DIGI = 2, P_PREVIEW = 3 };   // PREVIEW: color = Wortmaske, anim Bit0 = Nachtansicht
struct Play { uint8_t type; uint8_t anim; uint32_t color; uint16_t dur; String text; };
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
  cfg.rainbow   = prefs.getBool("rnd", cfg.rainbow);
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
  rawWr  = prefs.getString("Lwr", "");
  rawVac = prefs.getString("Lvac", "");
  rawBd  = prefs.getString("Lbd", "");
  rawSh  = prefs.getString("Lsh", "");
  prefs.end();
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
  prefs.putBool("rnd", cfg.rainbow);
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
  prefs.end();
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

void setupArduinoOTA();   // weiter unten definiert

// Woher die Uhrzeit stammt (Anzeige in der Web-Oberfläche)
const char* timeSource = "keine";

// WLAN-Überwachung (Ereignisse kommen aus einem anderen Task)
volatile bool     wifiGotIp = false;        // gerade (wieder) verbunden
volatile uint8_t  wifiLastReason = 0;       // Grund der letzten Trennung
uint32_t          wifiDropCount = 0;        // Anzahl Verbindungsabbrüche
unsigned long     wifiLostSince = 0;        // 0 = verbunden
unsigned long     wifiLastDrop = 0;
uint8_t           wifiStage = 0;            // Eskalationsstufe der Wiederverbindung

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

long dayNumYmd(uint32_t v) { return daysFromCivil(v / 10000, (v / 100) % 100, v % 100); }

bool dayMatch(const Rule& r, const struct tm& t) {
  switch (r.kind) {
    case 0: return true;
    case 1: return r.mask & (1 << ((t.tm_wday + 6) % 7));
    case 2: return (r.date % 10000) == mmdd(t);
    case 3: return r.date == ymd(t);
    case 4: {                                   // alle N Wochen ab Startdatum
      long diff = dayNumYmd(ymd(t)) - dayNumYmd(r.date);
      long n = r.mask ? r.mask : 1;
      return diff >= 0 && diff % (7 * n) == 0;
    }
    case 5: return t.tm_mday == (int)(r.date % 100);   // monatlich am Tag X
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
  for (auto& b : bdays) if (b.mmdd == mmdd(t)) m |= 1UL << X_GEBURTSTAG;
  return m;
}

void drawDigit(uint8_t d, int x0, int y0, uint32_t col) {
  for (uint8_t r = 0; r < 7; r++)
    for (uint8_t c = 0; c < 6; c++)
      if (DIGITS[d][r] & (0x20 >> c)) setPx(x0 + c, y0 + r, col);
}

void drawDigital(const struct tm& t, uint32_t col, uint32_t bg) {
  clearTarget(bg);
  drawDigit(t.tm_hour / 10, 1, 0, col); drawDigit(t.tm_hour % 10, 9, 0, col);
  drawDigit(t.tm_min / 10, 1, 9, col);  drawDigit(t.tm_min % 10, 9, 9, col);
}

uint32_t extraColor(uint8_t i) { return exColors[i] ? exColors[i] : cfg.colExtra; }

// addMask: zusätzlich anzuzeigende Extra-Wörter (Vorschau), forceNight: Nachtansicht erzwingen
void buildClockEx(const struct tm& t, uint32_t addMask, bool forceNight) {
  bool night = forceNight || isNight(t);
  uint32_t col = night ? cfg.colTimeN : (cfg.rainbow ? randomColor : cfg.colTime);
  uint32_t bg  = night ? 0 : scaleColor(cfg.colBg, cfg.briBg);

  if (cfg.dispMode == 1 && !addMask) { drawDigital(t, col, bg); return; }   // Digitalanzeige dauerhaft

  clearTarget(bg);
  int m = t.tm_min;
  int step = m / 5, rest = m % 5;
  int hour = t.tm_hour + (step >= 5 ? 1 : 0);
  hour %= 12;

  if (cfg.showEsIst) { setWord(W_ES, col); setWord(W_IST, col); }

  switch (step) {
    case 1:  setWord(W_M_FUENF, col); setWord(W_NACH, col); break;
    case 2:  setWord(W_M_ZEHN, col);  setWord(W_NACH, col); break;
    case 3:  setWord(W_VIERTEL, col); setWord(W_NACH, col); break;
    case 4:  setWord(W_ZWANZIG, col); setWord(W_NACH, col); break;
    case 5:  setWord(W_M_FUENF, col); setWord(W_VOR, col); setWord(W_HALB, col); break;
    case 6:  setWord(W_HALB, col); break;
    case 7:  setWord(W_M_FUENF, col); setWord(W_NACH, col); setWord(W_HALB, col); break;
    case 8:  setWord(W_ZWANZIG, col); setWord(W_VOR, col); break;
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

void enqueue(uint8_t type, uint8_t anim, uint32_t color, uint16_t dur, const String& text = "") {
  if (playQueue.size() >= 12) return;
  playQueue.push_back({ type, anim, color, dur, text });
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
    default: return false;
  }
  return true;
}

// Zeitgesteuerte Ereignisse – einmal pro Minute prüfen
void minuteTriggers(const struct tm& t) {
  if (cfg.quietNight && isNight(t)) return;
  uint16_t now = t.tm_hour * 60 + t.tm_min;

  if (cfg.hourDig && cfg.dispMode == 0 && t.tm_min == 0)
    enqueue(P_DIGI, 0, 0, cfg.hourDigSec);

  if (cfg.bdGreet && inWindow(cfg.bdFrom, cfg.bdTo, now) &&
      ((now - cfg.bdFrom + 1440) % 1440) % max<uint16_t>(1, cfg.bdEvery) == 0) {
    for (auto& b : bdays) {
      if (b.mmdd != mmdd(t)) continue;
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
const char INDEX_HTML[] PROGMEM = R"HTML(<!doctype html>
<html lang="de"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>WordClock 16x16</title>
<style>
:root{--bg:#f4f4f6;--card:#fff;--fg:#1d1d22;--mut:#6b6b76;--acc:#0a84ff;--bd:#e2e2e8}
@media(prefers-color-scheme:dark){:root{--bg:#121216;--card:#1c1c22;--fg:#ececf1;--mut:#9a9aa6;--acc:#4da3ff;--bd:#2c2c35}}
*{box-sizing:border-box}body{margin:0;font:15px/1.45 system-ui,-apple-system,Segoe UI,Roboto,sans-serif;background:var(--bg);color:var(--fg)}
header{display:flex;align-items:center;justify-content:space-between;padding:14px 16px;max-width:960px;margin:auto}
h1{font-size:19px;margin:0}small,.mut{color:var(--mut)}
nav{display:flex;gap:6px;overflow-x:auto;padding:0 16px;max-width:960px;margin:auto}
nav button{border:1px solid var(--bd);background:var(--card);color:var(--fg);padding:8px 14px;border-radius:20px;cursor:pointer;white-space:nowrap}
nav button.on{background:var(--acc);color:#fff;border-color:var(--acc)}
main{max-width:960px;margin:auto;padding:16px}
.card{background:var(--card);border:1px solid var(--bd);border-radius:14px;padding:16px;margin-bottom:14px}
.card h2{font-size:16px;margin:0 0 10px}
.row{display:flex;align-items:center;justify-content:space-between;gap:12px;padding:8px 0;border-top:1px solid var(--bd);flex-wrap:wrap}
.card>.row:first-of-type{border-top:0}
.row>label:first-child{flex:1;min-width:150px}
input[type=range]{width:170px}input[type=color]{width:44px;height:32px;border:0;background:none;padding:0;cursor:pointer}
input,select{font:inherit;padding:6px 8px;border:1px solid var(--bd);border-radius:8px;background:var(--bg);color:var(--fg);min-width:0}
input[type=number]{width:72px}
.btn{background:var(--acc);color:#fff;border:0;padding:8px 14px;border-radius:9px;cursor:pointer;font:inherit;font-size:14px}
.btn.sec{background:transparent;color:var(--acc);border:1px solid var(--acc)}.btn.red{background:#e5484d}
.btn.ico{padding:6px 10px;background:transparent;color:var(--fg);border:1px solid var(--bd)}
.grid{display:grid;grid-template-columns:repeat(16,1fr);gap:2px;background:#000;padding:10px;border-radius:12px;max-width:440px;margin:auto;aspect-ratio:1}
.grid span{display:flex;align-items:center;justify-content:center;font:600 clamp(9px,2.6vw,16px)/1 system-ui,sans-serif;color:#262626}
.chips{display:flex;flex-wrap:wrap;gap:8px}
.chip{border:1px solid var(--bd);padding:6px 12px;border-radius:16px;cursor:pointer;user-select:none}
.chip.on{background:var(--acc);color:#fff;border-color:var(--acc)}
.dot{display:inline-block;width:11px;height:11px;border-radius:50%;margin-right:7px;vertical-align:-1px;box-shadow:0 0 0 1px #0004}
.sw{position:relative;width:44px;height:26px;flex:none;display:inline-block}.sw input{opacity:0;width:0;height:0}
.sw i{position:absolute;inset:0;background:var(--bd);border-radius:13px;transition:.2s;cursor:pointer}
.sw i:before{content:"";position:absolute;width:20px;height:20px;left:3px;top:3px;background:#fff;border-radius:50%;transition:.2s}
.sw input:checked+i{background:var(--acc)}.sw input:checked+i:before{transform:translateX(18px)}
.item{display:flex;flex-wrap:wrap;gap:8px;align-items:center;padding:10px;border:1px solid var(--bd);border-radius:10px;margin:8px 0;background:var(--bg)}
.item input,.item select{background:var(--card)}
.item .grow{flex:1;min-width:180px}
.days{display:inline-flex;gap:3px}
.day{border:1px solid var(--bd);background:var(--card);color:var(--fg);padding:5px 7px;border-radius:7px;cursor:pointer;font-size:13px}
.day.on{background:var(--acc);border-color:var(--acc);color:#fff}
.lbl{font-size:13px;color:var(--mut)}
.bar{display:flex;gap:8px;flex-wrap:wrap;margin-top:8px}
#playbar{position:fixed;left:50%;bottom:14px;transform:translateX(-50%);display:flex;gap:10px;align-items:center;background:var(--card);border:1px solid var(--bd);box-shadow:0 6px 24px #0004;padding:8px 8px 8px 14px;border-radius:14px;z-index:8;max-width:calc(100% - 24px)}
#playbar span{font-size:14px;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
#playbar .btn{white-space:nowrap;flex:none}
main{padding-bottom:80px}
#toast{position:fixed;bottom:78px;left:50%;transform:translateX(-50%);background:#333;color:#fff;padding:9px 16px;border-radius:9px;opacity:0;transition:.3s;pointer-events:none;z-index:9}
#toast.show{opacity:1}
.hide{display:none!important}
code{background:var(--bg);padding:2px 5px;border-radius:5px;font-size:13px;word-break:break-all}
</style></head><body>
<header><div><h1>WordClock 16x16</h1><small id="clock">–</small></div><small id="ver"></small></header>
<nav id="nav"></nav>
<main>
<section data-tab="Start">
 <div class="card"><h2>Live-Vorschau</h2><div class="grid" id="grid"></div></div>
 <div class="card"><h2>Schnellzugriff</h2>
  <div class="row"><label>LEDs eingeschaltet</label><label class="sw"><input type="checkbox" data-k="power"><i></i></label></div>
  <div class="row"><label>Helligkeit Tag</label><input type="range" min="1" max="255" data-k="briDay"></div>
  <div class="row"><label>Anzeige</label><select data-k="dispMode"><option value="0">Wörter</option><option value="1">Digital (HH / MM)</option></select></div>
 </div>
 <div class="card"><h2>Uhrzeit</h2>
  <div class="row"><label>Uhrzeit der WordClock</label><span id="tClock">–</span></div>
  <div class="row"><label>Uhrzeit dieses Geräts</label><span id="tDev">–</span></div>
  <div class="row"><label>Quelle</label><span id="tSrc">–</span></div>
  <div class="row"><label>Uhrzeit von diesem Gerät übernehmen</label><button class="btn" onclick="syncTime(true)">Übernehmen</button></div>
  <div class="row"><label>Manuell stellen</label><span><input type="date" id="mDate"> <input type="time" id="mTime" step="1"> <button class="btn sec" onclick="setManual()">Setzen</button></span></div>
  <div class="row"><label>Im Offline-Modus beim Öffnen dieser Seite automatisch übernehmen</label><label class="sw"><input type="checkbox" data-k="autoTime"><i></i></label></div>
 </div>
 <div class="card"><h2>Status</h2><div id="status"></div></div>
</section>

<section data-tab="Anzeige">
 <div class="card"><h2>Farben</h2>
  <div class="row"><label>Uhrzeit</label><input type="color" data-k="colTime"></div>
  <div class="row"><label>Hintergrund</label><input type="color" data-k="colBg"></div>
  <div class="row"><label>Helligkeit Hintergrund</label><input type="range" min="0" max="255" data-k="briBg"></div>
  <div class="row"><label>Extra-Wörter</label><input type="color" data-k="colExtra"></div>
  <div class="row"><label>Zufallsfarbe alle 5 Minuten</label><label class="sw"><input type="checkbox" data-k="rainbow"><i></i></label></div>
 </div>
 <div class="card"><h2>Anzeige</h2>
  <div class="row"><label>Anzeigeart</label><select data-k="dispMode"><option value="0">Wörter</option><option value="1">Digital (HH / MM)</option></select></div>
  <div class="row"><label>Helligkeit Tag</label><input type="range" min="1" max="255" data-k="briDay"></div>
  <div class="row"><label>„ES IST“ anzeigen</label><label class="sw"><input type="checkbox" data-k="showEsIst"><i></i></label></div>
  <div class="row"><label>Einzelminuten „+ 1–4 MINUTEN“</label><label class="sw"><input type="checkbox" data-k="showMinutes"><i></i></label></div>
  <div class="row"><label>Weiche Übergänge</label><label class="sw"><input type="checkbox" data-k="smooth"><i></i></label></div>
 </div>
 <div class="card"><h2>Digitalanzeige zur vollen Stunde</h2>
  <div class="row"><label>Zur vollen Stunde die Uhrzeit digital zeigen</label><label class="sw"><input type="checkbox" data-k="hourDig"><i></i></label></div>
  <div class="row"><label>Dauer (Sekunden)</label><input type="number" min="3" max="60" data-k="hourDigSec"></div>
  <div class="row"><label>Jetzt ausprobieren</label><button class="btn sec" onclick="api('/api/digital?now=1&amp;sec='+(cfg.hourDigSec||10))">▶ Digital zeigen</button> <button class="btn ico" onclick="stopAll()">■</button></div>
 </div>
 <div class="card"><h2>Laufschrift</h2>
  <div class="row"><label>Geschwindigkeit (ms pro Pixel, kleiner = schneller)</label><input type="range" min="25" max="200" data-k="scrollMs"></div>
  <div class="row"><label>IP-Adresse beim Start als Laufschrift</label><label class="sw"><input type="checkbox" data-k="showIp"><i></i></label></div>
  <div class="row"><label>Geschwindigkeit testen</label><span><button class="btn sec" onclick="api('/api/scroll?now=1&amp;color=0&amp;text='+encodeURIComponent('Hallo! ÄÖÜ äöü ß 12:34 ♥'))">▶ Testtext</button> <button class="btn sec" onclick="api('/api/scroll?now=1&amp;color=FFFFFF&amp;text='+encodeURIComponent('IP '+lastIp))">▶ IP-Adresse</button> <button class="btn ico" onclick="stopAll()">■</button></span></div>
 </div>
</section>

<section data-tab="Nacht">
 <div class="card"><h2>Nachtmodus</h2>
  <div class="row"><label>Nachtmodus aktiv</label><label class="sw"><input type="checkbox" data-k="nightOn"><i></i></label></div>
  <div class="row"><label>Beginn</label><input type="time" data-k="nightFrom"></div>
  <div class="row"><label>Ende</label><input type="time" data-k="nightTo"></div>
  <div class="row"><label>Helligkeit Nacht (0 = aus)</label><input type="range" min="0" max="255" data-k="briNight"></div>
  <div class="row"><label>Farbe Uhrzeit nachts</label><input type="color" data-k="colTimeN"></div>
  <div class="row"><label>Nachts keine Laufschrift, Animationen und Stunden-Digitalanzeige</label><label class="sw"><input type="checkbox" data-k="quietNight"><i></i></label></div>
  <div class="row"><label>Nachtansicht 10 Sekunden testen</label><span><button class="btn sec" onclick="testNight()">▶ Testen</button> <button class="btn ico" onclick="stopAll()">■</button></span></div>
 </div>
</section>

<section data-tab="Extra-Wörter">
 <div class="card"><h2>Sofort ein/aus</h2><p class="mut">Antippen schaltet ein Wort dauerhaft ein oder aus – unabhängig von den Zeitplänen.</p><div class="chips" id="extras"></div></div>
 <div class="card"><h2>Farben der Extra-Wörter</h2>
  <p class="mut">Jedes Wort kann eine eigene Farbe haben. ↺ setzt es auf die Standardfarbe zurück.</p>
  <div class="row"><label><b>Standardfarbe</b></label><input type="color" data-k="colExtra"></div>
  <div id="exColors"></div>
 </div>
 <div class="card"><h2>Zeitpläne</h2>
  <p class="mut">Z. B. „MÜLL RAUS BRINGEN“ alle 2 Wochen ab einem Dienstag 18:00–08:00 (am Abend vorher bis zum Morgen danach), „GELBER SACK“ wöchentlich donnerstags, „TERMIN“ monatlich am 15. oder „FRISEUR“ einmalig an einem Datum. Gleiche Von-/Bis-Zeit = ganzer Tag.</p>
  <div id="L_wr"></div>
  <div class="bar"><button class="btn sec" onclick="addRow('wr')">+ Zeitplan</button><button class="btn" onclick="saveList('wr')">Speichern</button></div>
 </div>
 <div class="card"><h2>Urlaub</h2>
  <p class="mut">„URLAUB“ leuchtet im ganzen Zeitraum (erster und letzter Tag eingeschlossen).</p>
  <div id="L_vac"></div>
  <div class="bar"><button class="btn sec" onclick="addRow('vac')">+ Zeitraum</button><button class="btn" onclick="saveList('vac')">Speichern</button></div>
 </div>
 <div class="card"><h2>Feiertage (automatisch)</h2>
  <p class="mut">„FEIERTAG“ leuchtet an jedem gesetzlichen Feiertag deines Bundeslandes – für jedes Jahr automatisch berechnet, auch Ostern, Pfingsten und Buß- und Bettag.</p>
  <div class="row"><label>Bundesland</label><select data-k="holRegion" id="holRegion"></select></div>
  <div class="row"><label>Feiertagsgruß als Laufschrift (jede volle Stunde 9–20 Uhr)</label><label class="sw"><input type="checkbox" data-k="holScroll"><i></i></label></div>
  <div class="row"><label>Testen</label><span><button class="btn sec" onclick="api('/api/preview?sec=10&amp;n=FEIERTAG')">▶ FEIERTAG</button> <button class="btn sec" onclick="testHolGreet()">▶ Gruß</button> <button class="btn ico" onclick="stopAll()">■</button></span></div>
  <div style="font-weight:600;margin:12px 0 2px">Die nächsten Feiertage</div><div id="holList" class="mut"></div>
 </div>
 <div class="card"><h2>Geburtstage</h2>
  <p class="mut">„GEBURTSTAG“ leuchtet am ganzen Tag. Datum als <b>TT.MM.</b> oder mit Geburtsjahr <b>TT.MM.JJJJ</b> – dann wird das Alter genannt.</p>
  <div id="L_bd"></div>
  <div class="bar"><button class="btn sec" onclick="addRow('bd')">+ Geburtstag</button><button class="btn" onclick="saveList('bd')">Speichern</button></div>
  <div class="row" style="margin-top:10px"><label>Glückwunsch als Laufschrift</label><label class="sw"><input type="checkbox" data-k="bdGreet"><i></i></label></div>
  <div class="row"><label>Wiederholen alle … Minuten</label><input type="number" min="5" max="720" data-k="bdEvery"></div>
  <div class="row"><label>Zeitraum</label><span><input type="time" data-k="bdFrom"> – <input type="time" data-k="bdTo"></span></div>
  <div class="row"><label>Animation davor</label><select data-k="bdAnim" id="bdAnim"></select></div>
  <div class="row"><label>Farbe der Laufschrift</label><input type="color" data-k="bdColor"></div>
  <div class="row"><label>Glückwunsch testen</label><span><button class="btn sec" onclick="api('/api/bdtest?name=Max&amp;year=0')">▶ Testen</button> <button class="btn ico" onclick="stopAll()">■</button></span></div>
 </div>
</section>

<section data-tab="Laufschrift &amp; Animationen">
 <div class="card"><h2>Sofort anzeigen</h2>
  <div class="item"><input class="grow" id="nowText" placeholder="Text, z. B. Essen ist fertig! ♥" maxlength="120"><input type="color" id="nowCol" value="#ffffff"><label class="lbl"><input type="checkbox" id="nowRb"> Regenbogen</label><button class="btn" onclick="sendText()">Laufschrift</button></div>
  <div class="item"><select id="nowAnim"></select><input type="color" id="nowACol" value="#ff1e3c"><input type="number" id="nowSec" value="10" min="2" max="300"><span class="lbl">Sek.</span><button class="btn" onclick="sendAnim()">Animation</button><button class="btn ico" onclick="stopAll()">■ Stopp</button></div>
 </div>
 <div class="card"><h2>Zeitplan</h2>
  <p class="mut">Laufschriften und Animationen an bestimmten Tagen, Daten und Uhrzeiten. „alle 0 Min.“ = nur einmal zur Startzeit. Mehrere Einträge zur gleichen Zeit laufen nacheinander (z. B. erst Herz, dann Text).</p>
  <div id="L_sh"></div>
  <div class="bar"><button class="btn sec" onclick="addRow('sh',{type:0})">+ Laufschrift</button><button class="btn sec" onclick="addRow('sh',{type:1})">+ Animation</button><button class="btn" onclick="saveList('sh')">Speichern</button></div>
 </div>
 <div class="card"><h2>Smart-Home-Befehle</h2><p class="mut">Diese Adressen kannst du z. B. aus Home Assistant, ioBroker oder iOS-Kurzbefehlen aufrufen. Mit Passwort: <code>http://admin:PASSWORT@wordclock.local/api/…</code></p>
  <p><code>/api/scroll?text=Hallo&amp;color=FF0000&amp;passes=2</code><br><code>/api/anim?id=0&amp;sec=10</code> <small>(0 Herz, 1 Feuerwerk, 2 Schnee, 3 Regenbogen, 4 Konfetti, 5 Matrix)</small><br><code>/api/digital?sec=10</code><br><code>/api/extra?n=GEBURTSTAG&amp;on=1&amp;color=FFB400</code> <small>(color optional; Leerzeichen im Namen dürfen fehlen, z. B. <code>n=MÜLLRAUSBRINGEN</code>)</small><br><code>/api/holidays?r=2&amp;y=2027</code> <small>(Feiertagsliste)</small><br><code>/api/power?on=0</code> · <code>/api/bri?v=80</code> · <code>/api/stop</code><br><code>/api/settime?epoch=1793520000</code> <small>(Unix-Zeit in Sekunden, z. B. vom steuernden Gerät)</small><br><code>/api/settime?y=2026&amp;mo=11&amp;d=1&amp;h=12&amp;mi=30&amp;s=0</code> <small>(Ortszeit)</small></p></div>
</section>

<section data-tab="System">
 <div class="card"><h2>Zugriffsschutz</h2>
  <p class="mut" id="authState"></p>
  <div class="row"><label>Benutzername</label><input id="aUser" maxlength="32" autocomplete="username"></div>
  <div class="row"><label>Neues Passwort (leer = kein Schutz)</label><input id="aPass" type="password" maxlength="64" autocomplete="new-password"></div>
  <div class="row"><label>Passwort wiederholen</label><input id="aPass2" type="password" maxlength="64" autocomplete="new-password"></div>
  <div class="row"><label class="mut">Mit Passwort fragt der Browser danach nach Benutzername und Passwort.</label><button class="btn" onclick="saveAuth()">Speichern</button></div>
 </div>
 <div class="card"><h2>Offline-Modus</h2>
  <p class="mut">Ohne Heimnetz und Internet: Die Uhr öffnet ein eigenes WLAN. Verbinde dich damit – die Web-Oberfläche öffnet sich (sonst <b>http://192.168.4.1</b>) und übernimmt die Uhrzeit deines Geräts. Nach einem Stromausfall muss die Zeit neu übernommen werden („ZEIT“ und „WLAN“ leuchten dann). Software-Neustarts und Updates überstehen die Zeit.</p>
  <div class="row"><label>Offline-Modus</label><span id="offState" class="mut"></span><button class="btn" id="offBtn" onclick="toggleOffline()">…</button></div>
  <div class="row"><label>Name des eigenen WLANs</label><input id="apName" maxlength="32"></div>
  <div class="row"><label>Passwort (optional, 8–63 Zeichen) – <span id="apPwState"></span></label><input id="apPass" type="password" maxlength="63" placeholder="leer = ohne Passwort"></div>
  <div class="row"><label class="mut">Änderungen wirken nach einem Neustart.</label><button class="btn sec" onclick="saveAp()">Speichern</button></div>
 </div>
 <div class="card"><h2>WLAN (Heimnetz)</h2>
  <div class="row"><label>Verbunden mit</label><span id="curWifi">–</span></div>
  <div class="row"><label>Neues WLAN</label><span><select id="wSsid"><option value="">– bitte suchen –</option></select> <button class="btn ico" onclick="scan()">Suchen</button></span></div>
  <div class="row"><label>oder Name manuell</label><input id="wMan" placeholder="WLAN-Name"></div>
  <div class="row"><label>Passwort</label><input id="wPass" type="password"></div>
  <div class="row"><label class="mut">Die Uhr startet neu. Klappt die Verbindung nicht, öffnet sie wieder „WordClock-Setup“.</label><button class="btn" onclick="saveWifi()">Speichern &amp; verbinden</button></div>
 </div>
 <div class="card"><h2>LED-Ausrichtung</h2>
  <p class="mut">Wenn falsche Buchstaben leuchten: Testbild starten und ändern, bis oben links <b style="color:#e5484d">rot</b>, oben rechts <b style="color:#30a46c">grün</b>, unten links <b style="color:#0a84ff">blau</b> und „ES IST“ richtig leuchtet.</p>
  <div class="row"><label>Erste LED (DIN) von vorne gesehen</label><select data-k="startCorner"><option value="0">oben links</option><option value="1">oben rechts</option><option value="2">unten links</option><option value="3">unten rechts</option></select></div>
  <div class="row"><label>Streifenrichtung</label><select data-k="byColumns"><option value="1">senkrecht (Spalten)</option><option value="0">waagerecht (Zeilen)</option></select></div>
  <div class="row"><label>Zickzack-Verdrahtung</label><label class="sw"><input type="checkbox" data-k="serpentine"><i></i></label></div>
  <div class="row"><label>Testbild</label><span><button class="btn sec" onclick="api('/api/test?on=1')">Start</button> <button class="btn ico" onclick="api('/api/test?on=0')">■ Stopp</button></span></div>
 </div>
 <div class="card"><h2>Zeit</h2>
  <div class="row"><label>Zeitserver</label><input type="text" data-k="ntp"></div>
  <div class="row"><label>Zeitzone (POSIX)</label><input type="text" data-k="tz"></div>
 </div>
 <div class="card"><h2>Firmware-Update über WLAN</h2>
  <p class="mut">Datei <code>WordClock_Update_WLAN.bin</code> (oder in der Arduino IDE: <i>Sketch → Kompilierte Binärdatei exportieren</i> → <code>.ino.bin</code>) hier hochladen. Alternativ direkt aus der Arduino IDE über den Netzwerk-Port „wordclock“.</p>
  <input type="file" id="fw" accept=".bin"> <button class="btn" onclick="upload()">Hochladen</button>
  <p id="upst"></p>
 </div>
 <div class="card"><h2>Wartung</h2>
  <div class="row"><label>Neustart</label><button class="btn sec" onclick="if(confirm('Neu starten?'))api('/api/restart')">Neu starten</button></div>
  <div class="row"><label>WLAN-Daten löschen</label><button class="btn red" onclick="if(confirm('WLAN-Daten löschen und neu einrichten?'))api('/api/wifireset')">Löschen</button></div>
  <div class="row"><label>Alles zurücksetzen</label><button class="btn red" onclick="if(confirm('Alle Einstellungen und Listen löschen?'))api('/api/factory')">Zurücksetzen</button></div>
 </div>
</section>
</main>
<div id="playbar" class="hide"><span id="playwhat"></span><button class="btn red" onclick="stopAll()">■ Stopp</button></div>
<div id="toast"></div>
<script>
const $=s=>document.querySelector(s),$$=s=>[...document.querySelectorAll(s)];
let cfg={},layout=[],extras=[],anims=[],lists={wr:[],vac:[],bd:[],sh:[]};
const hex=n=>'#'+(n>>>0).toString(16).padStart(6,'0'), unhex=s=>parseInt(s.slice(1),16);
const mm=n=>String(Math.floor(n/60)).padStart(2,'0')+':'+String(n%60).padStart(2,'0');
const unmm=s=>{const[a,b]=(s||'0:0').split(':');return(+a)*60+(+b)};
const REASON={2:'Anmeldung abgelaufen',3:'Router hat getrennt',4:'Inaktivität',8:'abgemeldet',15:'Passwort/Schlüssel-Timeout',200:'Signal verloren',201:'WLAN nicht gefunden',202:'Anmeldung fehlgeschlagen',204:'Handshake-Timeout',205:'Verbindung fehlgeschlagen'};
const KINDS=[[0,'Täglich'],[1,'Wöchentlich am'],[4,'Alle … Wochen'],[5,'Monatlich am'],[2,'Jährlich am'],[3,'Einmalig am']],WD=['Mo','Di','Mi','Do','Fr','Sa','So'];
const clean=s=>String(s||'').replace(/[|\n\r]/g,' ');
function toast(t){const e=$('#toast');e.textContent=t;e.classList.add('show');clearTimeout(e._t);e._t=setTimeout(()=>e.classList.remove('show'),1800)}
async function api(u,opt){try{const r=await fetch(u,opt);toast(r.ok?'OK':'Fehler: '+await r.text());return r.ok}catch(e){toast('Keine Verbindung')}}
function el(tag,cls,txt){const e=document.createElement(tag);if(cls)e.className=cls;if(txt!=null)e.textContent=txt;return e}
function sel(opts,val,fn){const s=el('select');opts.forEach((o,i)=>{const op=el('option',null,o);op.value=i;s.append(op)});s.value=val;s.onchange=()=>fn(+s.value);return s}
function inp(type,val,fn,ph){const i=el('input');i.type=type;i.value=val;if(ph)i.placeholder=ph;i.oninput=()=>fn(i.value);return i}
function lbl(t){return el('span','lbl',t)}
// Tabs
const secs=$$('section');secs.forEach((s,i)=>{const b=el('button',null,s.dataset.tab);b.onclick=()=>show(i);$('#nav').append(b)});
function show(i){secs.forEach((s,j)=>s.classList.toggle('hide',i!=j));$$('nav button').forEach((b,j)=>b.classList.toggle('on',i==j));try{localStorage.tab=i}catch(e){}}
let t0=0;try{t0=+localStorage.tab||0}catch(e){}show(t0<secs.length?t0:0);
// Datum: Regel <-> ISO
const today=new Date(),Y=today.getFullYear();
function isoFrom(kind,d){d=+d||0;if((kind==3||kind==4)&&d>19000000)return Math.floor(d/10000)+'-'+String(Math.floor(d/100)%100).padStart(2,'0')+'-'+String(d%100).padStart(2,'0');
 if(kind==2&&d)return Y+'-'+String(Math.floor(d/100)%100).padStart(2,'0')+'-'+String(d%100).padStart(2,'0');return today.toISOString().slice(0,10)}
function dateFrom(kind,iso){const[y,m,d]=(iso||'').split('-').map(Number);if(!y||kind<2)return 0;return kind==2?m*100+d:y*10000+m*100+d}
// Regel <-> Felder: mask = Wochentage (1) bzw. Wochenabstand (4), date = Datum bzw. Monatstag (5)
function ruleIn(o,kind,mask,date){o.kind=kind;o.mask=kind==1?mask:0;o.weeks=kind==4?(mask||2):2;o.day=kind==5?(date||1):today.getDate();o.iso=isoFrom(kind,date);return o}
function ruleOut(o){return[o.kind,o.kind==1?o.mask:o.kind==4?o.weeks:0,o.kind==5?o.day:dateFrom(o.kind,o.iso)]}
function ymdToIso(d){d=+d;return d?Math.floor(d/10000)+'-'+String(Math.floor(d/100)%100).padStart(2,'0')+'-'+String(d%100).padStart(2,'0'):''}
function isoToYmd(s){return +(s||'').replace(/-/g,'')||0}
// Regel-Editor (Täglich / Wöchentlich / Alle N Wochen / Monatlich / Jährlich / Einmalig)
function ruleUI(o){
 const w=el('span');w.style.cssText='display:inline-flex;gap:6px;flex-wrap:wrap;align-items:center';
 const days=el('span','days');WD.forEach((d,i)=>{const b=el('button','day'+((o.mask>>i)&1?' on':''),d);b.type='button';b.onclick=()=>{o.mask^=1<<i;b.classList.toggle('on')};days.append(b)});
 const dt=inp('date',o.iso,v=>o.iso=v);
 const wk=Object.assign(inp('number',o.weeks,v=>o.weeks=Math.max(2,Math.min(8,+v||2))),{min:2,max:8}),wkl=lbl('Wochen, ab');
 const md=Object.assign(inp('number',o.day,v=>o.day=Math.max(1,Math.min(31,+v||1))),{min:1,max:31}),mdl=lbl('. des Monats');
 const s=el('select');KINDS.forEach(([v,t])=>{const op=el('option',null,t);op.value=v;s.append(op)});s.value=o.kind;s.onchange=()=>{o.kind=+s.value;upd()};
 function upd(){days.classList.toggle('hide',o.kind!=1);dt.classList.toggle('hide',![2,3,4].includes(o.kind));
  [wk,wkl].forEach(e=>e.classList.toggle('hide',o.kind!=4));[md,mdl].forEach(e=>e.classList.toggle('hide',o.kind!=5))}
 w.append(s,days,wk,wkl,md,mdl,dt);upd();return w}
function timeUI(o){const w=el('span');w.style.cssText='display:inline-flex;gap:4px;align-items:center';
 w.append(lbl('von'),inp('time',mm(o.from),v=>o.from=unmm(v)),lbl('bis'),inp('time',mm(o.to),v=>o.to=unmm(v)));return w}
// Listen: Parser, Zeilen-Editoren, Serialisierer
const P={
 wr:l=>{const f=l.split('|');return ruleIn({word:+f[0],from:+f[4],to:+f[5]},+f[1],+f[2],+f[3])},
 vac:l=>{const f=l.split('|');return{from:ymdToIso(f[0]),to:ymdToIso(f[1])}},
 bd:l=>{const f=l.split('|');const d=+f[1];return{name:f[0],date:String(d%100).padStart(2,'0')+'.'+String(Math.floor(d/100)).padStart(2,'0')+'.'+(+f[2]?f[2]:'')}},
 sh:l=>{const f=l.split('|');return ruleIn({type:+f[0],anim:+f[1],color:+f[2],from:+f[6],to:+f[7],every:+f[8],dur:+f[9],text:f.slice(10).join(' ')},+f[3],+f[4],+f[5])}
};
const D={wr:ruleIn({word:2,from:0,to:0},1,0,0),vac:{from:'',to:''},bd:{name:'',date:''},
 sh:ruleIn({type:0,anim:0,color:0xFFFFFF,from:480,to:1200,every:60,dur:1,text:''},0,0,0)};
const S={
 wr:o=>[o.word,...ruleOut(o),o.from,o.to].join('|'),
 vac:o=>isoToYmd(o.from)+'|'+isoToYmd(o.to),
 bd:o=>{const m=String(o.date).trim().match(/^(\d{1,2})\.(\d{1,2})\.?(\d{4})?$/);if(!m)throw'Datum „'+o.date+'“ bei '+(o.name||'?')+' bitte als TT.MM. eingeben';return clean(o.name)+'|'+(+m[2]*100+ +m[1])+'|'+(m[3]||0)},
 sh:o=>[o.type,o.anim,o.color,...ruleOut(o),o.from,o.to,o.every,o.dur,clean(o.text)].join('|')
};
const ROW={
 wr:o=>{const r=[];const ws=el('select');extras.forEach((n,i)=>{const op=el('option',null,n);op.value=i;ws.append(op)});ws.value=o.word;ws.onchange=()=>o.word=+ws.value;
  r.push(ws,ruleUI(o),timeUI(o),tbtn(()=>'/api/preview?sec=10&mask='+(1<<o.word)));return r},
 vac:o=>[lbl('vom'),inp('date',o.from,v=>o.from=v),lbl('bis'),inp('date',o.to,v=>o.to=v),tbtn(()=>'/api/preview?sec=10&n=URLAUB')],
 bd:o=>[Object.assign(inp('text',o.name,v=>o.name=v,'Name'),{className:'grow',maxLength:24}),inp('text',o.date,v=>o.date=v,'TT.MM. oder TT.MM.JJJJ'),
  tbtn(()=>{const m=String(o.date).match(/(\d{4})\s*$/);return '/api/bdtest?name='+encodeURIComponent(o.name||'Max')+'&year='+(m?m[1]:0)})],
 sh:o=>{const r=[];
  if(o.type==0){const t=inp('text',o.text,v=>o.text=v,'Laufschrift-Text');t.className='grow';t.maxLength=120;r.push(t);
   const rb=el('input');rb.type='checkbox';rb.checked=!o.color;const c=inp('color',hex(o.color||0xFFFFFF),v=>{o.color=unhex(v)||1;rb.checked=false});
   rb.onchange=()=>{o.color=rb.checked?0:unhex(c.value)||1};const l=el('label','lbl');l.append(rb,' Regenbogen');r.push(c,l)}
  else{const a=sel(anims,o.anim,v=>o.anim=v);const c=inp('color',hex(o.color||0xFF1E3C),v=>o.color=unhex(v));if(!o.color)o.color=0xFF1E3C;r.push(a,c)}
  const grp=(...a)=>{const g=el('span');g.style.cssText='display:inline-flex;gap:4px;align-items:center';g.append(...a);return g};
  r.push(ruleUI(o),timeUI(o),grp(lbl('alle'),Object.assign(inp('number',o.every,v=>o.every=+v),{min:0,max:1440}),lbl('Min.')),
   grp(Object.assign(inp('number',o.dur||1,v=>o.dur=+v),{min:1,max:600}),lbl(o.type==0?'Durchläufe':'Sek.')));
  const pl=el('button','btn ico','▶');pl.title='Jetzt testen';pl.onclick=()=>api('/api/play',{method:'POST',body:S.sh(o)});r.push(pl);return r}
};
function renderList(k){const box=$('#L_'+k);box.innerHTML='';
 if(!lists[k].length)box.append(el('p','mut','Noch keine Einträge.'));
 lists[k].forEach((o,i)=>{const it=el('div','item');ROW[k](o).forEach(x=>it.append(x));const del=el('button','btn ico','✕');del.title='Löschen';del.onclick=()=>{lists[k].splice(i,1);renderList(k)};it.append(del);box.append(it)})}
function addRow(k,extra){lists[k].push(Object.assign(JSON.parse(JSON.stringify(D[k])),extra||{}));renderList(k)}
async function saveList(k){let body;try{body=lists[k].map(S[k]).join('\n')}catch(e){return toast(e)}
 if(body.length>3800)return toast('Liste zu lang – bitte Einträge kürzen');
 if(await api('/api/list?k='+k,{method:'POST',body}))toast('Gespeichert')}
// Einstellungen
async function load(){
 const d=await (await fetch('/api/config')).json();cfg=d.cfg;layout=d.layout;extras=d.extras;anims=d.anims;
 $('#ver').textContent='v'+d.version;
 const ba=$('#bdAnim');ba.innerHTML='<option value="255">keine</option>';anims.forEach((n,i)=>{const o=el('option',null,n);o.value=i;ba.append(o)});
 const hr=$('#holRegion');hr.innerHTML='';(d.regions||[]).forEach((n,i)=>{const o=el('option',null,n);o.value=i;hr.append(o)});
 const na=$('#nowAnim');na.innerHTML='';anims.forEach((n,i)=>{const o=el('option',null,n);o.value=i;na.append(o)});
 $$('[data-k]').forEach(e=>{const k=e.dataset.k,v=cfg[k];
  if(e.type=='checkbox')e.checked=!!v;else if(e.type=='color')e.value=hex(v);else if(e.type=='time')e.value=mm(v);
  else if(e.tagName=='SELECT')e.value=String(typeof v=='boolean'?+v:v);else e.value=v;
  e.onchange=()=>save(e);if(e.type=='range')e.oninput=()=>save(e,true)});
 const ex=$('#extras');ex.innerHTML='';
 const dots=[],exCol=i=>hex(cfg.exColors[i]||cfg.colExtra);
 extras.forEach((n,i)=>{const c=el('span','chip'+((cfg.extrasMask>>>i)&1?' on':''));const dt=el('span','dot');dt.style.background=exCol(i);dots[i]=dt;c.append(dt,n);
  c.onclick=async()=>{const on=!c.classList.contains('on');await fetch('/api/extra?i='+i+'&on='+(on?1:0));c.classList.toggle('on',on)};ex.append(c)});
 const xc=$('#exColors');xc.innerHTML='';
 extras.forEach((n,i)=>{const r=el('div','row'),st=el('span','lbl',cfg.exColors[i]?'':'Standard'),c=el('input'),rs=el('button','btn ico','↺');
  c.type='color';c.value=exCol(i);rs.title='Standardfarbe verwenden';
  c.onchange=async()=>{if(c.value=='#000000'){c.value=exCol(i);return toast('Schwarz wäre unsichtbar – bitte andere Farbe')}
   cfg.exColors[i]=unhex(c.value);if(await api('/api/extra?i='+i+'&color='+c.value.slice(1))){st.textContent='';dots[i].style.background=c.value}};
  rs.onclick=async()=>{cfg.exColors[i]=0;if(await api('/api/extra?i='+i+'&color=0')){c.value=exCol(i);st.textContent='Standard';dots[i].style.background=exCol(i)}};
  const g=el('span');g.style.cssText='display:inline-flex;gap:8px;align-items:center';g.append(st,c,rs,tbtn('/api/preview?sec=10&mask='+(1<<i)));r.append(el('label',null,n),g);xc.append(r)});
 const g=$('#grid');g.innerHTML='';layout.forEach(row=>[...row].forEach(ch=>g.append(el('span',null,ch))));
 for(const k in lists){lists[k]=(d.lists[k]||'').split('\n').filter(x=>x.trim()).map(P[k]);renderList(k)}
 $('#holRegion').addEventListener('change',()=>setTimeout(loadHol,400));loadHol();
 $('#aUser').value=cfg.adminUser||'admin';$('#aPass').value=$('#aPass2').value='';
 $('#authState').innerHTML=cfg.authOn?'🔒 Geschützt – Anmeldung als <b>'+cfg.adminUser+'</b> erforderlich.':'🔓 Kein Passwort gesetzt – jeder im WLAN kann die Uhr bedienen.';
 $('#offState').textContent=cfg.offline?'aktiv – eigenes WLAN „'+cfg.apName+'“':'aus – Heimnetz';
 $('#offBtn').textContent=cfg.offline?'Ausschalten':'Einschalten';$('#apName').value=cfg.apName||'';$('#apPwState').textContent=cfg.apHasPass?'derzeit mit Passwort':'derzeit ohne Passwort';
 const n=new Date(),p2=x=>String(x).padStart(2,'0');$('#mDate').value=n.getFullYear()+'-'+p2(n.getMonth()+1)+'-'+p2(n.getDate());$('#mTime').value=n.toTimeString().slice(0,8);
}
let saveT;
function save(e,deb){const k=e.dataset.k;let v;
 if(e.type=='checkbox')v=e.checked?1:0;else if(e.type=='color')v=unhex(e.value);else if(e.type=='time')v=unmm(e.value);else v=e.value;
 $$('[data-k="'+k+'"]').forEach(o=>{if(o!==e){if(o.type=='checkbox')o.checked=!!v;else if(o.type!='color'&&o.type!='time')o.value=v}});
 const send=()=>fetch('/api/set?'+k+'='+encodeURIComponent(v)).then(r=>{if(!deb)toast(r.ok?'Gespeichert':'Fehler')});
 if(deb){clearTimeout(saveT);saveT=setTimeout(send,150)}else send()}
function sendText(){const t=$('#nowText').value.trim();if(!t)return toast('Bitte Text eingeben');
 const c=$('#nowRb').checked?'0':$('#nowCol').value.slice(1);api('/api/scroll?now=1&passes=1&color='+c+'&text='+encodeURIComponent(t))}
function sendAnim(){api('/api/anim?now=1&id='+$('#nowAnim').value+'&sec='+$('#nowSec').value+'&color='+$('#nowACol').value.slice(1))}
async function scan(){toast('Suche WLANs…');try{const l=await (await fetch('/api/scan')).json();const s=$('#wSsid');s.innerHTML='';
 l.forEach(n=>{const o=el('option',null,n.s+' ('+n.r+' dBm)');o.value=n.s;s.append(o)});toast(l.length+' Netze gefunden')}catch(e){toast('Suche fehlgeschlagen')}}
async function saveWifi(){const s=$('#wMan').value.trim()||$('#wSsid').value;if(!s)return toast('Bitte WLAN wählen');
 if(!confirm('Mit „'+s+'“ verbinden? Die Uhr startet neu.'))return;
 const fd=new URLSearchParams();fd.append('s',s);fd.append('p',$('#wPass').value);
 try{await fetch('/wifi',{method:'POST',body:fd})}catch(e){}toast('Gespeichert – Uhr startet neu')}
// Uhrzeit stellen
const fmt=ms=>new Date(ms).toLocaleString('de-DE',{day:'2-digit',month:'2-digit',year:'numeric',hour:'2-digit',minute:'2-digit',second:'2-digit'});
async function syncTime(manual){const ok=await fetch('/api/settime?src=dev&epoch='+Math.round(Date.now()/1000)).then(r=>r.ok).catch(()=>false);
 if(manual||ok)toast(ok?'Uhrzeit übernommen':'Fehler beim Stellen')}
function setManual(){const d=$('#mDate').value,t=$('#mTime').value;if(!d||!t)return toast('Datum und Uhrzeit eingeben');
 const[y,mo,dd]=d.split('-'),[h,mi,s]=(t+':00').split(':');api('/api/settime?y='+y+'&mo='+(+mo)+'&d='+(+dd)+'&h='+(+h)+'&mi='+(+mi)+'&s='+(+s||0))}
async function toggleOffline(){const on=!cfg.offline;
 if(!confirm(on?'Offline-Modus einschalten? Die Uhr startet neu und öffnet das WLAN „'+(cfg.apName||'WordClock')+'“. Verbinde dich danach damit.':'Offline-Modus ausschalten? Die Uhr startet neu und verbindet sich wieder mit dem Heimnetz.'))return;
 try{await fetch('/api/offline?on='+(on?1:0))}catch(e){}toast('Uhr startet neu…')}
async function saveAp(){const n=$('#apName').value.trim(),p=$('#apPass').value;if(p&&p.length<8)return toast('Passwort mindestens 8 Zeichen');
 if(await api('/api/set?apName='+encodeURIComponent(n)+'&apPass='+encodeURIComponent(p)))toast(p?'Gespeichert (mit Passwort) – wirkt nach Neustart':'Gespeichert (ohne Passwort) – wirkt nach Neustart')}
let autoSynced=false;
function tbtn(url){const b=el('button','btn ico','▶');b.type='button';b.title='Auf der Uhr testen';b.onclick=()=>api(typeof url=='function'?url():url);return b}
function stopAll(){api('/api/stop')}
let nextHol=null;
async function loadHol(){const r=$('#holRegion').value,box=$('#holList');nextHol=null;
 if(!+r){box.textContent='Kein Bundesland gewählt – FEIERTAG leuchtet nicht automatisch.';return}
 try{const l=await (await fetch('/api/holidays?r='+r+'&y='+Y)).json();const t0=new Date();t0.setHours(0,0,0,0);
  const up=l.filter(h=>new Date(h.d+'T00:00')>=t0).slice(0,8);nextHol=up[0]||null;
  box.innerHTML=up.map(h=>'<div class="row"><label>'+h.n+'</label><span>'+new Date(h.d+'T00:00').toLocaleDateString('de-DE',{weekday:'short',day:'2-digit',month:'2-digit',year:'numeric'})+'</span></div>').join('')}
 catch(e){box.textContent='Feiertage konnten nicht geladen werden.'}}
function testHolGreet(){if(!nextHol)return toast('Bitte zuerst ein Bundesland wählen');
 api('/api/scroll?now=1&color='+hex(cfg.exColors[4]||cfg.colExtra).slice(1)+'&text='+encodeURIComponent(nextHol.g))}
async function saveAuth(){const u=$('#aUser').value.trim(),p=$('#aPass').value;
 if(!u)return toast('Bitte Benutzernamen eingeben');if(p!==$('#aPass2').value)return toast('Passwörter stimmen nicht überein');
 if(!p&&!confirm('Ohne Passwort kann jeder im WLAN die Uhr bedienen. Trotzdem speichern?'))return;
 const b=new URLSearchParams();b.append('u',u);b.append('p',p);
 if(await api('/api/auth',{method:'POST',body:b})){toast(p?'Geschützt – bitte neu anmelden':'Zugriffsschutz ausgeschaltet');setTimeout(()=>location.reload(),1500)}}
function testNight(){if(+cfg.briNight===0)toast('Hinweis: Nachthelligkeit ist 0 – die LEDs sind nachts aus');api('/api/preview?night=1&sec=10')}
let lastIp='';
async function poll(){
 try{const d=await (await fetch('/api/state')).json();lastIp=d.ip||'';
  $('#playbar').classList.toggle('hide',!d.busy);$('#playwhat').textContent=d.busy?'▶ '+d.what:'';
  if(d.offline&&cfg.autoTime&&!autoSynced&&(!d.epoch||Math.abs(d.epoch*1000-Date.now())>3000)){autoSynced=true;await syncTime(false)}
  $('#tClock').textContent=d.epoch?fmt(d.epoch*1000):'nicht gestellt';$('#tDev').textContent=fmt(Date.now());$('#tSrc').textContent=d.tsrc||'–';
  $('#clock').textContent=d.time||'Zeit wird geholt…';$('#curWifi').textContent=d.ssid+' ('+d.rssi+' dBm)';
  const sp=$$('#grid span');for(let i=0;i<256&&sp.length;i++){const c=d.px.substr(i*6,6);sp[i].style.color=c=='000000'?'#262626':'#'+c;sp[i].style.textShadow=c=='000000'?'none':'0 0 6px #'+c}
  $('#status').innerHTML=[['WLAN',d.ssid+' ('+d.rssi+' dBm)'],['IP-Adresse',d.ip],['Modus',d.mode],['Laufzeit',Math.floor(d.up/3600)+' h '+Math.floor(d.up%3600/60)+' min'],['Freier Speicher',Math.round(d.heap/1024)+' kB'],
   ['WLAN-Abbrüche seit Start',d.drops?d.drops+' (zuletzt vor '+d.dropAgo+' min, Grund '+d.reason+' – '+(REASON[d.reason]||'sonstiger')+')':'keine']]
   .map(r=>'<div class="row"><label>'+r[0]+'</label><span>'+r[1]+'</span></div>').join('');
 }catch(e){}
 setTimeout(poll,1000)}
function upload(){const f=$('#fw').files[0];if(!f)return toast('Bitte Datei wählen');
 const x=new XMLHttpRequest(),fd=new FormData();fd.append('fw',f);
 x.upload.onprogress=e=>$('#upst').textContent='Hochladen: '+Math.round(e.loaded/e.total*100)+' %';
 x.onload=()=>{$('#upst').textContent=x.status==200?'Fertig – die Uhr startet neu…':'Fehler: '+x.responseText;if(x.status==200)setTimeout(()=>location.reload(),10000)};
 x.open('POST','/update');x.send(fd)}
load().then(poll);
</script></body></html>)HTML";

const char SETUP_HTML[] PROGMEM = R"HTML(<!doctype html>
<html lang="de"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>WordClock einrichten</title>
<style>body{font:16px system-ui,sans-serif;background:#121216;color:#eee;margin:0;padding:20px}
.c{max-width:420px;margin:auto;background:#1c1c22;border-radius:14px;padding:20px}
h1{font-size:20px;margin-top:0}select,input{width:100%;padding:10px;margin:6px 0 14px;border-radius:8px;border:1px solid #333;background:#121216;color:#eee;font-size:16px;box-sizing:border-box}
button{width:100%;padding:12px;border:0;border-radius:9px;background:#0a84ff;color:#fff;font-size:16px}small{color:#999}</style></head>
<body><div class="c"><h1>WordClock einrichten</h1>
<form method="POST" action="/wifi">
<label>WLAN</label><select name="s" id="s"><option>Suche läuft…</option></select>
<small>Oder Name manuell eingeben:</small><input name="m" placeholder="WLAN-Name (optional)">
<label>Passwort</label><input name="p" type="password">
<button>Speichern und verbinden</button></form>
<p><small>Danach startet die Uhr neu, zeigt ihre IP-Adresse als Laufschrift und ist unter <b>http://wordclock.local</b> erreichbar.</small></p>
<hr style="border:0;border-top:1px solid #333;margin:18px 0">
<p><small>Kein Heimnetz vorhanden? Die Uhr kann auch ganz ohne Internet laufen. Sie öffnet dann ihr eigenes offenes WLAN „WordClock“ (ohne Passwort) und übernimmt die Uhrzeit von deinem Handy oder PC.</small></p>
<button type="button" style="background:#444" onclick="if(confirm('Offline-Modus starten? Danach mit dem WLAN „WordClock“ verbinden.'))fetch('/api/offline?on=1').then(()=>document.body.innerHTML='<p style=padding:30px>Uhr startet neu. Bitte mit dem WLAN <b>WordClock</b> verbinden (kein Passwort nötig) und http://192.168.4.1 öffnen.</p>')">Ohne Heimnetz nutzen (Offline-Modus)</button></div>
<script>fetch('/api/scan').then(r=>r.json()).then(l=>{const s=document.getElementById('s');s.innerHTML='';l.forEach(n=>{const o=document.createElement('option');o.value=n.s;o.textContent=n.s+' ('+n.r+' dBm)';s.appendChild(o)})})</script>
</body></html>)HTML";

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

void handleSet() {
  bool timeChanged = false;
  for (int i = 0; i < server.args(); i++) {
    String k = server.argName(i), v = server.arg(i);
    long n = v.toInt();
    if      (k == "colTime")    cfg.colTime = n;
    else if (k == "colBg")      cfg.colBg = n;
    else if (k == "colExtra")   cfg.colExtra = n;
    else if (k == "colTimeN")   cfg.colTimeN = n;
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
    else if (k == "rainbow")    cfg.rainbow = n;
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
    else if (k == "bdColor")    cfg.bdColor = n;
    else if (k == "startCorner")cfg.startCorner = constrain(n, 0, 3);
    else if (k == "byColumns")  cfg.byColumns = n;
    else if (k == "serpentine") cfg.serpentine = n;
    else if (k == "ntp")        { cfg.ntp = v; timeChanged = true; }
    else if (k == "tz")         { cfg.tz = v;  timeChanged = true; }
    else if (k == "autoTime")   cfg.autoTime = n;
    else if (k == "holRegion")  cfg.holRegion = constrain(n, 0, NUM_REGIONS - 1);
    else if (k == "holScroll")  cfg.holScroll = n;
    else if (k == "apName")     { v.trim(); if (v.length() >= 1 && v.length() <= 32) cfg.apName = v; }
    else if (k == "apPass")     { if (v.length() == 0 || (v.length() >= 8 && v.length() <= 63)) cfg.apPass = v;   // leer = offen
                                  else { server.send(400, "text/plain", "Passwort: leer oder 8 bis 63 Zeichen"); return; } }
  }
  saveConfig();
  if (timeChanged) applyTime();
  requestRedraw();
  server.send(200, "text/plain", "OK");
}

void handleList() {
  String k = server.arg("k"), body = server.arg("plain");
  if (body.length() > 3800) { server.send(413, "text/plain", "Liste zu lang"); return; }
  const char* key;
  if      (k == "wr")  { rawWr = body;  key = "Lwr"; }
  else if (k == "vac") { rawVac = body; key = "Lvac"; }
  else if (k == "bd")  { rawBd = body;  key = "Lbd"; }
  else if (k == "sh")  { rawSh = body;  key = "Lsh"; }
  else { server.send(400, "text/plain", "Unbekannte Liste"); return; }
  prefs.begin("wc", false); prefs.putString(key, body); prefs.end();
  parseLists();
  requestRedraw();
  server.send(200, "text/plain", "OK");
}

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
  if (!cfg.offline && t.tm_year > 120 && strcmp(timeSource, "keine") == 0) timeSource = "Internet (NTP)";
  j += ",\"offline\":" + String(cfg.offline);
  j += ",\"epoch\":" + String((long)(t.tm_year > 120 ? time(nullptr) : 0));
  j += ",\"tsrc\":\"" + String(timeSource) + "\"";
  j += ",\"mode\":\"" + String(m) + "\"";
  j += ",\"up\":" + String(millis() / 1000);
  j += ",\"heap\":" + String(ESP.getFreeHeap());
  String what = "";
  if (mode == MODE_TEST) what = "LED-Testbild";
  else if (playing) {
    if (cur.type == P_TEXT) what = "Laufschrift „" + cur.text + "“";
    else if (cur.type == P_ANIM) what = String("Animation ") + (cur.anim < NUM_ANIMS ? ANIM_NAMES[cur.anim] : "");
    else if (cur.type == P_DIGI) what = "Digitalanzeige";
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

String normWord(String s) { s.replace(" ", ""); s.toUpperCase(); return s; }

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
  saveConfig(); requestRedraw();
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
    "<meta charset='utf-8'><body style='font:18px system-ui;padding:30px'>Gespeichert. Die Uhr verbindet sich jetzt mit <b>" + s +
    "</b> und zeigt danach ihre IP-Adresse als Laufschrift.<br><br>Erreichbar unter <b>http://wordclock.local</b></body>");
  delay(1500);
  ESP.restart();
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
bool authOk() {
  if (cfg.adminPass.length() == 0) return true;
  if (server.authenticate(cfg.adminUser.c_str(), cfg.adminPass.c_str())) return true;
  server.requestAuthentication(BASIC_AUTH, "WordClock", "Anmeldung erforderlich");
  return false;
}

void secOn(const char* uri, HTTPMethod m, std::function<void()> fn) {
  server.on(uri, m, [fn]() { if (authOk()) fn(); });
}

void secOn(const char* uri, HTTPMethod m, std::function<void()> fn, std::function<void()> ufn) {
  server.on(uri, m, [fn]() { if (authOk()) fn(); }, ufn);
}

bool uploadAllowed = false;   // Firmware-Upload nur nach erfolgreicher Anmeldung

void setupWeb() {
  secOn("/", HTTP_GET, []() {
    if (mode == MODE_SETUP_AP) server.send_P(200, "text/html; charset=utf-8", SETUP_HTML);
    else server.send_P(200, "text/html; charset=utf-8", INDEX_HTML);
  });
  secOn("/ui", HTTP_GET, []() { server.send_P(200, "text/html; charset=utf-8", INDEX_HTML); });
  secOn("/api/config", HTTP_GET, handleConfig);
  secOn("/api/set", HTTP_GET, handleSet);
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
    if (id < 0 || id >= NUM_ANIMS) { server.send(400, "text/plain", "id 0-5"); return; }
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
  secOn("/api/stop", HTTP_GET, []() {       // stoppt alles: Laufschrift, Animation, Vorschau, Testbild
    stopPlay();
    if (mode == MODE_TEST) mode = MODE_CLOCK;
    requestRedraw();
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
    server.send(200, "text/plain", "OK");
  });
  secOn("/api/offline", HTTP_GET, []() {
    cfg.offline = server.arg("on").toInt();
    saveConfig();
    server.send(200, "text/plain", "OK");
    delay(800);
    ESP.restart();
  });
  secOn("/api/power", HTTP_GET, []() {
    cfg.power = server.arg("on").toInt(); saveConfig(); server.send(200, "text/plain", "OK");
  });
  secOn("/api/bri", HTTP_GET, []() {
    cfg.briDay = constrain(server.arg("v").toInt(), 1, 255); saveConfig(); server.send(200, "text/plain", "OK");
  });
  secOn("/api/test", HTTP_GET, []() {
    if (server.arg("on").toInt()) { stopPlay(); mode = MODE_TEST; testStep = 0; testTimer = millis(); }
    else { mode = MODE_CLOCK; requestRedraw(); }
    server.send(200, "text/plain", "OK");
  });
  secOn("/api/restart", HTTP_GET, []() { server.send(200, "text/plain", "OK"); delay(500); ESP.restart(); });
  secOn("/api/wifireset", HTTP_GET, []() {
    cfg.ssid = ""; cfg.pass = ""; saveConfig();
    server.send(200, "text/plain", "OK"); delay(500); ESP.restart();
  });
  secOn("/api/factory", HTTP_GET, []() {
    prefs.begin("wc", false); prefs.clear(); prefs.end();
    server.send(200, "text/plain", "OK"); delay(500); ESP.restart();
  });

  // Firmware-Update über den Browser
  secOn("/update", HTTP_POST, []() {
    bool ok = !Update.hasError();
    server.send(ok ? 200 : 500, "text/plain", ok ? "OK" : Update.errorString());
    if (ok) { delay(800); ESP.restart(); }
    mode = MODE_CLOCK; requestRedraw();
  }, []() {
    HTTPUpload& up = server.upload();
    if (up.status == UPLOAD_FILE_START) {
      uploadAllowed = cfg.adminPass.length() == 0 ||
                      server.authenticate(cfg.adminUser.c_str(), cfg.adminPass.c_str());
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
      Update.end(true);
    }
  });

  server.onNotFound([]() {
    if (mode == MODE_SETUP_AP || cfg.offline) {   // Handy öffnet die Seite automatisch
      server.sendHeader("Location", "http://192.168.4.1/", true);
      server.send(302, "text/plain", "");
    } else {
      server.send(404, "text/plain", "Nicht gefunden");
    }
  });

  const char* hdrs[] = { "Content-Length" };
  server.collectHeaders(hdrs, 1);
  server.begin();
}

// ---------------------------------------------------------------------------
// WLAN
// ---------------------------------------------------------------------------
void startSetupAP() {
  mode = MODE_SETUP_AP;
  WiFi.disconnect(true);
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(AP_SSID);                // offenes WLAN ohne Passwort
  dns.start(53, "*", WiFi.softAPIP());
  Serial.printf("Einrichtungs-WLAN '%s' (ohne Passwort) aktiv, http://%s\n",
                AP_SSID, WiFi.softAPIP().toString().c_str());
}

// Offline-Modus: eigenes WLAN, kein Heimnetz, kein Internet
void startOfflineAP() {
  mode = MODE_CLOCK;
  WiFi.persistent(false);
  WiFi.mode(WIFI_AP_STA);            // STA bleibt unverbunden, nur damit "WLAN suchen" funktioniert
  WiFi.softAP(cfg.apName.c_str(), cfg.apPass.length() ? cfg.apPass.c_str() : nullptr);   // ohne Passwort = offen
  WiFi.setSleep(false);
  dns.start(53, "*", WiFi.softAPIP());
  MDNS.begin(HOSTNAME);
  MDNS.addService("http", "tcp", 80);
  setupArduinoOTA();
  applyTime();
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

// mDNS (wordclock.local) und Arduino-OTA nach einer Wiederverbindung neu anmelden
void restartMdns() {
  MDNS.end();
  if (MDNS.begin(HOSTNAME)) {
    MDNS.addService("http", "tcp", 80);
    MDNS.enableArduino(3232, true);
  }
}

// Wird im loop() aufgerufen, solange die Uhr im Normalbetrieb ist
void wifiWatchdog() {
  unsigned long now = millis();
  bool connected = WiFi.status() == WL_CONNECTED;

  if (connected) {
    if (wifiLostSince) {
      Serial.printf("WLAN wieder verbunden nach %lu s\n", (now - wifiLostSince) / 1000);
      wifiLostSince = 0; wifiStage = 0;
    }
    if (wifiGotIp) { wifiGotIp = false; restartMdns(); }
    return;
  }

  if (!wifiLostSince) {                       // gerade getrennt
    wifiLostSince = now; wifiLastDrop = now; wifiDropCount++;
    wifiStage = 0;
    Serial.printf("WLAN getrennt, Grund %u\n", wifiLastReason);
    return;                                   // erst der automatischen Wiederverbindung Zeit geben
  }

  unsigned long lost = now - wifiLostSince;
  static unsigned long lastAction = 0;

  // Stufe 1: nach 30 s alle 30 s sauber neu verbinden
  if (lost > 30000UL && lost < 10UL * 60000UL && now - lastAction > 30000UL) {
    lastAction = now; wifiStage = 1;
    Serial.println("WLAN: neuer Verbindungsversuch");
    WiFi.disconnect(false, false);
    WiFi.begin(cfg.ssid.c_str(), cfg.pass.c_str());
  }
  // Stufe 2: nach 10 min den WLAN-Treiber komplett neu starten (alle 2 min)
  else if (lost >= 10UL * 60000UL && lost < 30UL * 60000UL && now - lastAction > 120000UL) {
    lastAction = now; wifiStage = 2;
    Serial.println("WLAN: Treiber-Neustart");
    WiFi.disconnect(true, false);
    WiFi.mode(WIFI_OFF);
    delay(300);
    startWifiSta();
  }
  // Stufe 3: nach 30 min Neustart der ganzen Uhr (Einstellungen bleiben erhalten)
  else if (lost >= 30UL * 60000UL) {
    Serial.println("WLAN: seit 30 min weg -> Neustart");
    delay(200);
    ESP.restart();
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
void setupArduinoOTA() {
  ArduinoOTA.setHostname(HOSTNAME);
  ArduinoOTA.setPassword(OTA_PASS);
  ArduinoOTA.setMdnsEnabled(false);
  ArduinoOTA.onStart([]() { stopPlay(); mode = MODE_UPDATE; updatePct = 0; });
  ArduinoOTA.onProgress([](unsigned int done, unsigned int total) {
    updatePct = total ? (done * 100UL / total) : 0;
    buildStatusScreen(); render();
  });
  ArduinoOTA.onError([](ota_error_t err) {
    Serial.printf("OTA-Fehler %u\n", err);
    mode = MODE_CLOCK; requestRedraw();
  });
  ArduinoOTA.begin();
  MDNS.enableArduino(3232, true);
}

// ---------------------------------------------------------------------------
// Setup & Loop
// ---------------------------------------------------------------------------
void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println("\nWordClock 16x16 – Firmware " FW_VERSION);

  loadConfig();
  strip.begin();
  strip.clear();
  strip.show();
  for (int i = 0; i < NUM_LEDS; i++) { target[i] = 0; shown[i] = 0; }
  randomSeed(esp_random());
  randomColor = hsvColor(random(65536));

  if (cfg.offline) {
    startOfflineAP();
  } else if (connectWifi()) {
    mode = MODE_CLOCK;
    MDNS.begin(HOSTNAME);
    MDNS.addService("http", "tcp", 80);
    setupArduinoOTA();
    applyTime();
    if (cfg.showIp) enqueue(P_TEXT, 0, 0xFFFFFF, 1, "IP " + WiFi.localIP().toString());
    wifiGotIp = false;   // erste Verbindung: mDNS ist schon gestartet
  } else {
    startSetupAP();
  }
  setupWeb();
}

void loop() {
  server.handleClient();
  if (mode != MODE_SETUP_AP && mode != MODE_CONNECTING) ArduinoOTA.handle();

  if (mode == MODE_SETUP_AP) {
    dns.processNextRequest();
    static unsigned long lastRetry = millis();
    if (cfg.ssid.length() && millis() - lastRetry > 120000) {
      lastRetry = millis();
      WiFi.begin(cfg.ssid.c_str(), cfg.pass.c_str());
    }
    if (cfg.ssid.length() && WiFi.status() == WL_CONNECTED) ESP.restart();
  }

  if (cfg.offline) dns.processNextRequest();
  else if (mode == MODE_CLOCK || mode == MODE_TEST) wifiWatchdog();

  // Speicherschutz: wird der freie Arbeitsspeicher knapp (z. B. nach Wochen
  // Laufzeit), nachts bzw. ohne laufende Anzeige sauber neu starten.
  static unsigned long lastHeapCheck = 0;
  if (millis() - lastHeapCheck > 60000UL) {
    lastHeapCheck = millis();
    if (ESP.getMaxAllocHeap() < 12000 && !playing && mode == MODE_CLOCK) {
      Serial.println("Arbeitsspeicher knapp -> Neustart");
      delay(200);
      ESP.restart();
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

    if (!playing && !playQueue.empty()) startNextPlay();
    if (playing) {
      if (!stepPlay()) {
        playing = false;
        if (!playQueue.empty()) startNextPlay();
        else requestRedraw();
      }
    }
    if (!playing) {
      if (timeValid) { if (needRedraw) { needRedraw = false; buildClock(t); } }
      else buildStatusScreen();
    }
  } else if (mode != MODE_UPDATE) {
    buildStatusScreen();
  }

  render();
}
