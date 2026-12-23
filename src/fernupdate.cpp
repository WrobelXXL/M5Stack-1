#include "fernupdate.h"
#include <WiFi.h>
#include <WebServer.h>
#include <Update.h>
#include <esp_ota_ops.h>
#include <SHA2Builder.h>
#include <HMACBuilder.h>
#include "geraet.h"
#include "version_auto.h"
#include "zugang.h"

// Ein neues Programm gilt erst als gut, wenn es 30 s mit WLAN gelaufen ist.
// Startet das Gerät vorher neu (Absturz), nimmt der ESP32 wieder das alte.
extern "C" bool verifyRollbackLater() { return true; }

namespace fernupdate {

static WebServer server(80);
static void (*anzeige)(int) = nullptr;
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

static void version() {
  uint8_t z[16];
  esp_fill_random(z, sizeof z);
  einmal = hex(z, sizeof z);
  server.send(200, "application/json",
    String("{\"name\":\"" GERAET_NAME "\",\"version\":\"" FIRMWARE_VERSION "\",\"gebaut\":") + FIRMWARE_ZEIT +
    ",\"bereit\":" + (zugang.updatePasswort.length() ? "true" : "false") + ",\"einmal\":\"" + einmal + "\"}");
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

void begin(void (*a)(int)) {
  anzeige = a;
#ifdef TEST_PASSWORT
  zugang.updatePasswort = TEST_PASSWORT;   // nur in der Testversion, wird nicht gespeichert
#endif
  Serial.println("Version " FIRMWARE_VERSION);
  static const char* kopf[] = { "X-Signatur", "X-Sha256" };
  server.collectHeaders(kopf, 2);
  server.on("/version", HTTP_GET, version);
  server.on("/update", HTTP_POST, antwort, daten);
}

void schritt() {
  static bool gestartet = false, bestaetigt = false;
  if (WiFi.status() != WL_CONNECTED) return;
  if (!gestartet) {
    server.begin();
    gestartet = true;
    Serial.printf(GERAET_NAME " hat die Adresse %s\n", WiFi.localIP().toString().c_str());
  }
  if (!bestaetigt && millis() > 30000) {
    bestaetigt = true;
    esp_ota_mark_app_valid_cancel_rollback();
  }
  server.handleClient();
}

}  // namespace fernupdate
