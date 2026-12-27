// Bildschirm, Tasten, Lautsprecher, Speicher und Tasks für Linux, dazu main()
#include <M5Unified.h>
#include <Preferences.h>
#include <esp_rom_crc.h>
#include <esp_timer.h>
#include <pthread.h>
#include <sys/random.h>
#include <unistd.h>
#include <zlib.h>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <fstream>
#include <mutex>
#include <thread>
#include <vector>
#include "bruecke.h"
#include "ui.h"

SerialKlasse Serial;
EspKlasse ESP;
M5Klasse M5;

static const auto START = std::chrono::steady_clock::now();
static const std::thread::id HAUPT = std::this_thread::get_id();

unsigned long millis() {               // beginnt bei 1000: 0 heißt im Programm oft "noch nie"
  return 1000 + std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - START).count();
}

// ---------- Brücke zur API ----------

namespace bruecke {
static std::mutex sperre, postSperre;
static std::deque<std::string> tasten, post;

static void schreibe(const void* d, size_t n) {
  auto* p = (const uint8_t*)d;
  while (n) {
    ssize_t k = ::write(1, p, n);
    if (k <= 0) _exit(0);              // die API ist weg
    p += k; n -= k;
  }
}

void sende(char art, const void* kopf, size_t kopfLaenge, const void* daten, size_t laenge) {
  uint32_t n = kopfLaenge + laenge;
  uint8_t k[5] = { (uint8_t)art, (uint8_t)n, (uint8_t)(n >> 8), (uint8_t)(n >> 16), (uint8_t)(n >> 24) };
  std::lock_guard<std::mutex> l(sperre);
  schreibe(k, 5);
  if (kopfLaenge) schreibe(kopf, kopfLaenge);
  if (laenge) schreibe(daten, laenge);
}

static void lies() {
  char zeile[64];
  while (fgets(zeile, sizeof(zeile), stdin)) {
    zeile[strcspn(zeile, "\r\n")] = 0;
    if (!zeile[0]) continue;
    std::lock_guard<std::mutex> l(postSperre);
    (zeile[0] <= 'C' ? tasten : post).push_back(zeile);
  }
  _exit(0);
}

bool nachricht(std::string& zeile) {
  std::lock_guard<std::mutex> l(postSperre);
  if (post.empty()) return false;
  zeile = post.front();
  post.pop_front();
  return true;
}
}  // namespace bruecke

// ---------- Bildschirm ----------

static const int BREITE = 320 * FEIN, HOEHE = 240 * FEIN;
static const uint16_t LOCH = 0xF81F;                // durchsichtig, siehe bruecke.h
static const uint16_t LOCH_PUFFER = __builtin_bswap16(LOCH);

static struct { std::vector<uint8_t> jpg; int x, y, b, h; float skala; } foto;

bool Anzeige::drawJpg(const uint8_t* d, uint32_t n, int x, int y, int b, int h, int, int, float sx, float, textdatum_t) {
  foto = { std::vector<uint8_t>(d, d + n), x, y, b, h, sx };
  uint16_t kopf[4] = { (uint16_t)x, (uint16_t)y, (uint16_t)b, (uint16_t)h };
  bruecke::sende('J', kopf, 8, d, n);
  fillRect(x, y, b, h, LOCH);
  return true;
}

// Wer etwas halb durchsichtig über das Foto malen will, liest es vorher aus: dann hier doch entpacken
void Anzeige::readRect(int x, int y, int b, int h, uint16_t* ziel) {
  auto* puffer = (uint16_t*)getBuffer();
  M5Canvas bild;
  bool da = false;
  for (int py = max(y, 0); py < min(y + h, HOEHE); py++)
    for (int px = max(x, 0); px < min(x + b, BREITE); px++) {
      uint16_t& p = puffer[py * BREITE + px];
      int fx = px - foto.x, fy = py - foto.y;
      if (p != LOCH_PUFFER || fx < 0 || fy < 0 || fx >= foto.b || fy >= foto.h) continue;
      if (!da) {
        da = true;
        bild.setColorDepth(16);
        if (!bild.createSprite(foto.b, foto.h)) return;
        bild.drawJpg(foto.jpg.data(), foto.jpg.size(), 0, 0, foto.b, foto.h, 0, 0, foto.skala, foto.skala, middle_center);
      }
      p = ((const uint16_t*)bild.getBuffer())[fy * foto.b + fx];
    }
  M5Canvas::readRect(x, y, b, h, ziel);
}

// Schickt den Ausschnitt, der sich seit dem letzten Mal geändert hat (höchstens 60-mal je Sekunde)
static void schickeBild() {
  static std::vector<uint16_t> alt(BREITE * HOEHE, 0), stueck;
  static std::vector<uint8_t> gepackt(compressBound(BREITE * HOEHE * 2));
  static unsigned long zuletzt = 0;
  auto* neu = (const uint16_t*)M5.Display.getBuffer();
  if (!neu || millis() - zuletzt < 16) return;
  int y0 = 0, y1 = HOEHE;
  while (y0 < y1 && !memcmp(neu + y0 * BREITE, &alt[y0 * BREITE], BREITE * 2)) y0++;
  if (y0 == y1) return;
  while (!memcmp(neu + (y1 - 1) * BREITE, &alt[(y1 - 1) * BREITE], BREITE * 2)) y1--;
  int x0 = BREITE, x1 = 0;
  for (int y = y0; y < y1; y++) {
    const uint16_t *n = neu + y * BREITE, *a = &alt[y * BREITE];
    for (int x = 0; x < x0; x++) if (n[x] != a[x]) { x0 = x; break; }
    for (int x = BREITE; x > x1; x--) if (n[x - 1] != a[x - 1]) { x1 = x; break; }
  }
  zuletzt = millis();
  stueck.clear();
  for (int y = y0; y < y1; y++) {
    memcpy(&alt[y * BREITE + x0], neu + y * BREITE + x0, (x1 - x0) * 2);
    for (int x = x0; x < x1; x++) stueck.push_back(__builtin_bswap16(neu[y * BREITE + x]));
  }
  uLongf n = gepackt.size();
  compress2(gepackt.data(), &n, (const Bytef*)stueck.data(), stueck.size() * 2, 1);
  uint16_t kopf[4] = { (uint16_t)x0, (uint16_t)y0, (uint16_t)(x1 - x0), (uint16_t)(y1 - y0) };
  bruecke::sende('B', kopf, 8, gepackt.data(), n);
}

void delay(unsigned long ms) {
  if (std::this_thread::get_id() == HAUPT) schickeBild();
  std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}

void Anzeige::setBrightness(uint8_t h) {
  uint8_t p = min(100, h * 100 / 130);   // 130 = normale Helligkeit am Gerät
  bruecke::sende('H', &p, 1);
}

// ---------- Tasten ----------

void M5Klasse::begin(const Einstellung&) {
  Display.setColorDepth(16);
  Display.createSprite(BREITE, HOEHE);
  std::thread(bruecke::lies).detach();
}

void M5Klasse::update() {
  Taste* alle[] = { &BtnA, &BtnB, &BtnC };
  for (auto* t : alle) t->gewechselt = false;
  std::lock_guard<std::mutex> l(bruecke::postSperre);
  while (!bruecke::tasten.empty()) {
    const std::string& z = bruecke::tasten.front();
    Taste& t = *alle[constrain(z[0] - 'A', 0, 2)];
    bool unten = z[1] == '1';
    if (t.gewechselt) return;          // zweiter Wechsel derselben Taste: erst beim nächsten Mal
    t.gewechselt = t.unten != unten;
    t.unten = unten;
    bruecke::tasten.pop_front();
  }
}

// ---------- Lautsprecher ----------

static std::mutex tonSperre;
static std::deque<double> tonEnde;     // wann die wartenden Blöcke zu Ende gespielt sind

static double jetztMs() {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - START).count();
}

int Lautsprecher::isPlaying(uint8_t) {
  std::lock_guard<std::mutex> l(tonSperre);
  while (!tonEnde.empty() && tonEnde.front() <= jetztMs()) tonEnde.pop_front();
  return tonEnde.size();
}

bool Lautsprecher::playRaw(const int16_t* d, size_t n, uint32_t rate, bool, uint32_t, int) {
  {
    std::lock_guard<std::mutex> l(tonSperre);
    tonEnde.push_back((tonEnde.empty() ? jetztMs() : max(tonEnde.back(), jetztMs())) + n * 1000.0 / rate);
  }
  // Wie beim Gerät quadratisch; 204 (80 %) ist der unveränderte Ton der Kamera
  const float v = laut * laut / (204.0f * 204.0f);
  std::vector<int16_t> leiser(n);
  for (size_t i = 0; i < n; i++) leiser[i] = constrain((int)(d[i] * v), -32768, 32767);
  bruecke::sende('T', &rate, 4, leiser.data(), n * 2);
  return true;
}

void Lautsprecher::stop(uint8_t) {
  { std::lock_guard<std::mutex> l(tonSperre); tonEnde.clear(); }
  bruecke::sende('X', nullptr, 0);
}

// ---------- Einstellungen ----------

static std::string datei(const String& bereich) {
  const char* ordner = getenv("DATEN");
  return std::string(ordner ? ordner : ".") + "/" + bereich.c_str() + ".txt";
}

bool Preferences::begin(const char* name, bool) {
  bereich = name;
  werte.clear();
  std::ifstream f(datei(bereich));
  for (std::string z; std::getline(f, z); ) {
    size_t p = z.find('=');
    if (p != std::string::npos) werte[z.substr(0, p)] = z.substr(p + 1);
  }
  return true;
}

bool Preferences::finde(const char* name, std::string& wert) {
  if (bereich == "zugang") {
    static const std::map<std::string, const char*> UMGEBUNG = {
      { "name", "GERAET_NAME" }, { "frihost", "FRIGATE_HOST" }, { "friport", "FRIGATE_PORT" },
      { "friuser", "FRIGATE_BENUTZER" }, { "fripw", "FRIGATE_PASSWORT" },
      { "kamuser", "KAMERA_BENUTZER" }, { "kampw", "KAMERA_PASSWORT" } };
    if (!strcmp(name, "wlan")) { wert = "Netzwerk"; return true; }
    auto u = UMGEBUNG.find(name);
    const char* w = u == UMGEBUNG.end() ? nullptr : getenv(u->second);
    if (!w || !*w) return false;
    wert = w;
    return true;
  }
  auto w = werte.find(name);
  if (w != werte.end()) { wert = w->second; return true; }
  // Ohne Akku gibt es keinen Grund, das Bild nach einer Minute abzuschalten
  if (bereich == "geraet" && !strcmp(name, "ausmin")) { wert = "0"; return true; }
  return false;
}

void Preferences::setze(const char* name, const std::string& wert) {
  if (bereich == "zugang") return;
  werte[name] = wert;
  std::string ziel = datei(bereich);
  {
    std::ofstream f(ziel + ".neu");
    for (auto& w : werte) f << w.first << '=' << w.second << '\n';
  }
  rename((ziel + ".neu").c_str(), ziel.c_str());
}

// ---------- Chip, Uhr und Tasks ----------

void esp_restart() { _exit(42); }      // die API startet das Programm neu
void esp_fill_random(void* z, size_t n) { if (getrandom(z, n, 0) != (ssize_t)n) abort(); }
uint32_t esp_random() { uint32_t z; esp_fill_random(&z, 4); return z; }
uint32_t esp_rom_crc32_le(uint32_t s, const uint8_t* d, uint32_t n) { return crc32(s, d, n); }

struct EspTimer { void (*ruf)(void*); void* arg; };
int esp_timer_create(const esp_timer_create_args_t* a, esp_timer_handle_t* h) {
  *h = new EspTimer{ a->callback, a->arg };
  return 0;
}
int esp_timer_start_periodic(esp_timer_handle_t h, uint64_t us) {
  std::thread([=] { for (;;) { std::this_thread::sleep_for(std::chrono::microseconds(us)); h->ruf(h->arg); } }).detach();
  return 0;
}

struct Task { void (*lauf)(void*); void* arg; std::mutex m; std::condition_variable cv; uint32_t zahl = 0; };
static thread_local Task* ich = nullptr;

void xTaskCreatePinnedToCore(void (*lauf)(void*), const char*, int, void* arg, int, TaskHandle_t* h, int) {
  Task* t = new Task;
  t->lauf = lauf; t->arg = arg;
  if (h) *h = t;
  pthread_attr_t a;
  pthread_attr_init(&a);
  pthread_attr_setstacksize(&a, 1 << 20);
  pthread_t p;
  if (pthread_create(&p, &a, [](void* x) -> void* { ich = (Task*)x; ich->lauf(ich->arg); return nullptr; }, t)) abort();
  pthread_detach(p);
}
void xTaskNotifyGive(TaskHandle_t t) {
  { std::lock_guard<std::mutex> l(t->m); t->zahl++; }
  t->cv.notify_one();
}
uint32_t ulTaskNotifyTake(int leeren, TickType_t warten) {
  std::unique_lock<std::mutex> l(ich->m);
  auto da = [] { return ich->zahl > 0; };
  if (warten == portMAX_DELAY) ich->cv.wait(l, da);
  else ich->cv.wait_for(l, std::chrono::milliseconds(warten), da);
  uint32_t z = ich->zahl;
  if (z) ich->zahl = leeren ? 0 : z - 1;
  return z;
}
void vTaskDelay(TickType_t ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

struct Sperre { std::mutex m; };
SemaphoreHandle_t xSemaphoreCreateMutex() { return new Sperre; }
int xSemaphoreTake(SemaphoreHandle_t s, TickType_t) { s->m.lock(); return 1; }
int xSemaphoreGive(SemaphoreHandle_t s) { s->m.unlock(); return 1; }

// ---------- Text und Datenströme ----------

size_t Print::printf(const char* f, ...) {
  char t[1024];
  va_list a;
  va_start(a, f);
  int n = vsnprintf(t, sizeof(t), f, a);
  va_end(a);
  return n > 0 ? write((const uint8_t*)t, min((size_t)n, sizeof(t) - 1)) : 0;
}

size_t Stream::readBytes(char* ziel, size_t n) {
  size_t k = 0;
  for (unsigned long seit = millis(); k < n; ) {
    if (available() > 0) {
      int c = read();
      if (c >= 0) { ziel[k++] = c; seit = millis(); continue; }
    }
    if (millis() - seit > frist) break;
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  return k;
}

String Stream::readStringUntil(char ende) {
  String t;
  for (char c; readBytes(&c, 1) == 1 && c != ende; ) t += c;
  return t;
}

// ---------- Programm ----------

void setup();
void loop();

int main() {
  setup();
  for (;;) loop();
}
