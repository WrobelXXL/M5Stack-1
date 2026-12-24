#include "fernupdate.h"
#include <WiFi.h>
#include <M5Unified.h>
#include <Preferences.h>
#include <WebServer.h>
#include <Update.h>
#include <esp_ota_ops.h>
#include <SHA2Builder.h>
#include <HMACBuilder.h>
#include "version_auto.h"
#include "zugang.h"

// Ein neues Programm gilt erst als gut, wenn es 30 s mit WLAN gelaufen ist.
// Startet das Gerät vorher neu (Absturz), nimmt der ESP32 wieder das alte.
extern "C" bool verifyRollbackLater() { return true; }

namespace fernupdate {

static WebServer server(80);
static void (*anzeige)(int) = nullptr;
static String (*diagnose)() = nullptr;
static String einmal;                // Einmal-Zahl, gilt für genau einen Versuch
static String fehler;                // "" = alles gut
static bool laeuft = false, fertig = false;
static String erwarteteSumme;
static size_t groesse = 0;
static SHA256Builder sha;

static String hex(const uint8_t* d, size_t n) {
  String s;
  char z[3];
  for (size_t i = 0; i < n; i++) { snprintf(z, sizeof z, "%02x", d[i]); s += z; }
  return s;
}

static bool gleich(const String& a, const String& b) {   // immer gleich lange Dauer
  if (a.length() != b.length()) return false;
  uint8_t u = 0;
  for (size_t i = 0; i < a.length(); i++) u |= a[i] ^ b[i];
  return u == 0;
}

static Suche stand = NICHTS;
static unsigned long suchtSeit = 0;

void suche() { stand = SUCHT; suchtSeit = millis(); }

Suche suchstand() {
  if (stand == SUCHT && millis() - suchtSeit > 40000) stand = KEINE_ANTWORT;
  Suche s = stand;
  if (s != SUCHT) stand = NICHTS;
  return s;
}

// Antwort des Verteilers auf eine Suche. Ändert nur die Anzeige, darum ohne Passwort
static void ergebnis() {
  String e = server.arg("ergebnis");
  if (stand == SUCHT) stand = e == "aktuell" ? AKTUELL : e == "baut" ? WIRD_GEBAUT : FEHLGESCHLAGEN;
  server.send(200, "text/plain", "ok");
}

// Warum das Gerät zuletzt gestartet ist, hilft bei der Fehlersuche
static const char* startgrund() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON:   return "eingeschaltet";
    case ESP_RST_BROWNOUT:  return "Unterspannung";
    case ESP_RST_SW:        return "Neustart";
    case ESP_RST_DEEPSLEEP: return "aufgeweckt";
    case ESP_RST_PANIC: case ESP_RST_INT_WDT: case ESP_RST_TASK_WDT: case ESP_RST_WDT: return "Absturz";
    default:                return "unbekannt";
  }
}

// Die letzten Starts, neuester zuerst, mit Stromquelle. So fallen ungewollte Neustarts auf
static String starts;
static void merkeStart() {
  Preferences p;
  p.begin("geraet", false);
  bool kabel = M5.Power.isCharging() == m5::Power_Class::is_charging ||
               M5.Power.getChargeState() == m5::charge_state_t::full;
  starts = String(startgrund()) + (kabel ? "/Kabel" : "/Akku");
  if (p.isKey("starts")) starts += ", " + p.getString("starts");
  int ende = -1;
  for (int i = 0; i < 6; i++) if ((ende = starts.indexOf(',', ende + 1)) < 0) break;
  if (ende > 0) starts = starts.substring(0, ende);
  p.putString("starts", starts);
  p.end();
}

static volatile int wlanAbbrueche = 0, wlanGrund = 0;

// Für Messungen am Gerät: 60 s lang eine andere Stromsparstufe (siehe S_... in main.cpp)
static int probeModus = -1;
static unsigned long probeSeit = 0;
int probe() {
  if (probeModus >= 0 && millis() - probeSeit > 60000) probeModus = -1;
  return probeModus;
}

static void version() {
  uint8_t z[16];
  esp_fill_random(z, sizeof z);
  einmal = hex(z, sizeof z);
  server.send(200, "application/json",
    "{\"name\":\"" + zugang.geraetName + "\",\"version\":\"" FIRMWARE_VERSION "\",\"gebaut\":" + FIRMWARE_ZEIT +
    ",\"bereit\":" + (zugang.updatePasswort.length() ? "true" : "false") + ",\"startgrund\":\"" + startgrund() + "\",\"starts\":\"" + starts + "\",\"abbrueche\":\"" + String(wlanAbbrueche) + ", Grund " + String(wlanGrund) + "\",\"laeuft\":" + String(millis() / 1000) +
    (stand == SUCHT && millis() - suchtSeit < 40000 ? ",\"sucht\":true" : "") + diagnose() +
    ",\"einmal\":\"" + einmal + "\"}");
}

static bool erlaubt() {
  String zahl = einmal;
  einmal = "";
  if (!zahl.length() || !zugang.updatePasswort.length()) return false;
  String text = zahl + ":" + erwarteteSumme + ":" + String((unsigned)groesse);
  SHA256Builder hash;
  HMACBuilder hmac(&hash);
  hmac.setKey(zugang.updatePasswort);
  hmac.begin();
  hmac.add(text);
  hmac.calculate();
  return gleich(hmac.toString(), server.header("X-Signatur"));
}

static void abbruch(const String& grund) {
  fehler = grund;
  Serial.printf("Update abgebrochen: %s\n", grund.c_str());
  if (!laeuft) return;
  laeuft = false;
  Update.abort();
  anzeige(-1);
}

static void daten() {                // wird für jedes Stück des Uploads aufgerufen
  HTTPRaw& r = server.raw();
  static int prozent;
  switch (r.status) {
    case RAW_START:
      fehler = "";
      fertig = false;
      erwarteteSumme = server.header("X-Sha256");
      groesse = server.clientContentLength();
      if (!erlaubt()) { abbruch("Passwort stimmt nicht"); return; }
      laeuft = true;
      stand = NICHTS;                // die Suche ist damit beantwortet
      sha.begin();
      prozent = 0;
      anzeige(0);
      if (!Update.begin(groesse)) abbruch(Update.errorString());
      break;
    case RAW_WRITE:
      if (!laeuft) return;
      sha.add(r.buf, r.currentSize);
      if (Update.write(r.buf, r.currentSize) != r.currentSize) { abbruch(Update.errorString()); return; }
      if (int p = (uint64_t)(r.totalSize) * 100 / groesse; p > prozent) anzeige(prozent = p);
      break;
    case RAW_END: {
      if (!laeuft) return;
      sha.calculate();
      if (!gleich(sha.toString(), erwarteteSumme)) { abbruch("Datei beschädigt"); return; }
      if (!Update.end()) { abbruch(Update.errorString()); return; }
      laeuft = false;
      fertig = true;
      break;
    }
    case RAW_ABORTED:
      abbruch("Verbindung getrennt");
      break;
  }
}

static void antwort() {
  if (!fertig) {
    server.send(fehler == "Passwort stimmt nicht" ? 401 : 400, "text/plain; charset=utf-8",
                fehler.length() ? fehler : String("Kein Programm erhalten"));
    return;
  }
  server.send(200, "text/plain", "ok");
  Serial.println("Update fertig, starte neu");
  delay(500);
  ESP.restart();
}

void begin(void (*a)(int), String (*d)()) {
  diagnose = d;
  anzeige = a;
#ifdef TEST_PASSWORT
  zugang.updatePasswort = TEST_PASSWORT;   // nur in der Testversion, wird nicht gespeichert
#endif
  Serial.printf("Version " FIRMWARE_VERSION ", Startgrund: %s\n", startgrund());
  merkeStart();
  WiFi.onEvent([](arduino_event_id_t, arduino_event_info_t info) {
    wlanAbbrueche = wlanAbbrueche + 1;
    wlanGrund = info.wifi_sta_disconnected.reason;
  }, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
  server.on("/probe", HTTP_GET, [] {
    probeModus = constrain(server.arg("modus").toInt(), 0, 15);
    probeSeit = millis();
    server.send(200, "text/plain", "ok");
  });
  static const char* kopf[] = { "X-Signatur", "X-Sha256" };
  server.collectHeaders(kopf, 2);
  server.on("/version", HTTP_GET, version);
  server.on("/stand", HTTP_GET, ergebnis);
  server.on("/update", HTTP_POST, antwort, daten);
}

String versionKurz() {
  String v = FIRMWARE_VERSION;       // "3-9030a0e"
  int strich = v.indexOf('-');
  return strich > 0 && isdigit(v[0]) ? "v" + v.substring(0, strich) : String("Test");
}

// Nur gleich nach einem Update steht die Bestätigung noch aus
static bool gut = false;
bool bestaetigt() {
  static const bool neu = [] {
    esp_ota_img_states_t s;
    return esp_ota_get_state_partition(esp_ota_get_running_partition(), &s) == ESP_OK && s == ESP_OTA_IMG_PENDING_VERIFY;
  }();
  return gut || !neu;
}

void schritt() {
  static bool gestartet = false;
  if (WiFi.status() != WL_CONNECTED) return;
  if (!gestartet) {
    server.begin();
    gestartet = true;
    Serial.printf("%s hat die Adresse %s\n", zugang.geraetName.c_str(), WiFi.localIP().toString().c_str());
  }
  if (!gut && millis() > 30000) {
    gut = true;
    esp_ota_mark_app_valid_cancel_rollback();
  }
  server.handleClient();
}

}  // namespace fernupdate
