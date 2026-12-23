// Führt die Firmware auf dem PC aus. Steuerung der Umgebung über /sim/... (nur im Simulator vorhanden).
#include "stubs/all.h"
#undef time
#undef settimeofday
#include <signal.h>
double simOffset = 0; static double skipMs = 0; static double t0 = 0;
static double wall() { struct timeval t; gettimeofday(&t, nullptr); return t.tv_sec + t.tv_usec / 1e6; }
unsigned long millis() { return (unsigned long)((wall() - t0) * 1000 + skipMs); }
time_t simTime(time_t* p) { time_t v = (time_t)(wall() + skipMs / 1000 + simOffset); if (p) *p = v; return v; }
int simSetTime(const struct timeval* tv) { simOffset = tv->tv_sec - wall() - skipMs / 1000; return 0; }
void delay(unsigned long ms) { usleep(ms * 1000); }
SerialT Serial; EspT ESP; WiFiT WiFi; MDNST MDNS; OtaT ArduinoOTA; UpdateT Update; FsT LittleFS; int Preferences::writes = 0; void (*simNtp)(struct timeval*) = nullptr;
extern Adafruit_NeoPixel strip; extern WebServer server; void setup(); void loop(); static char** gArgv;
esp_reset_reason_t esp_reset_reason() { return getenv("SIM_SW") ? ESP_RST_SW : ESP_RST_POWERON; }
void simRestart(const char* why) { printf("== Neustart: %s\n", why); fflush(stdout); char b[40]; snprintf(b, 40, "%.3f", simOffset + skipMs / 1000); setenv("SIM_OFFSET", b, 1); setenv("SIM_SW", "1", 1); setenv("SIM_NET", WiFi.net ? "1" : "0", 1); execv(gArgv[0], gArgv); }
void configTzTime(const char* tz, const char*, const char*) { setenv("TZ", tz, 1); tzset(); if (getenv("SIM_NONTP")) return; if (getenv("SIM_SW") == nullptr) simOffset = atof(getenv("SIM_NTP") ? getenv("SIM_NTP") : "0"); struct timeval tv = { simTime(nullptr), 0 }; if (simNtp) simNtp(&tv); }
int WiFiClient::connect(const char* host, uint16_t p, int) { stop(); addrinfo hi{}, *r; hi.ai_family = AF_INET; hi.ai_socktype = SOCK_STREAM; if (getaddrinfo(host, std::to_string(p).c_str(), &hi, &r)) return 0; int s = socket(AF_INET, SOCK_STREAM, 0); int ok = !::connect(s, r->ai_addr, r->ai_addrlen); freeaddrinfo(r); if (!ok) { ::close(s); return 0; } fd = s; return 1; }

void WebServer::begin() { ls = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0); int one = 1; setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one); sockaddr_in s{}; s.sin_family = AF_INET; s.sin_port = htons(atoi(getenv("SIM_PORT") ? getenv("SIM_PORT") : "8080")); if (bind(ls, (sockaddr*)&s, sizeof s)) { perror("bind"); exit(1); } listen(ls, 16); }
static std::string dec(const std::string& s) { std::string r; for (size_t i = 0; i < s.size(); i++) { if (s[i] == '+') r += ' '; else if (s[i] == '%' && i + 2 < s.size()) { r += (char)strtol(s.substr(i + 1, 2).c_str(), nullptr, 16); i += 2; } else r += s[i]; } return r; }
static void form(const std::string& q, std::vector<std::pair<std::string, std::string>>& a) { size_t p = 0; while (p < q.size()) { size_t e = q.find('&', p); if (e == q.npos) e = q.size(); auto kv = q.substr(p, e - p); auto x = kv.find('='); a.push_back({dec(kv.substr(0, x)), x == kv.npos ? "" : dec(kv.substr(x + 1))}); p = e + 1; } }
void WebServer::raw(int code, const char* t, const char* b, size_t n) { std::string r = "HTTP/1.1 " + std::to_string(code) + " X\r\nContent-Type: " + t + "\r\nContent-Length: " + std::to_string(n) + "\r\nConnection: close\r\n" + oh + "\r\n"; oh.clear(); r.append(b, n); size_t k = 0; while (k < r.size()) { ssize_t w = ::send(c.fd, r.data() + k, r.size() - k, MSG_NOSIGNAL); if (w <= 0) break; k += w; } sent = true; }
static const char* B64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
bool WebServer::authenticate(const char* u, const char* p) { std::string in = std::string(u) + ":" + p, o; for (size_t i = 0; i < in.size(); i += 3) { uint32_t v = (uint8_t)in[i] << 16 | (i + 1 < in.size() ? (uint8_t)in[i + 1] << 8 : 0) | (i + 2 < in.size() ? (uint8_t)in[i + 2] : 0); o += B64[v >> 18]; o += B64[v >> 12 & 63]; o += i + 1 < in.size() ? B64[v >> 6 & 63] : '='; o += i + 2 < in.size() ? B64[v & 63] : '='; } return h["authorization"] == "Basic " + o; }
void WebServer::handleClient() { sockaddr_in s; socklen_t l = sizeof s; int fd = accept4(ls, (sockaddr*)&s, &l, SOCK_CLOEXEC); if (fd < 0) { usleep(500); return; } struct timeval tv = {5, 0}; setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv); handle(fd); ::close(fd); }
void WebServer::handle(int fd) {
  c.fd = fd; c.ip = getenv("SIM_VIA_AP") ? WiFi.softAPIP() : WiFi.localIP(); a.clear(); h.clear(); oh.clear(); sent = false;
  std::string in; char b[8192]; size_t e; while ((e = in.find("\r\n\r\n")) == in.npos) { ssize_t n = recv(fd, b, sizeof b, 0); if (n <= 0) return; in.append(b, n); }
  std::string head = in.substr(0, e), body = in.substr(e + 4), me = head.substr(0, head.find(' ')), url = head.substr(me.size() + 1); url = url.substr(0, url.find(' '));
  for (size_t p = head.find("\r\n"); p != head.npos;) { size_t q = head.find("\r\n", p + 2); std::string l = head.substr(p + 2, q == head.npos ? q : q - p - 2); auto x = l.find(':'); std::string k = l.substr(0, x); for (auto& ch : k) ch = tolower(ch); h[k] = l.substr(l.find_first_not_of(' ', x + 1)); p = q; }
  auto qm = url.find('?'); std::string path = url.substr(0, qm); if (qm != url.npos) form(url.substr(qm + 1), a);
  size_t cl = atoi(h["content-length"].c_str()); bool aborted = false;
  while (body.size() < cl) { ssize_t n = recv(fd, b, sizeof b, 0); if (n <= 0) { aborted = true; break; } body.append(b, n); }
  if (path.rfind("/sim/", 0) == 0) {
    if (path == "/sim/wifi") { WiFi.net = arg("on").toInt(); WiFi.stations = arg("stations").toInt(); WiFi.sim(); }
    if (path == "/sim/skip") skipMs += arg("ms").toInt();
    std::string r = "{\"leds\":["; for (size_t i = 0; i < strip.px.size(); i++) r += (i ? "," : "") + std::to_string(strip.px[i]);
    r += "],\"writes\":" + std::to_string(Preferences::writes) + ",\"ap\":" + std::to_string(WiFi.ap) + ",\"begins\":" + std::to_string(WiFi.begins) + ",\"otaPw\":\"" + ArduinoOTA.pw.std() + "\"}"; send(200, "application/json", r); return; }
  HTTPMethod m = me == "POST" ? HTTP_POST : HTTP_GET;
  for (auto& r : rt) if (r.u == path && (r.m == HTTP_ANY || r.m == m)) {
    const std::string ct = h["content-type"];
    if (ct.find("urlencoded") != ct.npos) form(body, a);
    else if (r.uf && ct.find("multipart") != ct.npos) { size_t s = body.find("\r\n\r\n"), z = body.rfind("\r\n--"); if (s != body.npos) { s += 4; up.status = UPLOAD_FILE_START; r.uf(); size_t end = aborted || z == body.npos || z < s ? body.size() : z; for (size_t p = s; p < end; p += 1436) { up.status = UPLOAD_FILE_WRITE; up.buf = (uint8_t*)&body[p]; up.currentSize = min<size_t>(1436, end - p); r.uf(); } up.status = aborted ? UPLOAD_FILE_ABORTED : UPLOAD_FILE_END; r.uf(); if (aborted) return; } }
    else if (m == HTTP_POST) a.push_back({"plain", body});
    r.f(); return; }
  if (nf) nf();
}
int main(int, char** v) { gArgv = v; signal(SIGPIPE, SIG_IGN); t0 = wall(); if (getenv("SIM_NET")) WiFi.net = atoi(getenv("SIM_NET")); simOffset = getenv("SIM_OFFSET") ? atof(getenv("SIM_OFFSET")) : -wall(); setup(); for (;;) loop(); }
