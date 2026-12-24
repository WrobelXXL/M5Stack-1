#pragma once
// Ersatz für die Arduino-Bibliothek des ESP32, damit dasselbe Programm unter Linux läuft.
// Enthält nur, was das Programm benutzt.
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
using std::abs;
using std::max;
using std::min;

#define PI 3.1415926535897932384626433832795
#define constrain(w, a, b) ((w) < (a) ? (a) : ((w) > (b) ? (b) : (w)))
#define RTC_NOINIT_ATTR

unsigned long millis();
void delay(unsigned long ms);

// ---------- Text ----------

class String {
  std::string s;
public:
  String() {}
  String(const char* t) : s(t ? t : "") {}
  String(const std::string& t) : s(t) {}
  explicit String(char c) : s(1, c) {}
  explicit String(int z) : s(std::to_string(z)) {}
  explicit String(unsigned z) : s(std::to_string(z)) {}
  explicit String(long z) : s(std::to_string(z)) {}
  explicit String(unsigned long z) : s(std::to_string(z)) {}
  String& operator=(const char* t) { s = t ? t : ""; return *this; }

  const char* c_str() const { return s.c_str(); }
  unsigned length() const { return s.size(); }
  char operator[](size_t i) const { return i < s.size() ? s[i] : 0; }
  bool concat(const char* t) { s += t ? t : ""; return true; }
  bool concat(const char* t, size_t n) { s.append(t, n); return true; }
  bool concat(char c) { s += c; return true; }
  String& operator+=(const String& t) { s += t.s; return *this; }
  String& operator+=(const char* t) { concat(t); return *this; }
  String& operator+=(char c) { s += c; return *this; }

  int indexOf(char c, unsigned ab = 0) const { return pos(s.find(c, ab)); }
  int indexOf(const char* t, unsigned ab = 0) const { return pos(s.find(t, ab)); }
  int lastIndexOf(char c) const { return pos(s.rfind(c)); }
  String substring(unsigned a, unsigned e = ~0u) const {
    if (a > e) std::swap(a, e);
    return a >= s.size() ? String() : String(s.substr(a, e - a));
  }
  bool endsWith(const char* t) const {
    size_t n = strlen(t);
    return s.size() >= n && !s.compare(s.size() - n, n, t);
  }
  long toInt() const { return atol(s.c_str()); }

  friend String operator+(const String& a, const String& b) { return String(a.s + b.s); }
  friend String operator+(const String& a, const char* b) { return String(a.s + (b ? b : "")); }
  friend String operator+(const char* a, const String& b) { return String((a ? a : "") + b.s); }
  friend bool operator==(const String& a, const String& b) { return a.s == b.s; }
  friend bool operator==(const String& a, const char* b) { return a.s == (b ? b : ""); }
  friend bool operator!=(const String& a, const String& b) { return a.s != b.s; }
  friend bool operator!=(const String& a, const char* b) { return a.s != (b ? b : ""); }
private:
  static int pos(size_t p) { return p == std::string::npos ? -1 : (int)p; }
};

// ---------- Datenströme ----------

class Print {
public:
  virtual ~Print() {}
  virtual size_t write(uint8_t c) { return write(&c, 1); }
  virtual size_t write(const uint8_t* daten, size_t n) = 0;
  size_t print(const String& t) { return write((const uint8_t*)t.c_str(), t.length()); }
  size_t println(const String& t) { return print(t + "\n"); }
  size_t printf(const char* f, ...) __attribute__((format(printf, 2, 3)));
};

class Printable {
public:
  virtual size_t printTo(Print& ziel) const = 0;
};

class Stream : public Print {
protected:
  unsigned long frist = 1000;
public:
  virtual int available() = 0;
  virtual int read() = 0;
  void setTimeout(unsigned long ms) { frist = ms; }
  size_t readBytes(char* ziel, size_t n);              // wartet höchstens "frist" auf das nächste Byte
  size_t readBytes(uint8_t* ziel, size_t n) { return readBytes((char*)ziel, n); }
  String readStringUntil(char ende);
};

struct SerialKlasse : Stream {                         // Meldungen gehen ins Log
  void begin(int) {}
  void updateBaudRate(int) {}
  void flush() { fflush(stderr); }
  size_t write(const uint8_t* d, size_t n) override { return fwrite(d, 1, n, stderr); }
  int available() override { return 0; }
  int read() override { return -1; }
};
extern SerialKlasse Serial;
inline bool setCpuFrequencyMhz(uint32_t) { return true; }

// ---------- Chip ----------

[[noreturn]] void esp_restart();
uint32_t esp_random();
void esp_fill_random(void* ziel, size_t n);
#define MALLOC_CAP_8BIT 0
inline size_t heap_caps_get_free_size(int) { return 1 << 20; }
inline size_t heap_caps_get_largest_free_block(int) { return 1 << 20; }
struct EspKlasse { size_t getFreeHeap() { return 1 << 20; } };
extern EspKlasse ESP;

// ---------- Tasks (FreeRTOS) ----------

struct Task;
struct Sperre;
typedef Task* TaskHandle_t;
typedef Sperre* SemaphoreHandle_t;
typedef uint32_t TickType_t;
#define pdTRUE 1
#define portMAX_DELAY 0xFFFFFFFFu
#define pdMS_TO_TICKS(ms) ((TickType_t)(ms))
void xTaskCreatePinnedToCore(void (*lauf)(void*), const char* name, int stapel, void* arg, int rang, TaskHandle_t* h, int kern);
void xTaskNotifyGive(TaskHandle_t t);
uint32_t ulTaskNotifyTake(int leeren, TickType_t warten);
void vTaskDelay(TickType_t ms);
SemaphoreHandle_t xSemaphoreCreateMutex();
int xSemaphoreTake(SemaphoreHandle_t s, TickType_t warten);
int xSemaphoreGive(SemaphoreHandle_t s);
