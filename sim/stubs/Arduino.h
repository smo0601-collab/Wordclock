// Minimaler Arduino-/ESP32-Ersatz, damit die unveränderte Firmware auf dem PC läuft.
#pragma once
#include <algorithm>
#include <arpa/inet.h>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <functional>
#include <map>
#include <netdb.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <string>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#include <vector>
#include <strings.h>
using std::max; using std::min;
typedef uint8_t byte; typedef bool boolean; typedef const char* PGM_P;
#define PROGMEM
#define pgm_read_word(p) (*(p))
#define pgm_read_byte(p) (*(const uint8_t*)(p))
#define pgm_read_byte_near(p) pgm_read_byte(p)
#define strnlen_P strnlen
#define F(x) x
#define constrain(v,a,b) ((v)<(a)?(a):((v)>(b)?(b):(v)))
#define isDigit(c) ((c)>='0'&&(c)<='9')

// --- Uhr der Simulation: millis() läuft mit Faktor SIM_SPEED, time() ist frei stellbar
extern double simOffset; extern double simSpeed;
unsigned long millis();
time_t simTime(time_t* p);
int simSetTime(const struct timeval* tv);
void delay(unsigned long ms);
inline void yield() {}

class String {
  std::string s;
 public:
  String() {} String(const char* c) : s(c ? c : "") {} String(const std::string& c) : s(c) {}
  String(char c) : s(1, c) {}
  String(int v) : s(std::to_string(v)) {} String(unsigned v) : s(std::to_string(v)) {}
  String(long v) : s(std::to_string(v)) {} String(unsigned long v) : s(std::to_string(v)) {}
  String(uint8_t v) : s(std::to_string(v)) {} String(uint16_t v) : s(std::to_string(v)) {}
  const char* c_str() const { return s.c_str(); }
  size_t length() const { return s.size(); }
  bool reserve(size_t n) { s.reserve(n); return true; }
  char operator[](size_t i) const { return i < s.size() ? s[i] : 0; }
  char& operator[](size_t i) { return s[i]; }
  template <class T> String& operator+=(const T& o) { s += String(o).s; return *this; }
  friend String operator+(const String& a, const String& b) { return String(a.s + b.s); }
  friend String operator+(const String& a, const char* b) { return String(a.s + b); }
  friend String operator+(const char* a, const String& b) { return String(a + b.s); }
  bool operator==(const String& o) const { return s == o.s; }
  bool operator==(const char* o) const { return s == o; }
  bool operator!=(const String& o) const { return s != o.s; }
  bool operator!=(const char* o) const { return s != o; }
  bool operator<(const String& o) const { return s < o.s; }
  bool equalsIgnoreCase(const String& o) const { return !strcasecmp(s.c_str(), o.s.c_str()); }
  bool startsWith(const String& o) const { return s.compare(0, o.s.size(), o.s) == 0; }
  bool endsWith(const String& o) const { return s.size() >= o.s.size() && !s.compare(s.size() - o.s.size(), o.s.size(), o.s); }
  int indexOf(const String& o, size_t f = 0) const { auto p = s.find(o.s, f); return p == s.npos ? -1 : (int)p; }
  int indexOf(char c, size_t f = 0) const { auto p = s.find(c, f); return p == s.npos ? -1 : (int)p; }
  String substring(size_t a) const { return a >= s.size() ? String() : String(s.substr(a)); }
  String substring(size_t a, size_t b) const { return a >= s.size() || b <= a ? String() : String(s.substr(a, b - a)); }
  void remove(size_t i) { if (i < s.size()) s.erase(i); }
  long toInt() const { return atol(s.c_str()); }
  void trim() { auto a = s.find_first_not_of(" \t\r\n"); if (a == s.npos) { s.clear(); return; } s = s.substr(a, s.find_last_not_of(" \t\r\n") - a + 1); }
  void toUpperCase() { for (auto& c : s) if (c >= 'a' && c <= 'z') c -= 32; }
  void replace(const String& a, const String& b) { for (size_t p = 0; (p = s.find(a.s, p)) != s.npos; p += b.s.size()) s.replace(p, a.s.size(), b.s); }
  const std::string& std() const { return s; }
};

struct IPAddress {
  uint32_t a = 0; IPAddress(uint32_t v = 0) : a(v) {} IPAddress(int w, int x, int y, int z) : a(w << 24 | x << 16 | y << 8 | z) {}
  String toString() const { char b[20]; snprintf(b, 20, "%u.%u.%u.%u", a >> 24, a >> 16 & 255, a >> 8 & 255, a & 255); return b; }
  bool operator==(const IPAddress& o) const { return a == o.a; }
};

class Print { public: virtual size_t write(uint8_t) = 0; virtual size_t write(const uint8_t* b, size_t n) { size_t k = 0; while (k < n && write(b[k])) k++; return k; } virtual ~Print() {} };
class Stream : public Print { public: virtual int available() = 0; virtual int read() = 0; virtual int peek() = 0; virtual void flush() {} };
class Client : public Stream {
 public:
  using Print::write;
  virtual int connect(IPAddress ip, uint16_t port) = 0; virtual int connect(const char* h, uint16_t port) = 0;
  virtual int read(uint8_t* b, size_t n) = 0; virtual void stop() = 0; virtual uint8_t connected() = 0; virtual operator bool() = 0;
  using Stream::read;
};
class WiFiClient : public Client {
 public:
  int fd = -1; uint8_t write(int) { return 0; }
  int connect(IPAddress, uint16_t) override { return 0; }
  int connect(const char* h, uint16_t p) override { return connect(h, p, 1500); }
  int connect(const char* h, uint16_t p, int);
  size_t write(uint8_t c) override { return write(&c, 1); }
  size_t write(const uint8_t* b, size_t n) override { return fd < 0 ? 0 : max<ssize_t>(0, ::send(fd, b, n, MSG_NOSIGNAL)); }
  int available() override { char c[4096]; if (fd < 0) return 0; int n = ::recv(fd, c, sizeof c, MSG_PEEK | MSG_DONTWAIT); return n > 0 ? n : 0; }
  int read() override { uint8_t c; return read(&c, 1) == 1 ? c : -1; }
  int read(uint8_t* b, size_t n) override { return fd < 0 ? -1 : ::recv(fd, b, n, MSG_DONTWAIT); }
  int peek() override { return -1; }
  void stop() override { if (fd >= 0) ::close(fd); fd = -1; }
  uint8_t connected() override { if (fd < 0) return 0; char c; int n = ::recv(fd, &c, 1, MSG_PEEK | MSG_DONTWAIT); if (n == 0) { stop(); return 0; } return 1; }
  operator bool() override { return fd >= 0; }
  IPAddress ip; IPAddress localIP() { return ip; }
};

struct SerialT { void begin(int) {} void println(const String& s = "") { printf("%s\n", s.c_str()); fflush(stdout); }
  template <class... A> void printf(const char* f, A... a) { ::printf(f, a...); fflush(stdout); } };
extern SerialT Serial;
#define printf_P printf
inline long random(long n) { return n > 0 ? rand() % n : 0; }
inline long random(long a, long b) { return a + random(b - a); }
inline void randomSeed(unsigned long s) { srand(s); }
inline uint32_t esp_random() { return 4711; }
void simRestart(const char* why);
struct EspT { void restart() { simRestart("ESP.restart"); } uint32_t getFreeHeap() { return 180000; } uint32_t getMaxAllocHeap() { return 100000; } uint64_t getEfuseMac() { return 0xABCDEF123456ULL; } };
extern EspT ESP;
inline void enableLoopWDT() {} inline void feedLoopWDT() {}
enum esp_reset_reason_t { ESP_RST_POWERON, ESP_RST_SW, ESP_RST_PANIC, ESP_RST_INT_WDT, ESP_RST_TASK_WDT, ESP_RST_WDT, ESP_RST_BROWNOUT };
esp_reset_reason_t esp_reset_reason();
#define time(x) simTime(x)
#define settimeofday(tv, z) simSetTime(tv)
