#pragma once
#include "Arduino.h"
// ---- WLAN: Zustand wird über /sim/wifi gesteuert
enum { WL_CONNECTED = 3, WL_DISCONNECTED = 6 }; enum { WIFI_OFF, WIFI_STA, WIFI_AP, WIFI_AP_STA };
enum WiFiEvent_t { ARDUINO_EVENT_WIFI_STA_DISCONNECTED, ARDUINO_EVENT_WIFI_STA_GOT_IP };
struct WiFiEventInfo_t { struct { uint8_t reason; } wifi_sta_disconnected; };
typedef WiFiEvent_t arduino_event_id_t; typedef WiFiEventInfo_t arduino_event_info_t;
struct WiFiT {
  bool net = true, st = false, ap = false, begun = false; int stations = 0, begins = 0; void (*cb)(WiFiEvent_t, WiFiEventInfo_t) = nullptr;
  void sim() { bool want = net && begun; if (want == st) return; st = want; WiFiEventInfo_t i{}; i.wifi_sta_disconnected.reason = 200; if (cb) cb(st ? ARDUINO_EVENT_WIFI_STA_GOT_IP : ARDUINO_EVENT_WIFI_STA_DISCONNECTED, i); }
  int status() { sim(); return st ? WL_CONNECTED : WL_DISCONNECTED; }
  void begin(const char*, const char*) { begun = true; begins++; } void disconnect(bool = false, bool = false) { begun = false; sim(); }
  void mode(int m) { if (m == WIFI_OFF || m == WIFI_STA) ap = false; } void persistent(bool) {} void setHostname(const char*) {} void setSleep(bool) {} void setAutoReconnect(bool) {}
  void onEvent(void (*f)(WiFiEvent_t, WiFiEventInfo_t)) { cb = f; }
  void softAP(const char*, const char* = nullptr) { ap = true; } void softAPdisconnect(bool) { ap = false; } int softAPgetStationNum() { return stations; }
  IPAddress softAPIP() { return IPAddress(192, 168, 4, 1); } IPAddress localIP() { return IPAddress(127, 0, 0, 1); }
  String SSID() { return st ? "SimNetz" : ""; } String SSID(int i) { return i ? "Nachbar <b>" : "SimNetz"; } int RSSI() { return -52; } int RSSI(int i) { return -50 - 20 * i; }
  int scanNetworks() { return 2; } void scanDelete() {}
};
extern WiFiT WiFi;
struct DNSServer { void start(int, const char*, IPAddress) {} void stop() {} void processNextRequest() {} };
struct MDNST { bool begin(const char*) { return true; } void end() {} void addService(const char*, const char*, int) {} void enableArduino(int, bool) {} }; extern MDNST MDNS;
enum ota_error_t { OTA_AUTH_ERROR };
struct OtaT { String pw; void setHostname(const char*) {} void setPassword(const char* p) { pw = p; } void setMdnsEnabled(bool) {} void begin() {} void handle() {}
  void onStart(std::function<void()>) {} void onEnd(std::function<void()>) {} void onProgress(std::function<void(unsigned, unsigned)>) {} void onError(std::function<void(ota_error_t)>) {} }; extern OtaT ArduinoOTA;
#define UPDATE_SIZE_UNKNOWN 0xFFFFFFFF
struct UpdateT { bool err = false; size_t n = 0; bool begin(size_t) { err = false; n = 0; return true; } size_t write(uint8_t* b, size_t l) { if (!n && l && b[0] != 0xE9) err = true; n += l; return l; }
  bool end(bool) { if (!n) err = true; return !err; } void abort() { err = true; } bool hasError() { return err; } size_t progress() { return n; } const char* errorString() { return "Wrong Magic Byte"; } }; extern UpdateT Update;
// ---- Einstellungen: eine Datei je Schlüssel, wie im NVS begrenzt (Text max. 4000 Zeichen)
struct Preferences {
  std::string p(const char* k) { return std::string("simdata/nvs_") + k; } bool begin(const char*, bool) { mkdir("simdata", 0755); return true; } void end() {}
  bool isKey(const char* k) { return !access(p(k).c_str(), F_OK); } void clear() { if (system("rm -f simdata/nvs_*")) {} }
  std::string rd(const char* k) { std::string r; if (FILE* f = fopen(p(k).c_str(), "rb")) { char b[4096]; size_t n; while ((n = fread(b, 1, 4096, f))) r.append(b, n); fclose(f); } return r; }
  static int writes; size_t wr(const char* k, const void* d, size_t n) { if (strlen(k) > 15) { fprintf(stderr, "NVS-Schluessel zu lang: %s\n", k); std::abort(); } if (isKey(k) && rd(k) == std::string((const char*)d, n)) return n; writes++; FILE* f = fopen(p(k).c_str(), "wb"); fwrite(d, 1, n, f); fclose(f); return n; }
  String getString(const char* k, const String& d) { return isKey(k) ? String(rd(k)) : d; } size_t putString(const char* k, const String& v) { return v.length() > 4000 ? 0 : wr(k, v.c_str(), v.length()); }
  template <class T> T g(const char* k, T d) { std::string r = rd(k); if (r.size() == sizeof(T)) memcpy(&d, r.data(), sizeof(T)); return d; }
#define NVSP(N, T) T get##N(const char* k, T d) { return g<T>(k, d); } void put##N(const char* k, T v) { wr(k, &v, sizeof v); }
  NVSP(UInt, uint32_t) NVSP(UChar, uint8_t) NVSP(UShort, uint16_t) NVSP(Bool, bool)
  size_t getBytes(const char* k, void* b, size_t n) { std::string r = rd(k); memcpy(b, r.data(), min(n, r.size())); return r.size(); } void putBytes(const char* k, const void* b, size_t n) { wr(k, b, n); }
};
struct File { FILE* f = nullptr; operator bool() { return f; } String readString() { std::string r; char b[4096]; size_t n; while ((n = fread(b, 1, 4096, f))) r.append(b, n); return r; } size_t print(const String& s) { return fwrite(s.c_str(), 1, s.length(), f); } void close() { fclose(f); f = nullptr; } };
struct FsT { std::string p(const String& s) { return "simdata/fs" + s.std(); } bool begin(bool) { mkdir("simdata", 0755); mkdir("simdata/fs", 0755); return !getenv("SIM_NOFS"); } bool exists(const String& s) { return !access(p(s).c_str(), F_OK); }
  File open(const String& s, const char* m) { File f; f.f = fopen(p(s).c_str(), m); return f; } bool remove(const String& s) { return !unlink(p(s).c_str()); } bool rename(const String& a, const String& b) { return !::rename(p(a).c_str(), p(b).c_str()); } }; extern FsT LittleFS;
// ---- ESP-IDF
#define esp_ota_mark_app_valid_cancel_rollback() do {} while (0)
struct esp_task_wdt_config_t { uint32_t timeout_ms, idle_core_mask; bool trigger_panic; }; inline void esp_task_wdt_reconfigure(esp_task_wdt_config_t*) {}
extern void (*simNtp)(struct timeval*); inline void sntp_set_time_sync_notification_cb(void (*f)(struct timeval*)) { simNtp = f; }
void configTzTime(const char* tz, const char*, const char*);
// ---- LEDs
#define NEO_GRB 0
#define NEO_KHZ800 0
struct Adafruit_NeoPixel { std::vector<uint32_t> px; int shows = 0; Adafruit_NeoPixel(int n, int, int) : px(n) {} void begin() {} void clear() { std::fill(px.begin(), px.end(), 0); } void show() { shows++; }
  void setPixelColor(int i, uint8_t r, uint8_t g, uint8_t b) { px.at(i) = r << 16 | g << 8 | b; }
  static uint32_t ColorHSV(uint16_t h, uint8_t s = 255, uint8_t v = 255) { float H = h / 65536.f * 6, S = s / 255.f; auto f = [&](float n) { float k = fmodf(n + H, 6); return (uint32_t)(v * (1 - S * max(0.f, min({k, 4 - k, 1.f})))); }; return f(5) << 16 | f(3) << 8 | f(1); } };
// ---- Webserver
enum HTTPMethod { HTTP_ANY, HTTP_GET, HTTP_POST }; enum { BASIC_AUTH }; enum { UPLOAD_FILE_START, UPLOAD_FILE_WRITE, UPLOAD_FILE_END, UPLOAD_FILE_ABORTED };
struct HTTPUpload { int status; uint8_t* buf; size_t currentSize; };
struct WebServer {
  struct Rt { std::string u; HTTPMethod m; std::function<void()> f, uf; }; std::vector<Rt> rt; std::function<void()> nf; int ls = -1, port; std::vector<std::pair<std::string, std::string>> a; std::map<std::string, std::string> h; std::vector<std::string> want; std::string oh; WiFiClient c; HTTPUpload up; bool sent;
  WebServer(int p) : port(p) {} void on(const char* u, HTTPMethod m, std::function<void()> f, std::function<void()> uf = nullptr) { rt.push_back({u, m, f, uf}); } void onNotFound(std::function<void()> f) { nf = f; }
  void collectHeaders(const char** k, size_t n) { want.assign(k, k + n); } void begin(); void handleClient(); void handle(int fd);
  int args() { return a.size(); } String argName(int i) { return a[i].first; } String arg(int i) { return a[i].second; } String arg(const char* k) { for (auto& x : a) if (x.first == k) return x.second; return ""; } bool hasArg(const char* k) { for (auto& x : a) if (x.first == k) return true; return false; }
  String header(const char* k) { for (auto& w : want) if (!strcasecmp(w.c_str(), k)) { std::string l = k; for (auto& ch : l) ch = tolower(ch); return h[l]; } return ""; } String hostHeader() { return h["host"]; }
  bool authenticate(const char* u, const char* p); void requestAuthentication(int, const char* r, const char* t) { oh += std::string("WWW-Authenticate: Basic realm=\"") + r + "\"\r\n"; send(401, "text/plain", t); }
  void sendHeader(const char* k, const char* v, bool = false) { oh += std::string(k) + ": " + v + "\r\n"; } void raw(int, const char*, const char*, size_t);
  void send(int co, const char* t, const String& b) { raw(co, t, b.c_str(), b.length()); } void send_P(int co, const char* t, PGM_P b, size_t n) { raw(co, t, b, n); } WiFiClient client() { return c; } HTTPUpload& upload() { return up; }
};
