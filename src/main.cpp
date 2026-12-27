// Frigate-Kameramonitor für M5Stack Basic v2.7
//
// Kamera-Ansicht: links = vorherige   Mitte = Einstellungen   rechts = nächste Kamera
//                 Mitte 2 s halten = alle Kameras aus, danach Mitte = wieder ein
// Einstellungen:  links/rechts = wählen   Mitte = OK
//
// Aufbau: ui = Zeichnen, frigate = Bilder, ton = Live-Ton, reolink = Licht/Nachtsicht/Alarm,
//         zugang = gespeicherte Zugangsdaten, fernupdate = neue Programme über WLAN
// Zum Testen per USB: "A", "B", "C" simulieren die Tasten.
#include <M5Unified.h>
#include <WiFi.h>
#include <esp_rom_crc.h>
#include <esp_timer.h>
#include <Preferences.h>
#include "akku.h"
#include <atomic>
#include <vector>
#include "zugang.h"
#include "frigate.h"
#include "reolink.h"
#include "ton.h"
#include "fernupdate.h"
#include "ui.h"

// ---------- Einstellungen zum Anpassen ----------

const uint8_t HELLIGKEIT = 130;      // 0-255, am USB-Kabel
// Strom, den der Akku-Chip vom USB-Kabel nimmt, für Gerät UND Akku zusammen. Die 150 mA der
// M5-Bibliothek verbraucht das Gerät bei hellem Display schon selbst, der Akku würde nie voll
const uint16_t LADESTROM_MA = 250;
const uint8_t HELLIGKEIT_AKKU = 65;  // etwas dunkler, damit der Akku länger hält

constexpr uint16_t F_HINTERGRUND = ui::rgb(0x0A0D12);
constexpr uint16_t F_KARTE       = ui::rgb(0x181D26);
constexpr uint16_t F_KARTE_FOKUS = ui::rgb(0x232C3B);
constexpr uint16_t F_FLAECHE     = ui::rgb(0x2C3544);   // Icon-Kreis, Schalter aus
constexpr uint16_t F_TEXT        = ui::rgb(0xF2F5F9);
constexpr uint16_t F_NEBEN       = ui::rgb(0x8D98A9);
constexpr uint16_t F_AKZENT      = ui::rgb(0x4C9AFF);
constexpr uint16_t F_LICHT       = ui::rgb(0xFFC53D);
constexpr uint16_t F_NACHT       = ui::rgb(0x9B8CFF);
constexpr uint16_t F_TON         = ui::rgb(0x34D399);
constexpr uint16_t F_ALARM       = ui::rgb(0xFF5A5F);

const int BILD_Y = 28, BILD_H = 180, FUSS_Y = 208;
const unsigned long BILD_ABSTAND_MS = FEIN > 1 ? 100 : 30;   // Pause zwischen zwei Abfragen, im Web sind die Bilder groß
const unsigned long BILD_ABSTAND_AKKU_MS = 170;   // auf Akku: die Kameras liefern ohnehin nur 4-5 neue Bilder/s
const size_t JPG_MAX = FEIN > 1 ? 512 * 1024 : 32 * 1024, JPG_MIN = 12 * 1024;   // Bildpuffer; ein Bild hat etwa 5 KB
const unsigned long HALTEN_MS = 2000;       // Mitte so lange halten: alle Kameras aus
const int AUS_SEKUNDEN[] = { 15, 30, 60, 300, 900, 0 };   // zur Wahl: so lange ohne Tastendruck, dann abdunkeln. 0 = nie
const unsigned long AUS_NACH_MS = 10000;         // danach noch so lange: auf Akku ganz aus, am Kabel nur das Display
const unsigned long ALARM_FRIST_MS = 4000;  // so lange gilt der erste Druck

// ---------- Zustand ----------

enum Ansicht { KAMERA, EINSTELLUNGEN, AUS };
Ansicht ansicht = KAMERA;

// Tastendrücke werden gesammelt, damit sie auch während eines Downloads zählen
bool tasteA = false, tasteB = false, tasteC = false;
unsigned long mitteSeit = 0;         // Kamera-Ansicht: seit wann die Mitte gedrückt ist, 0 = nicht

struct KameraZustand {               // zuletzt bekannter Zustand, -1 = unbekannt
  int licht = -1, nacht = -1, mikrofon = -1;
  bool laden = true;                 // soll (neu) abgefragt werden
  bool fehler = false;
};
std::vector<frigate::Kamera> kameras;
std::vector<KameraZustand> zustaende;
int kameraIndex = 0;

uint8_t* jpgPuffer = nullptr;
size_t jpgGroesse = 0;
bool angemeldet = false, kamerasGeladen = false;
unsigned long naechsterVersuch = 0, letztesBild = 0;
bool startLive = false;              // ein echtes Bild der gewählten Kamera ist da
bool tonAn = false;                  // nach dem Einschalten immer aus

frigate::Kamera& kamera() { return kameras[kameraIndex]; }
KameraZustand& zustand() { return zustaende[kameraIndex]; }

const String& kameraName() { return kamera().name; }   // so heißt sie in Frigate

#ifdef TESTFOTO
unsigned long testBis = 0;           // bis dahin steuert das Testskript, echte Tasten zählen nicht
const int ECHT_AN = 9;               // Testversion: Kameras wirklich einschalten
void testfoto();
int testAkku = -1;                   // Testversion: vorgegebener Akkustand, +1000 = lädt
#endif

// ---------- Akku ----------

int akku = -1;                       // Prozent, geschätzt aus den vier Stufen des Chips. -1 = unbekannt
bool akkuLaedt = false;
bool amAkku = false;                 // kein USB-Strom

int lautstaerke = 80;                // 20-100 %, bleibt nach einem Neustart gespeichert

// ---------- Helligkeit und Stromsparen: Zustand ----------

enum Strom { WACH, DUNKEL, STANDBY };
Strom strom = WACH;
bool displayAus = false;
unsigned long letzteTaste = 0;
int ausWahl = 0;                     // Platz in AUS_SEKUNDEN, bleibt nach einem Neustart gespeichert

// Weiches Überblenden der Helligkeit. Läuft über einen Timer, damit es auch während
// eines Bild-Downloads gleichmäßig bleibt
// ---------- Wächter ----------
// Bleibt das Programm hängen, startet es sich selbst neu und merkt sich die Stelle (siehe /version)

enum Ort { O_TASTEN = 1, O_SERVER, O_AKKU, O_BEFEHLE, O_STROM, O_ANZEIGE, O_NETZ, O_KAMERA };
const unsigned long HAENGT_MS = 15000;
volatile uint8_t ort = 0;
volatile unsigned long lebtSeit = 0;             // letzter Durchlauf von loop(), 0 = noch nicht gestartet
volatile unsigned long netzSeit = 0, befehlSeit = 0;   // laufende Hintergrundarbeit, 0 = keine
unsigned long stauMs = 0;                        // längster Aufenthalt an einer Stelle ...
uint8_t stauOrt = 0;                             // ... und wo
RTC_NOINIT_ATTR uint32_t haengerMarke, haengerOrt;
const uint32_t HAENGER_MARKE = 0x4A3B2C1D;

void waechter() {
  unsigned long jetzt = millis(), n = netzSeit, b = befehlSeit, l = lebtSeit;
  uint8_t wo = l && (long)(jetzt - l) > (long)HAENGT_MS ? ort : n && (long)(jetzt - n) > 60000 ? O_NETZ
             : b && (long)(jetzt - b) > 120000 ? O_KAMERA : 0;
  if (!wo) return;
  haengerOrt = wo;
  haengerMarke = HAENGER_MARKE;
  esp_restart();
}

unsigned long ortSeit = 0;
void betrete(uint8_t neu) {
  unsigned long jetzt = millis();
  if (ort && jetzt - ortSeit > stauMs) { stauMs = jetzt - ortSeit; stauOrt = ort; }
  ortSeit = max(1UL, jetzt);
  lebtSeit = ortSeit;
  ort = neu;
}

volatile float hell = 0, hellZiel = 0, hellSchritt = 0;
void blendeSchritt(void*) {
  waechter();
  if (hell == hellZiel) return;
  float neu = hell < hellZiel ? min(hell + hellSchritt, (float)hellZiel) : max(hell - hellSchritt, (float)hellZiel);
  hell = neu;
  M5.Display.setBrightness((uint8_t)neu);
}
void blende(float ziel, float dauerMs) {
  hellSchritt = max(0.2f, fabsf(ziel - hell) * 10 / dauerMs);   // ein Schritt alle 10 ms
  hellZiel = ziel;
}
uint8_t normaleHelligkeit() { return amAkku ? HELLIGKEIT_AKKU : HELLIGKEIT; }

// Akku mit Prozentzahl, rechtsbündig. Gibt zurück, wo links davon Platz ist
int maleAkku(int rechts, int my) {
  if (akku < 0) return rechts;
  uint16_t farbe = akkuLaedt ? F_TON : akku <= 10 ? F_ALARM : akku <= 25 ? F_LICHT : F_TEXT;
  const uint16_t rand = ui::mische(F_HINTERGRUND, F_NEBEN, 0.75f);
  const int x = rechts - 28;
  ui::rund(x, my - 7, 25, 14, 4, rand);
  ui::rund(x + 1, my - 6, 23, 12, 3, F_HINTERGRUND);
  ui::rund(x + 2, my - 5, max(4, 21 * akku / 100), 10, 2, farbe);
  ui::rund(x + 26, my - 2, 2, 4, 1, rand);
  if (akkuLaedt) ui::symbol(ui::ICON_BLITZ, x + 13, my, F_TEXT);
  String t = String(akku) + " %";
  ui::text(ui::SCHRIFT_KLEIN, t, x - 5, my, F_TEXT, ui::RECHTS);
  return x - 5 - ui::textBreite(ui::SCHRIFT_KLEIN, t);
}

// ---------- WLAN-Zeichen ----------

int wlanBalken = -1;                 // 1-3 = Empfang, 0 = keine Verbindung, -1 = verbindet zum ersten Mal
bool serverWeg = false;              // WLAN ist da, aber Frigate antwortet nicht
int bildFehler = 0, letzterBildFehler = 0;   // für /version

// Drei Bögen wie beim Handy, ohne Verbindung rot durchgestrichen. Rückgabe: wo links davon Platz ist
int maleWlan(int rechts, int my) {
  const float mx = rechts - 9, unten = my + 6;
  const bool weg = wlanBalken == 0;
  const uint16_t blass = ui::mische(F_HINTERGRUND, F_NEBEN, 0.45f);
  auto farbe = [&](int ab) { return weg ? F_ALARM : wlanBalken >= ab ? F_TEXT : blass; };
  ui::ring(mx, unten, 13.5f, 2.6f, 0.875f, 0.25f, farbe(3));
  ui::ring(mx, unten, 9, 2.6f, 0.875f, 0.25f, farbe(2));
  ui::kreis(mx, unten - 2.2f, 2.2f, farbe(1));
  if (weg) {                         // Strich mit dunklem Rand, damit er sich von den Bögen abhebt
    for (int i = 0; i <= 30; i++) ui::kreis(mx - 7.5f + i * 0.5f, my - 7.5f + i * 0.5f, 2.1f, F_HINTERGRUND);
    for (int i = 0; i <= 30; i++) ui::kreis(mx - 7.5f + i * 0.5f, my - 7.5f + i * 0.5f, 1.2f, F_ALARM);
  }
  return rechts - 20;
}

// Akku und WLAN rechts oben. Rückgabe: wo links davon Platz ist
int maleStatus(int my) {
  int x = maleAkku(310, my);
  return maleWlan(akku < 0 ? x : x - 9, my) - 10;
}

// ---------- Ansicht "Kameras aus": Zustand ----------

enum AusPhase { GEHT_AUS, RUHE, GEHT_AN, FERTIG };
AusPhase ausPhase = RUHE;
const int KREIS_X = 160, KREIS_Y = 106, KREIS_R = 43, KREIS_FELD = 112;   // Feld = Kantenlänge
bool halteHinweis = false;           // Fußleiste erklärt gerade das Halten

// ---------- Fußleiste mit Tastensymbolen und Kurzmeldungen ----------

String toastText;
bool toastFehler = false;
unsigned long toastBis = 0;

void maleFuss() {
  if (toastText.length()) {
    int b = ui::textBreite(ui::SCHRIFT_KLEIN, toastText) + 44;
    int x = (320 - b) / 2;
    ui::rund(x, FUSS_Y + 1, b, 28, 14, F_KARTE_FOKUS);
    ui::symbol(toastFehler ? ui::ICON_FEHLER_KLEIN : ui::ICON_HAKEN_KLEIN, x + 17, FUSS_Y + 15,
               toastFehler ? F_LICHT : F_TON);
    ui::text(ui::SCHRIFT_KLEIN, toastText, x + 32, FUSS_Y + 15, F_TEXT);
    return;
  }
  if (halteHinweis) {
    ui::text(ui::SCHRIFT_KLEIN, "Halten: alle Kameras ausschalten", 160, FUSS_Y + 16, F_TEXT, ui::MITTE);
    return;
  }
  if (ansicht == AUS) {
    if (ausPhase != RUHE) return;
    ui::rund(97, FUSS_Y + 1, 126, 28, 14, F_KARTE_FOKUS);
    ui::symbol(ui::ICON_POWER_KLEIN, 116, FUSS_Y + 15, F_TON);
    ui::text(ui::SCHRIFT_KLEIN, "Einschalten", 132, FUSS_Y + 15, F_TEXT);
    return;
  }
  ui::symbol(ui::ICON_LINKS, 68, FUSS_Y + 16, F_TEXT);
  ui::symbol(ansicht == KAMERA ? ui::ICON_ZAHNRAD : ui::ICON_OK, 160, FUSS_Y + 16, F_TEXT);
  ui::symbol(ui::ICON_RECHTS, 252, FUSS_Y + 16, F_TEXT);
}

void zeichneFuss() { ui::male(0, FUSS_Y, 320, 32, F_HINTERGRUND, maleFuss); }

void toast(const String& t, bool fehler) {
  toastText = t;
  toastFehler = fehler;
  toastBis = millis() + 3000;
  zeichneFuss();
  Serial.printf("Meldung: %s\n", t.c_str());
}

void toastWeg() {
  if (!toastText.length()) return;
  toastText = "";
  zeichneFuss();
}

// ---------- Frigate im Hintergrund ----------
// Alles, was auf Frigate warten muss, läuft in einem eigenen Task. So reagieren Tasten und
// Anzeige immer sofort, auch wenn WLAN oder Server hängen.

enum NetzArt { N_VERBINDEN, N_BILD, N_ABGLEICH };
struct {
  NetzArt art;
  String kamera;                     // N_BILD
  int hoehe = BILD_H;
  uint32_t nr = 0;                   // für welche Anzeige das Bild gedacht ist
  bool anmelden = false, listeHolen = false, beimAnmelden = false;   // N_VERBINDEN
  int code = 0;
  String fehler;
  size_t laenge = 0;
  std::vector<frigate::Kamera> liste;
} netz;                              // gehört dem Task, solange netzLaeuft
std::atomic<bool> netzLaeuft{false};
bool netzOffen = false;              // Ergebnis liegt bereit
bool netzAufraeumen = false, pufferWeg = false;
uint32_t bildNr = 0;                 // zählt hoch, wenn ein laufendes Bild nicht mehr gebraucht wird
TaskHandle_t netzTaskHandle = nullptr;
#ifdef TESTFOTO
volatile bool testStau = false;      // Testversion: Frigate antwortet 8 s lang nicht
#endif

void netzTask(void*) {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
#ifdef TESTFOTO
    if (testStau) { testStau = false; vTaskDelay(pdMS_TO_TICKS(8000)); }
#endif
    netz.fehler = "";
    netz.code = 200;
    if (netz.art == N_BILD) {
      netz.laenge = frigate::ladeBild(netz.kamera, netz.hoehe, jpgPuffer, jpgGroesse, netz.code, netz.fehler, nullptr);
    } else if (netz.art == N_ABGLEICH) {
      netz.code = frigate::ladeKameras(netz.liste, netz.fehler);
    } else {
      if (netz.anmelden) netz.code = frigate::anmelden(netz.fehler);
      netz.beimAnmelden = netz.code != 200;
      if (!netz.beimAnmelden && netz.listeHolen) netz.code = frigate::ladeKameras(netz.liste, netz.fehler);
    }
    netzSeit = 0;
    netzLaeuft = false;
  }
}

bool netzFrei() { return !netzLaeuft && !netzOffen && !netzAufraeumen; }

void raeumeAufWennFrei() {
  if (!netzAufraeumen || netzLaeuft) return;
  frigate::trennen();
  if (pufferWeg) { free(jpgPuffer); jpgPuffer = nullptr; }
  netzOffen = netzAufraeumen = pufferWeg = false;
}

// Verbindung zu Frigate schließen, auf Wunsch auch den Bildpuffer freigeben.
// Lädt gerade noch etwas, passiert das, sobald es fertig ist
void trenneFrigate(bool mitPuffer) {
  bildNr++;
  netzAufraeumen = true;
  pufferWeg |= mitPuffer;
  raeumeAufWennFrei();
}

// ---------- Kamera-Befehle im Hintergrund ----------

enum Befehl { B_STATUS, B_LICHT, B_NACHT, B_ALARM, B_ABMELDEN, B_KAMERAS };

struct Auftrag {
  Befehl befehl;
  String ip;
  int wert = 0;
  bool ok = false;                   // ab hier das Ergebnis
  int licht = -1, nacht = -1, mikrofon = -1;
  std::vector<frigate::Kamera> liste;   // B_KAMERAS: Zustand danach
  String fehler;
};
// Gehört dem Steuer-Task, solange "beschaeftigt" gesetzt ist, sonst der loop()
Auftrag auftrag;
std::atomic<bool> beschaeftigt{false};
bool ergebnisOffen = false;
bool sitzungOffen = false;
TaskHandle_t steuerTaskHandle = nullptr;

// Was der Benutzer eingestellt haben will. Wird sofort angezeigt und dann gesendet.
struct Wunsch { bool offen = false; String ip; int wert = 0; };
Wunsch wunsch[B_ABMELDEN];
// Alle Kameras in Frigate: 0 = ausschalten, 1 = einschalten, NUR_LESEN = nur nachsehen
const int KEINER = -2, NUR_LESEN = -1;
int kameraWunsch = KEINER;

// Läuft im Steuer-Task. Die Kamera-Ansicht nutzt Frigate währenddessen nicht.
void schalteKameras(Auftrag& a) {
#ifdef TESTFOTO
  if (a.wert != ECHT_AN) {           // Testversion: nur so tun, die echten Kameras laufen weiter
    vTaskDelay(pdMS_TO_TICKS(1500));
    a.liste = kameras;
    if (a.wert >= 0) for (auto& k : a.liste) k.an = a.wert;
    a.ok = true;
    return;
  }
  a.wert = 1;
#endif
  for (int versuch = 0; versuch < 2 && a.wert >= 0; versuch++) {
    a.fehler = "";
    int code = frigate::schalteKameras(kameras, a.wert, a.fehler);
    if (code == 200) break;
    if (code != 401 || frigate::anmelden(a.fehler) != 200) return;   // Sitzung abgelaufen: neu anmelden
  }
  for (int i = 0; i < 8; i++) {      // nachsehen, ob Frigate wirklich umgeschaltet hat
    int code = frigate::ladeKameras(a.liste, a.fehler);
    if (code == 401) code = frigate::anmelden(a.fehler);
    else a.ok = code == 200;
    bool passt = a.ok;
    for (auto& k : a.liste) if (a.wert >= 0 && k.an != (bool)a.wert) passt = false;
    if (passt) return;
    vTaskDelay(pdMS_TO_TICKS(400));
  }
}

void steuerTask(void*) {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    Auftrag& a = auftrag;
    bool an;
    reolink::Nachtsicht n;
    String egal;
    switch (a.befehl) {
      case B_STATUS:
        if (reolink::liesLicht(a.ip, an, a.fehler)) { a.licht = an; a.ok = true; }
        if (reolink::liesNachtsicht(a.ip, n, a.fehler)) { a.nacht = n; a.ok = true; }
        if (a.ok && reolink::liesMikrofon(a.ip, an, egal)) a.mikrofon = an;
        break;
      case B_LICHT:
        a.ok = reolink::setzeLicht(a.ip, a.wert, a.fehler);
        // Die Kamera meldet den neuen Zustand erst nach kurzer Zeit
        for (int i = 0; i < 10; i++) {
          if (!reolink::liesLicht(a.ip, an, a.ok ? a.fehler : egal)) break;
          a.licht = an;
          if (!a.ok || a.licht == a.wert) break;
          vTaskDelay(pdMS_TO_TICKS(300));
        }
        if (a.ok && a.licht >= 0 && a.licht != a.wert) a.fehler = "Kamera hat nicht umgeschaltet";
        break;
      case B_NACHT:
        a.ok = reolink::setzeNachtsicht(a.ip, (reolink::Nachtsicht)a.wert, a.fehler);
        if (reolink::liesNachtsicht(a.ip, n, a.ok ? a.fehler : egal)) a.nacht = n;
        break;
      case B_ALARM:
#ifdef TESTFOTO
        a.ok = true;                   // Testversion: Sirene nie wirklich auslösen
#else
        a.ok = reolink::alarm(a.ip, a.fehler);
#endif
        break;
      case B_ABMELDEN:
        reolink::abmelden();
        a.ok = true;
        break;
      case B_KAMERAS:
        schalteKameras(a);
        break;
    }
    befehlSeit = 0;
    beschaeftigt = false;
  }
}

void starteBefehl(Befehl b, const String& ip, int wert = 0) {
  auftrag = Auftrag();
  auftrag.befehl = b;
  auftrag.ip = ip;
  auftrag.wert = wert;
  ergebnisOffen = true;
  if (b != B_KAMERAS) sitzungOffen = b != B_ABMELDEN;
  befehlSeit = max(1UL, millis());
  beschaeftigt = true;
  xTaskNotifyGive(steuerTaskHandle);
}

bool wirdGesendet(Befehl b) {        // für die gerade gewählte Kamera
  return (wunsch[b].offen && wunsch[b].ip == kamera().ip)
      || (ergebnisOffen && auftrag.befehl == b && auftrag.ip == kamera().ip);
}

bool steuerungFertig() {             // nichts mehr zu tun und Verbindung geschlossen?
  if (ergebnisOffen || sitzungOffen) return false;
  for (auto& w : wunsch) if (w.offen) return false;
  return true;
}

void kamerasErgebnis(const Auftrag& a);

void uebernehmeErgebnis() {
  const Auftrag& a = auftrag;
  if (a.befehl == B_ABMELDEN) return;
  if (a.befehl == B_KAMERAS) { kamerasErgebnis(a); return; }
  Serial.printf("Befehl %d %s: ok=%d licht=%d nacht=%d mikrofon=%d %s\n", a.befehl, a.ip.c_str(),
                a.ok, a.licht, a.nacht, a.mikrofon, a.fehler.c_str());
  for (size_t i = 0; i < kameras.size(); i++) {
    if (kameras[i].ip != a.ip) continue;
    KameraZustand& z = zustaende[i];
    if (a.licht >= 0) z.licht = a.licht;
    if (a.nacht >= 0) z.nacht = a.nacht;
    if (a.mikrofon >= 0) z.mikrofon = a.mikrofon;
    if (a.befehl == B_STATUS) z.fehler = !a.ok;
  }
  if (a.fehler.length() && (a.befehl != B_STATUS || (ansicht == EINSTELLUNGEN && a.ip == kamera().ip))) {
    toast(a.fehler, true);
  } else if (a.befehl == B_ALARM && a.ok) {
    toast("Alarm wird abgespielt", false);
  }
}

// Übernimmt Ergebnisse und schickt den nächsten Befehl los:
// erst Wünsche des Benutzers, dann Zustände laden, zuletzt abmelden
void steuerSchritt() {
  if (beschaeftigt || !kamerasGeladen) return;
  if (ergebnisOffen) { uebernehmeErgebnis(); ergebnisOffen = false; }
  if (WiFi.status() != WL_CONNECTED) return;
  if (netzAufraeumen) return;          // Speicher und Verbindung sind noch belegt
  if (ansicht == AUS && kameraWunsch != KEINER) {
    if (!netzFrei()) return;           // sonst nutzen zwei Tasks dieselbe Verbindung
    int w = kameraWunsch;
    kameraWunsch = KEINER;
    starteBefehl(B_KAMERAS, "", w);
    return;
  }
  if (!reolink::eingerichtet()) return;
  for (int b : { B_ALARM, B_LICHT, B_NACHT }) {
    if (!wunsch[b].offen) continue;
    wunsch[b].offen = false;
    starteBefehl((Befehl)b, wunsch[b].ip, wunsch[b].wert);
    return;
  }
  // In der Kamera-Ansicht mit Ton ist dafür zu wenig Speicher frei
  if (ansicht == EINSTELLUNGEN || (ansicht == KAMERA && !tonAn)) {
    for (size_t n = 0; n < kameras.size(); n++) {
      size_t i = (kameraIndex + n) % kameras.size();
      if (!zustaende[i].laden) continue;
      zustaende[i].laden = false;
      if (!kameras[i].ip.length()) continue;
      starteBefehl(B_STATUS, kameras[i].ip);
      return;
    }
  }
  if (ansicht != EINSTELLUNGEN && sitzungOffen) starteBefehl(B_ABMELDEN, "");
}

// ---------- Einstellungsfenster ----------

enum Karte { K_ZURUECK, K_LICHT, K_NACHT, K_TON, K_ALARM, K_AUS, K_LAUT, K_VERSION, K_ANZAHL };
// Seite 1: die gezeigte Kamera, Seite 2: das Gerät selbst
int seiteVon(int k) { return k >= K_AUS; }
float seitePos = 0;                  // 0 = Seite 1, 1 = Seite 2, dazwischen wird gewischt
int auswahl = K_ZURUECK;
unsigned long alarmSeit = 0;         // erster Druck auf Alarm, 0 = nicht gedrückt
float fokus[K_ANZAHL];               // 0..1, läuft beim Wechseln weich mit
float schalter[K_ANZAHL];            // 0 = aus, 1 = an
uint32_t gemalt[K_ANZAHL];           // Kennzahl des zuletzt gemalten Zustands

int wertVon(int k) {                 // -1 = noch unbekannt
  switch (k) {
    case K_LICHT: return wirdGesendet(B_LICHT) ? (wunsch[B_LICHT].offen ? wunsch[B_LICHT].wert : auftrag.wert) : zustand().licht;
    case K_NACHT: return wirdGesendet(B_NACHT) ? (wunsch[B_NACHT].offen ? wunsch[B_NACHT].wert : auftrag.wert) : zustand().nacht;
    case K_TON:   return tonAn;
    case K_AUS:   return ausWahl;
    case K_LAUT:  return lautstaerke / 20;
    default:      return 0;
  }
}

bool istAn(int k) {
  if (seiteVon(k)) return false;
  return k == K_NACHT ? wertVon(k) == reolink::NACHT_AN : k == K_ALARM ? alarmSeit > 0 : wertVon(k) == 1;
}

bool arbeitet(int k) {
  return (k == K_LICHT && wirdGesendet(B_LICHT)) || (k == K_NACHT && wirdGesendet(B_NACHT))
      || (k == K_ALARM && wirdGesendet(B_ALARM)) || (k == K_TON && tonAn && ton::verbindet());
}

void kartenplatz(int k, int& x, int& y) {
  int platz = k - (seiteVon(k) ? K_AUS : K_LICHT);
  float t = seitePos * seitePos * (3 - 2 * seitePos);     // sanft anfahren und bremsen
  x = (platz % 2 ? 164 : 10) + lroundf((seiteVon(k) - t) * 320);
  y = platz / 2 ? 124 : 42;
}
const int KARTE_B = 146, KARTE_H = 74;

void maleKopf() {
  float f = fokus[K_ZURUECK];
  ui::rund(8, 5, 92, 28, 14, ui::mische(F_KARTE, F_AKZENT, f));
  uint16_t farbe = ui::mische(F_NEBEN, F_TEXT, f);
  ui::symbol(ui::ICON_ZURUECK, 25, 19, farbe);
  ui::text(ui::SCHRIFT_KLEIN, "Zurück", 40, 19, farbe);
  int rechts = maleStatus(19);
  ui::text(ui::SCHRIFT_NORMAL, seiteVon(auswahl) ? zugang.geraetName : kameraName(),
           rechts, 19, F_TEXT, ui::RECHTS);
}

String ausText() {
  int s = AUS_SEKUNDEN[ausWahl];
  return !s ? String("Nie") : s < 60 ? String(s) + " Sek" : String(s / 60) + " Min";
}

bool suchtUpdate = false;            // Druck auf "Version", Antwort des Raspi steht noch aus

int maleK;                           // welche Karte maleKarte() zeichnen soll
void maleKarte() {
  static const char* TITEL[] = { "", "Licht", "Nachtsicht", "Ton", "Alarm", "Ausschalten", "Lautstärke", "Version" };
  static const uint16_t FARBE[] = { 0, F_LICHT, F_NACHT, F_TON, F_ALARM, F_AKZENT, F_AKZENT, F_AKZENT };
  const int k = maleK;
  int x, y;
  kartenplatz(k, x, y);
  uint16_t grund = ui::mische(F_KARTE, F_KARTE_FOKUS, fokus[k]);
  if (k == K_ALARM) grund = ui::mische(grund, F_ALARM, schalter[k] * 0.35f);

  // Fokusrahmen: farbige Fläche mit etwas kleinerer Karte darauf
  ui::rund(x, y, KARTE_B, KARTE_H, 14, ui::mische(F_HINTERGRUND, k == K_ALARM && alarmSeit ? F_ALARM : F_AKZENT, fokus[k]));
  ui::rund(x + 2, y + 2, KARTE_B - 4, KARTE_H - 4, 12, grund);

  ui::kreis(x + 29, y + 27, 17, ui::mische(ui::mische(F_FLAECHE, F_NEBEN, fokus[k] * 0.2f), FARBE[k], schalter[k]));
  const ui::Symbol& icon = k == K_LICHT ? (istAn(k) ? ui::ICON_LICHT_AN : ui::ICON_LICHT_AUS)
                         : k == K_NACHT ? ui::ICON_NACHT
                         : k == K_TON   ? (istAn(k) ? ui::ICON_TON_AN : ui::ICON_TON_AUS)
                         : k == K_AUS   ? ui::ICON_UHR
                         : k == K_LAUT  ? ui::ICON_TON_AN
                         : k == K_VERSION ? ui::ICON_INFO : ui::ICON_ALARM;
  ui::symbol(icon, x + 29, y + 27, ui::mische(F_TEXT, F_HINTERGRUND, schalter[k]));
  ui::text(ui::SCHRIFT_FETT, k == K_ALARM && alarmSeit ? "Bestätigen" : TITEL[k], x + 13, y + 58, F_TEXT);

  // Rechts oben: Schalter, Auswahl oder Ladeanzeige
  const int rx = x + KARTE_B - 14, my = y + 27;
  if (k == K_ALARM) {
    if (alarmSeit) {                 // Restzeit
      float rest = 1 - min(1.0f, (millis() - alarmSeit) / (float)ALARM_FRIST_MS);
      ui::rund(rx - 60, my - 2, 60, 4, 2, ui::mische(grund, F_TEXT, 0.25f));
      if (rest > 0.07f) ui::rund(rx - 60, my - 2, 60 * rest, 4, 2, F_TEXT);
    } else if (arbeitet(k)) ui::ladekreis(rx - 12, my, 7, F_NEBEN);
    return;
  }
  if (seiteVon(k)) {
    if (k == K_VERSION && suchtUpdate) { ui::ladekreis(rx - 12, my, 7, F_AKZENT); return; }
    const bool knopf = k != K_VERSION;   // nur was man ändern kann, sieht wie ein Knopf aus
    String t = k == K_VERSION ? fernupdate::versionKurz() : k == K_LAUT ? String(lautstaerke) + " %" : ausText();
    int b = max(44, ui::textBreite(ui::SCHRIFT_KLEIN, t) + 20);
    if (knopf) ui::rund(rx - b, my - 11, b, 22, 11, F_FLAECHE);
    ui::text(ui::SCHRIFT_KLEIN, t, rx - (knopf ? b / 2 : 4), my, F_TEXT, knopf ? ui::MITTE : ui::RECHTS);
    return;
  }
  int wert = wertVon(k);
  if (wert < 0) {
    if (!reolink::eingerichtet() || zustand().fehler || !kamera().ip.length()) {
      ui::symbol(ui::ICON_FEHLER_KLEIN, rx - 10, my, F_NEBEN);
    } else {                         // Platzhalter, der sanft pulsiert
      float puls = 0.5f + 0.5f * sinf(millis() / 220.0f);
      ui::rund(rx - 40, my - 11, 40, 22, 11, ui::mische(grund, F_FLAECHE, 0.35f + 0.65f * puls));
    }
    return;
  }
  int links;
  if (k == K_NACHT) {
    const char* t = wert == reolink::NACHT_AN ? "An" : wert == reolink::NACHT_AUS ? "Aus" : "Auto";
    ui::rund(rx - 44, my - 11, 44, 22, 11, F_FLAECHE);
    ui::text(ui::SCHRIFT_KLEIN, t, rx - 22, my, wert == reolink::NACHT_AN ? F_NACHT : F_TEXT, ui::MITTE);
    links = rx - 44;
  } else {
    ui::rund(rx - 40, my - 11, 40, 22, 11, ui::mische(F_FLAECHE, FARBE[k], schalter[k]));
    ui::kreis(rx - 29 + 18 * schalter[k], my, 8, F_TEXT);
    links = rx - 40;
  }
  if (arbeitet(k)) ui::ladekreis(links - 14, my, 6, F_NEBEN);
}

// Alle Karten samt Seitenpunkten, für das Wischen zwischen den Seiten
void maleKarten() {
  for (int k = K_LICHT; k < K_ANZAHL; k++) {
    int x, y;
    kartenplatz(k, x, y);
    maleK = k;
    if (x > -KARTE_B && x < 320) maleKarte();
  }
  for (int i = 0; i < 2; i++)
    ui::kreis(155 + i * 10, 203, 2.5f, ui::mische(F_FLAECHE, F_TEXT, i ? seitePos : 1 - seitePos));
}

// Malt nur die Teile neu, die sich seit dem letzten Mal sichtbar geändert haben
void zeichneEinstellungen(bool alles) {
  static unsigned long zuletzt = 0;
  float dt = min(50UL, millis() - zuletzt);
  zuletzt = millis();
  const float zielSeite = seiteVon(auswahl);
  const bool wischt = !alles && seitePos != zielSeite;
  if (alles) seitePos = zielSeite;
  else seitePos += constrain(zielSeite - seitePos, -dt / 220, dt / 220);
  for (int k = 0; k < K_ANZAHL; k++) {
    auto laufe = [&](float& w, bool an, float dauer) {
      w = alles ? an : an ? min(1.0f, w + dt / dauer) : max(0.0f, w - dt / dauer);
    };
    laufe(fokus[k], k == auswahl, 110);
    laufe(schalter[k], istAn(k), 160);
    bool bewegt = arbeitet(k) || (k == K_VERSION && suchtUpdate) || (k == K_ALARM && alarmSeit)
               || (k != K_ZURUECK && wertVon(k) < 0 && !zustand().fehler);
    uint32_t kennzahl = (uint32_t)(fokus[k] * 31) | (uint32_t)(schalter[k] * 31) << 5
                      | (uint32_t)(wertVon(k) + 1) << 10 | (uint32_t)zustand().fehler << 13
                      | (uint32_t)(alarmSeit > 0) << 14 | (bewegt ? (millis() / 25) << 16 | 1u << 15 : 0);
    if (k == K_ZURUECK) kennzahl = kennzahl << 1 | seiteVon(auswahl);
    if (!alles && kennzahl == gemalt[k]) continue;
    gemalt[k] = kennzahl;
    if (k == K_ZURUECK) { ui::male(0, 0, 320, 38, F_HINTERGRUND, maleKopf); continue; }
    if (alles || wischt || seiteVon(k) != seiteVon(auswahl)) continue;
    int x, y;
    maleK = k;
    kartenplatz(k, x, y);
    ui::male(x, y, KARTE_B, KARTE_H, F_HINTERGRUND, maleKarte);
  }
  if (alles || wischt) ui::male(0, 40, 320, 167, F_HINTERGRUND, maleKarten);
}

void maleKameraKopf();
void starteTon() { ton::hoere(tonAn && kamerasGeladen ? kamera().tonStream : String("")); }

void oeffneEinstellungen() {
  ansicht = EINSTELLUNGEN;
  auswahl = K_ZURUECK;
  alarmSeit = 0;
  toastText = "";
  zustand().laden = true;            // bekannter Zustand steht sofort da, wird still aufgefrischt
  trenneFrigate(true);               // Platz für Ton + verschlüsselte Kamera-Verbindung
  M5.Display.fillScreen(F_HINTERGRUND);
  zeichneEinstellungen(true);
  zeichneFuss();
  Serial.printf("Einstellungen %s: licht=%d nacht=%d, Speicher %u/%u\n", kamera().name.c_str(),
                zustand().licht, zustand().nacht, (unsigned)heap_caps_get_free_size(MALLOC_CAP_8BIT),
                (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
}

void schliesseEinstellungen() {
  ansicht = KAMERA;
  toastText = "";
  letztesBild = 0;
  M5.Display.fillScreen(F_HINTERGRUND);
  ui::male(0, 0, 320, BILD_Y, F_HINTERGRUND, maleKameraKopf);
  zeichneFuss();
  Serial.println("Kamera-Ansicht");
}

void setzeLautstaerke(int prozent) {
  lautstaerke = constrain(prozent / 20 * 20, 20, 100);
  M5.Speaker.setVolume(lautstaerke * 255 / 100);
}

void druecke(int k) {
  if (k == K_ZURUECK) { schliesseEinstellungen(); return; }
  if (k == K_TON) {
    if (!kamera().tonStream.length()) { toast("Diese Kamera hat keinen Ton", true); return; }
    tonAn = !tonAn;
    starteTon();
    if (tonAn && zustand().mikrofon == 0) toast("Tonaufnahme der Kamera ist aus", true);
    else toastWeg();
    return;
  }
  if (k == K_AUS) {
    ausWahl = (ausWahl + 1) % (sizeof(AUS_SEKUNDEN) / sizeof(AUS_SEKUNDEN[0]));
    Preferences p;
    p.begin("geraet", false);
    p.putUShort("aussek", AUS_SEKUNDEN[ausWahl]);
    p.end();
    Serial.printf("Ausschalten nach %s\n", ausText().c_str());
    return;
  }
  if (k == K_LAUT) {                 // gilt sofort, auch für laufenden Ton
    setzeLautstaerke(lautstaerke % 100 + 20);
    Preferences p;
    p.begin("geraet", false);
    p.putUShort("laut", lautstaerke);
    p.end();
    if (tonAn) toastWeg();
    else toast("Zum Hören Ton auf Seite 1 einschalten", false);
    return;
  }
  if (k == K_VERSION) {
    if (suchtUpdate) return;
    if (WiFi.status() != WL_CONNECTED) { toast("Kein WLAN", true); return; }
    suchtUpdate = true;
    fernupdate::suche();
    toast("Suche nach Updates …", false);
    return;
  }
  if (!reolink::eingerichtet()) { toast("Kamera-Zugang fehlt", true); return; }
  if (!kamera().ip.length()) { toast("Kamera-Adresse unbekannt", true); return; }
  if (k == K_ALARM) {
    if (!alarmSeit) { alarmSeit = millis(); toastWeg(); return; }
    alarmSeit = 0;
    wunsch[B_ALARM] = { true, kamera().ip, 1 };
    return;
  }
  if (wertVon(k) < 0) {              // Zustand noch unbekannt: nicht blind umschalten
    if (zustand().fehler) { zustand().fehler = false; zustand().laden = true; toastWeg(); }
    return;
  }
  int neu;
  if (k == K_LICHT) neu = !wertVon(k);
  else neu = wertVon(k) == reolink::NACHT_AUTO ? reolink::NACHT_AN
           : wertVon(k) == reolink::NACHT_AN ? reolink::NACHT_AUS : reolink::NACHT_AUTO;
  toastWeg();
  wunsch[k == K_LICHT ? B_LICHT : B_NACHT] = { true, kamera().ip, neu };
}

void einstellungenSchritt() {
  if (tasteA || tasteC) {
    auswahl = (auswahl + (tasteC ? 1 : -1) + K_ANZAHL) % K_ANZAHL;
    alarmSeit = 0;
  }
  bool ok = tasteB;
  tasteA = tasteB = tasteC = false;
  if (ok) druecke(auswahl);
  if (ansicht != EINSTELLUNGEN) return;
  if (alarmSeit && millis() - alarmSeit > ALARM_FRIST_MS) alarmSeit = 0;

  static String tonAlt;
  String t = ton::meldung();
  if (t != tonAlt) {
    tonAlt = t;
    // Ist die Tonaufnahme aus, wurde das beim Einschalten schon gesagt
    if (t.length() && !ton::verbindet() && zustand().mikrofon != 0) toast(t, true);
  }
  zeichneEinstellungen(false);
}

// ---------- Kamera-Ansicht ----------

String kopfFehler;                   // z. B. "Nicht gefunden". Fehlt die Verbindung, zeigt das WLAN-Zeichen es

void maleKameraKopf() {
  int rechts = maleStatus(14);
  if (!kamerasGeladen || ansicht == AUS) return;
  ui::text(ui::SCHRIFT_NORMAL, kameraName(), 10, 14, F_TEXT);
  if (tonAn) ui::symbol(ui::ICON_TON_KLEIN, 10 + ui::textBreite(ui::SCHRIFT_NORMAL, kameraName()) + 16, 14, F_TON);
  if (kopfFehler.length()) {
    ui::text(ui::SCHRIFT_KLEIN, kopfFehler, rechts, 14, F_LICHT, ui::RECHTS);
    return;
  }
  int n = kameras.size();            // ein Punkt pro Kamera
  for (int i = 0; i < n; i++) {
    bool hier = i == kameraIndex;
    ui::kreis(rechts - 4 - (n - 1 - i) * 12, 14, hier ? 3.5f : 2.5f, hier ? F_TEXT : ui::mische(F_FLAECHE, F_NEBEN, 0.3f));
  }
}

void zeichneKameraKopf() { ui::male(0, 0, 320, BILD_Y, F_HINTERGRUND, maleKameraKopf); }

// Empfang mit etwas Trägheit, damit das Zeichen nicht zappelt
unsigned long wlanWegSeit = 0;       // 0 = verbunden
void pruefeWlan() {
  static unsigned long zuletzt = 0;
  static float staerke = 0;
  if (millis() - zuletzt < 500) return;
  zuletzt = millis();
  int neu = wlanBalken;
  if (WiFi.status() != WL_CONNECTED) {
    staerke = 0;
    if (wlanBalken >= 0) neu = 0;    // beim Einschalten noch nicht rot
  } else if (serverWeg) neu = 0;
  else {
    float jetzt = WiFi.RSSI();
    staerke = staerke ? staerke * 0.8f + jetzt * 0.2f : jetzt;
    auto ab = [&](int stufe, float grenze) { return staerke > grenze - (wlanBalken >= stufe ? 2 : -2); };
    neu = ab(3, -65) ? 3 : ab(2, -75) ? 2 : 1;
  }
  if (neu == wlanBalken) return;
  wlanBalken = neu;
  if (ansicht != EINSTELLUNGEN) zeichneKameraKopf();
  else ui::male(0, 0, 320, 38, F_HINTERGRUND, maleKopf);
}

// Geschätzter Verbrauch in mA nach den Datenblättern. Es kommt nur auf das Verhältnis der Zustände an,
// den Rest gleicht akku.cpp am Akku-Chip ab. 98 mA = Zustand bei der Messung (Version 9, Kamerabild auf Akku)
bool sparsam = false;                // siehe sparSchritt()
float last() {
  return ((sparsam ? 45 : 95) + 45 + hell * 40 / 255 + (tonAn ? 5 + 24 * lautstaerke * lautstaerke / 10000 : 0) + 10) / 98.0f;
}

void pruefeAkku() {
  static unsigned long zuletzt = 0;
  static int vorher = -2;
  if (zuletzt && millis() - zuletzt < 2000) return;
  const uint32_t vergangen = zuletzt ? millis() - zuletzt : 0;
  zuletzt = millis();
  int stand = M5.Power.getBatteryLevel();
  bool laedt = M5.Power.isCharging() == m5::Power_Class::is_charging;
#ifdef TESTFOTO
  if (testAkku >= 0) { stand = testAkku % 1000; laedt = testAkku >= 1000; }
#endif
  bool voll = !laedt && M5.Power.getChargeState() == m5::charge_state_t::full;
#ifdef TESTFOTO
  if (testAkku >= 0) voll = false;
#endif
  bool akkubetrieb = !laedt && !voll;
  int jetzt = stand + (laedt ? 1000 : 0) + (akkubetrieb ? 2000 : 0);
  bool stabil = jetzt == vorher || vorher == -2;   // einzelne Ausreißer nicht anzeigen
  vorher = jetzt;
  if (stabil && akkubetrieb != amAkku) {
    amAkku = akkubetrieb;
    if (strom == WACH) blende(normaleHelligkeit(), 500);
  }
  if (!stabil || stand < 0) return;
  stand = akkustand::schritt(stand, laedt, voll, vergangen, last());
  if (stand == akku && laedt == akkuLaedt) return;
  akku = stand;
  akkuLaedt = laedt;
  Serial.printf("Akku: %d %%%s\n", akku, akkuLaedt ? ", lädt" : "");
  if (ansicht != EINSTELLUNGEN) zeichneKameraKopf();
  else ui::male(0, 0, 320, 38, F_HINTERGRUND, maleKopf);
}

struct { const ui::Symbol* icon; String titel, text; bool laedt; } seite;

void maleSeite() {
  ui::kreis(160, BILD_Y + 52, 30, F_KARTE);
  ui::symbol(*seite.icon, 160, BILD_Y + 52, F_TEXT);
  ui::text(ui::SCHRIFT_TITEL, seite.titel, 160, BILD_Y + 106, F_TEXT, ui::MITTE);
  ui::text(ui::SCHRIFT_KLEIN, seite.text, 160, BILD_Y + 130, F_NEBEN, ui::MITTE);
  if (seite.laedt) ui::ladekreis(160, BILD_Y + 156, 8, F_AKZENT);
}

// Ganzseitige Meldung statt Kamerabild. laedt = drehende Anzeige
void zeigeSeite(const ui::Symbol& icon, const String& titel, const String& text, bool laedt = false) {
  bool neu = titel != seite.titel || text != seite.text;
  static unsigned long zuletzt = 0;
  if (!neu && !(laedt && millis() - zuletzt >= 33)) return;
  zuletzt = millis();
  seite = { &icon, titel, text, laedt };
  if (neu) {
    ui::male(0, BILD_Y, 320, BILD_H, F_HINTERGRUND, maleSeite);
    Serial.printf("Seite: %s - %s\n", titel.c_str(), text.c_str());
  } else {
    ui::male(140, BILD_Y + 144, 40, 26, F_HINTERGRUND, maleSeite);
  }
}

// Bildmaße aus dem JPEG-Kopf (SOF-Marker) lesen
void jpegMasse(const uint8_t* p, size_t laenge, int& b, int& h) {
  b = h = 0;
  for (size_t i = 2; i + 8 < laenge && p[i] == 0xFF; ) {
    if (p[i + 1] >= 0xC0 && p[i + 1] <= 0xC2) {
      h = (p[i + 5] << 8) | p[i + 6];
      b = (p[i + 7] << 8) | p[i + 8];
      return;
    }
    i += 2 + ((p[i + 2] << 8) | p[i + 3]);
  }
}

// ---------- Helligkeit und Stromsparen ----------

void wecke() {
  if (displayAus) {
    displayAus = false;
    M5.Display.wakeup();
    M5.Power.Ip5306.setChargeCurrent(LADESTROM_MA, nullptr);
    letztesBild = 0;
  }
  strom = WACH;
  toastWeg();
  blende(normaleHelligkeit(), 250);
  Serial.println("Strom: wach");
}

// Merkt sich den Tastendruck. false = er hat nur das Display geweckt und zählt sonst nicht
bool tasteZaehlt() {
  letzteTaste = millis();
  if (strom == WACH) return true;
  wecke();
  return false;
}

// Ganz aus: der Akku-Chip nimmt den Strom weg, sobald der ESP32 schläft.
// Danach geht das Gerät nur noch mit dem roten Knopf (oder dem USB-Kabel) an
void ausschalten() {
  Serial.println("Strom: aus");
  Serial.flush();
  akkustand::sichere();
  WiFi.disconnect(true);
  M5.Power.powerOff();
}

void ladeGeraet() {
  Preferences p;
  p.begin("geraet", false);
  int sekunden = p.getUShort("aussek", 0xFFFF);
  if (sekunden == 0xFFFF) {          // bis Version 6 in Minuten gespeichert
    sekunden = p.getUShort("ausmin", 0xFFFF);
    sekunden = sekunden == 0xFFFF ? 30 : min(sekunden, 15) * 60;
  }
  setzeLautstaerke(p.getUShort("laut", 80));
  p.end();
  for (size_t i = 0; i < sizeof(AUS_SEKUNDEN) / sizeof(AUS_SEKUNDEN[0]); i++)
    if (AUS_SEKUNDEN[i] == sekunden) ausWahl = i;
  Serial.printf("Ausschalten nach %s\n", ausText().c_str());
}

// Auf Akku schläft das Funkteil zwischen den Bildern, und es wird seltener danach gefragt. Beim Start, für
// Animationen, Ton und am Kabel gibt es volle Leistung.
// Der Prozessortakt bleibt immer gleich: Ihn bei laufendem WLAN umzuschalten reißt die Verbindung ab
void setzeSparen(bool soll) {
  if (soll == sparsam) return;
  sparsam = soll;
  WiFi.setSleep(soll);
}
void sparSchritt() {
  setzeSparen(amAkku && !tonAn && !beschaeftigt && startLive && ansicht == KAMERA && !mitteSeit);
}

void stromSchritt() {
  sparSchritt();
  if (ansicht == AUS && ausPhase != RUHE) letzteTaste = millis();   // gerade wird geschaltet
  unsigned long ruhe = millis() - letzteTaste;
  const unsigned long dunkelNach = AUS_SEKUNDEN[ausWahl] * 1000UL;
  if (strom == WACH && dunkelNach && ruhe > dunkelNach) {
    strom = DUNKEL;
    blende(normaleHelligkeit() / 6, 700);
    Serial.println("Strom: dunkel");
    if (amAkku && !tonAn) {
      toast("Geht gleich aus, an mit rotem Knopf", false);
      toastBis = millis() + AUS_NACH_MS;
    }
  } else if (strom == DUNKEL && ruhe > dunkelNach + AUS_NACH_MS) {
    strom = STANDBY;
    blende(0, 400);
    Serial.println("Strom: Display aus");
  } else if (strom == STANDBY && !displayAus && hell == 0) {
    displayAus = true;
    if (ansicht == EINSTELLUNGEN) schliesseEinstellungen();   // meldet auch die Kamera-Sitzung ab
    if (!tonAn) trenneFrigate(false);
    M5.Display.sleep();
    M5.Power.Ip5306.setChargeCurrent(150, nullptr);
  } else if (displayAus && amAkku && !tonAn) {   // wer zuhört, hört bei dunklem Display weiter
    // Erst Kamera-Sitzung schließen und ein neues Update bestätigen, aber nicht ewig darauf warten
    bool bereit = !beschaeftigt && !sitzungOffen && fernupdate::bestaetigt();
    if (bereit || ruhe > dunkelNach + AUS_NACH_MS + 60000) ausschalten();
  }
}

void pruefeTasten() {
  M5.update();
#ifdef TESTFOTO
  if (millis() < testBis) return;
#endif
  if (M5.BtnA.wasPressed() && tasteZaehlt()) tasteA = true;
  if (M5.BtnB.wasPressed() && tasteZaehlt()) {
    if (ansicht == KAMERA && kamerasGeladen) mitteSeit = millis();   // kurz oder lang? zeigt sich beim Loslassen
    else tasteB = true;
  }
  if (M5.BtnB.wasReleased() && mitteSeit) { mitteSeit = 0; tasteB = true; }
  if (M5.BtnC.wasPressed() && tasteZaehlt()) tasteC = true;
}

// ---------- Alle Kameras aus- und einschalten ----------

#ifdef TESTFOTO
bool testHalten = false;
#endif
float kreisOffen = 0, kreisVoll = 0;     // 0..1: aufgeklappt, gefüllt
float ausBogen = 0, ausGruen = 0;        // 0..1: Länge des Bogens, Farbe von Rot nach Grün
float ausDrehung = 0;                    // Anfang des Bogens in Umdrehungen
unsigned long startSeit = 0;             // Kameras wurden gerade eingeschaltet, siehe auch startLive
uint32_t startSumme = 0;
String ausTexte;

bool alleAus() {
  for (auto& k : kameras) if (k.an) return false;
  return true;
}

float federnd(float t) {                 // schwingt am Ende leicht über
  t -= 1;
  return 1 + 2.2f * t * t * t + 1.2f * t * t;
}

void maleHaltekreis() {
  float s = federnd(kreisOffen);
  if (kreisOffen <= 0 || s <= 0.02f) return;
  // Nichts dahinter: das Kamerabild bleibt unverändert sichtbar
  ui::ring(KREIS_X, KREIS_Y, KREIS_R * s, 7 * s, 0, 1, F_TEXT, 0.35f);
  ui::ring(KREIS_X, KREIS_Y, KREIS_R * s, 7 * s, 0, kreisVoll, F_ALARM);
  ui::symbol(ui::ICON_POWER, KREIS_X, KREIS_Y, F_ALARM, kreisOffen * 2 - 1);
}

bool mitteGedrueckt() {
#ifdef TESTFOTO
  while (Serial.available()) {
    char ch = Serial.read();
    if (ch == 'h') testHalten = false;
    if (ch == 'S') { unsigned long t = millis(); testfoto(); mitteSeit += millis() - t; }
  }
  if (testHalten || millis() < testBis) return testHalten;
#endif
  return M5.BtnB.isPressed();
}

// Roter Kreis klappt über dem Bild auf und füllt sich, solange die Mitte gehalten wird.
// true = voll geworden, false = vorher losgelassen (der Kreis ist dann wieder zugeklappt)
bool haltekreis() {
  const int x = KREIS_X - KREIS_FELD / 2, y = KREIS_Y - KREIS_FELD / 2;
  // Das Bild unter dem Kreis merken, damit er sauber darüber liegt und spurlos verschwindet
  const size_t noetig = KREIS_FELD * KREIS_FELD * 2 * FEIN * FEIN;
  uint16_t* eigen = (uint16_t*)malloc(noetig);
  uint16_t* bild = eigen ? eigen : netzFrei() && jpgPuffer && jpgGroesse >= noetig ? (uint16_t*)jpgPuffer : nullptr;
  if (bild) M5.Display.readRect(x * FEIN, y * FEIN, KREIS_FELD * FEIN, KREIS_FELD * FEIN, bild);
  kreisOffen = kreisVoll = 0;
  halteHinweis = true;
  toastText = "";
  zeichneFuss();

  const unsigned long beginn = millis(), vorlauf = beginn - mitteSeit;
  unsigned long vorher = beginn;
  int bilder = 0;
  bool los = false;
  for (;;) {
    M5.update();
    if (!mitteGedrueckt()) los = true;
    unsigned long jetzt = millis();
    float dt = jetzt - vorher;
    vorher = jetzt;
    if (!los) {
      kreisOffen = min(1.0f, kreisOffen + dt / 240);
      kreisVoll = constrain((float)(jetzt - mitteSeit - vorlauf) / (HALTEN_MS - vorlauf), 0.0f, 1.0f);
    } else {                             // der Ring läuft zurück und klappt dabei zu
      kreisVoll = max(0.0f, kreisVoll - dt / 220);
      if (kreisVoll < 0.35f) kreisOffen -= dt / 160;
    }
    if (bild) ui::maleAuf(x, y, KREIS_FELD, KREIS_FELD, bild, maleHaltekreis);
    else      ui::male(x, y, KREIS_FELD, KREIS_FELD, F_HINTERGRUND, maleHaltekreis);
    bilder++;
    if (kreisVoll >= 1 || (los && kreisOffen <= 0)) break;
    delay(1);
  }
  Serial.printf("Haltekreis: %s, %.0f Bilder/s\n", kreisVoll >= 1 ? "voll" : "losgelassen",
                bilder * 1000.0f / (millis() - beginn));
  free(eigen);
  ortSeit = millis();                // das Halten ist gewollt und zählt nicht als Stau
  halteHinweis = false;
  letzteTaste = millis();
  mitteSeit = 0;
  if (kreisVoll >= 1) return true;
  zeichneFuss();
  letztesBild = 0;
  return false;
}

void maleAusKreis() {
  uint16_t farbe = ui::mische(F_ALARM, F_TON, ausGruen);
  ui::ring(KREIS_X, KREIS_Y, KREIS_R, 7, 0, 1, ui::mische(F_HINTERGRUND, farbe, 0.25f));
  ui::ring(KREIS_X, KREIS_Y, KREIS_R, 7, ausDrehung, ausBogen, farbe);
  ui::symbol(ausPhase == FERTIG ? ui::ICON_HAKEN : ui::ICON_POWER, KREIS_X, KREIS_Y, farbe);
}

void maleAusTexte() {
  int trenner = ausTexte.indexOf('|');
  ui::text(ui::SCHRIFT_TITEL, ausTexte.substring(0, trenner), 160, 174, F_TEXT, ui::MITTE);
  ui::text(ui::SCHRIFT_KLEIN, ausTexte.substring(trenner + 1), 160, 194, F_NEBEN, ui::MITTE);
}

void setzePhase(AusPhase p) {
  ausPhase = p;
  zeichneFuss();
}

void oeffneAus(AusPhase p) {
  ansicht = AUS;
  ton::hoere("");
  trenneFrigate(false);
  mitteSeit = 0;
  toastText = kopfFehler = seite.titel = ausTexte = "";
  ausBogen = p == GEHT_AUS ? 1 : 0;      // geht nahtlos aus dem vollen roten Kreis hervor
  ausGruen = ausDrehung = 0;
  zeichneKameraKopf();
  if (p == GEHT_AUS) {                   // schwarze Blende von der Mitte nach außen
    M5.Display.setClipRect(0, BILD_Y * FEIN, 320 * FEIN, BILD_H * FEIN);
    for (int r = 50; r < 192; r += 6) {
      M5.Display.fillArc(KREIS_X * FEIN, KREIS_Y * FEIN, (r - 1) * FEIN, (r + 6) * FEIN, 0, 360, F_HINTERGRUND);
      delay(6);
    }
    M5.Display.clearClipRect();
    kameraWunsch = 0;
  } else {
    ui::flaeche(0, BILD_Y, 320, BILD_H, F_HINTERGRUND);
  }
  setzePhase(p);
  Serial.println("Ansicht: Kameras aus");
}

void merkeZustand(const std::vector<frigate::Kamera>& liste) {
  for (auto& neu : liste)
    for (auto& k : kameras) if (k.name == neu.name) k.an = neu.an;
}

void kamerasErgebnis(const Auftrag& a) {
  Serial.printf("Kameras schalten %d: ok=%d %s\n", a.wert, a.ok, a.fehler.c_str());
  if (a.ok) merkeZustand(a.liste);
  if (ansicht != AUS || (a.wert == NUR_LESEN && ausPhase != RUHE)) return;
  bool alle = true;
  for (auto& k : kameras) if (a.wert >= 0 && k.an != (bool)a.wert) alle = false;
  if (a.ok && alleAus()) {
    setzePhase(RUHE);
    if (a.wert == 1) toast("Einschalten hat nicht geklappt", true);
  } else if (a.ok || a.wert == 0) {      // mindestens eine läuft: zurück zum Bild
    setzePhase(FERTIG);
    if (a.wert >= 0 && (!a.ok || !alle)) {
      schliesseEinstellungen();
      starteTon();
      toast(a.fehler.length() ? a.fehler : String("Nicht alle Kameras geschaltet"), true);
    }
  } else if (a.wert == 1) {
    setzePhase(RUHE);
    toast(a.fehler.length() ? a.fehler : String("Einschalten hat nicht geklappt"), true);
  }
}

void ausSchritt() {
  static unsigned long vorher = 0, gelesen = 0, fertigSeit = 0;
  unsigned long jetzt = millis();
  if (jetzt - vorher < 14) return;
  float dt = min(60UL, jetzt - vorher);
  vorher = jetzt;

  if (tasteB && ausPhase == RUHE) {
    toastText = "";
    setzePhase(GEHT_AN);
    kameraWunsch = 1;
  }
  tasteA = tasteB = tasteC = false;
  // Ab und zu nachsehen, ob jemand die Kameras woanders wieder eingeschaltet hat
  if (ausPhase == RUHE && kameraWunsch == KEINER && jetzt - gelesen > 15000) {
    gelesen = jetzt;
    kameraWunsch = NUR_LESEN;
  }

  bool dreht = ausPhase == GEHT_AUS || ausPhase == GEHT_AN;
  float ziel = dreht ? 0.28f : ausPhase == FERTIG ? 1 : 0;
  float altBogen = ausBogen, altGruen = ausGruen;
  ausBogen += constrain(ziel - ausBogen, -dt / 450, dt / 450);
  ausGruen += constrain((ausPhase == GEHT_AN || ausPhase == FERTIG ? 1.0f : 0.0f) - ausGruen, -dt / 300, dt / 300);
  if (dreht || ausPhase == FERTIG) ausDrehung = fmodf(ausDrehung + dt / 1000, 1);

  String texte = ausPhase == GEHT_AUS ? "Wird ausgeschaltet|" : ausPhase == GEHT_AN ? "Wird eingeschaltet|"
               : ausPhase == FERTIG ? "Kameras sind an|" : "Kameras sind aus|Keine Aufnahme, keine Erkennung";
  if (dreht && WiFi.status() != WL_CONNECTED) texte += "Warte auf WLAN";
  bool neu = texte != ausTexte;
  if (neu) {
    ausTexte = texte;
    ui::male(0, 162, 320, 42, F_HINTERGRUND, maleAusTexte);
  }
  if (neu || dreht || ausBogen != altBogen || ausGruen != altGruen)
    ui::male(KREIS_X - KREIS_FELD / 2, KREIS_Y - KREIS_FELD / 2, KREIS_FELD, KREIS_FELD, F_HINTERGRUND, maleAusKreis);

  if (ausPhase != FERTIG || ausBogen < 1) { fertigSeit = 0; return; }
  if (!fertigSeit) fertigSeit = jetzt;
  if (jetzt - fertigSeit < 450) return;
  fertigSeit = 0;
  startLive = false;
  startSeit = millis();                  // Frigate braucht ein paar Sekunden bis zum ersten Bild
  startSumme = 0;
  schliesseEinstellungen();
  starteTon();
}

// Wurden Kameras woanders geschaltet (Frigate-Oberfläche, anderer M5Stack)?
void starteNetz(NetzArt art) {
  if (!netzFrei() || (beschaeftigt && auftrag.befehl == B_KAMERAS)) return;
  netz.art = art;
  netz.liste.clear();
  if (art == N_BILD) {
    netz.kamera = kamera().name;
    netz.nr = bildNr;
    // Der Browser zeigt mehr als das Display: dort so scharf, wie Frigate das Bild hat
    if (FEIN > 1) netz.hoehe = constrain(kamera().hoehe ? kamera().hoehe : 720, BILD_H, 720);
  }
  if (art == N_VERBINDEN) { netz.anmelden = !angemeldet; netz.listeHolen = !kamerasGeladen; }
  netzOffen = true;
  netzSeit = max(1UL, millis());
  netzLaeuft = true;
  xTaskNotifyGive(netzTaskHandle);
}

void gleicheAb() {
  static unsigned long zuletzt = 0;
  if ((zuletzt && millis() - zuletzt < 10000) || !netzFrei()) return;
  zuletzt = millis();
  starteNetz(N_ABGLEICH);
}

void abgleichErgebnis() {
  if (netz.code == 401) angemeldet = false;
  if (netz.code != 200) return;
  merkeZustand(netz.liste);
  if (ansicht == KAMERA && alleAus()) oeffneAus(RUHE);
}

// Verbindet, meldet an und lädt die Kameraliste. false = noch nicht bereit
bool bereiteVor() {
  if (!zugang.wlanName.length())        { zeigeSeite(ui::ICON_WLAN, "Kein WLAN eingetragen", "include/wifi_daten.h ausfüllen"); return false; }
  if (!frigate::eingerichtet())  { zeigeSeite(ui::ICON_KAMERA, "Frigate-Zugang fehlt", "include/frigate_daten.h ausfüllen"); return false; }
  // Kurz weg: das letzte Bild stehen lassen, das rote WLAN-Zeichen genügt
  if (wlanWegSeit && startLive && millis() - wlanWegSeit < 10000) return false;
  if (WiFi.status() != WL_CONNECTED) { zeigeSeite(ui::ICON_WLAN, "WLAN wird verbunden", zugang.wlanName, true); return false; }
  if ((long)(millis() - naechsterVersuch) < 0) return false;
  if (angemeldet && kamerasGeladen) return true;
  if (!kamerasGeladen) zeigeSeite(ui::ICON_KAMERA, "Kameras werden geladen", "Einen Moment …", true);
  starteNetz(N_VERBINDEN);
  return false;
}

void verbindenErgebnis() {
  if (netz.beimAnmelden) {
    zeigeSeite(ui::ICON_FEHLER, "Keine Verbindung zu Frigate", netz.fehler);
    naechsterVersuch = millis() + (netz.code == 401 || netz.code == 429 ? 60000 : 10000);
    return;
  }
  angemeldet = true;
  if (kamerasGeladen) return;
  if (netz.code == 401) { angemeldet = false; return; }
  if (netz.code != 200 || netz.liste.empty()) {
    zeigeSeite(ui::ICON_FEHLER, "Keine Kameras gefunden", netz.fehler);
    naechsterVersuch = millis() + 10000;
    return;
  }
  kameras = netz.liste;
  zustaende.assign(kameras.size(), KameraZustand());
  kameraIndex = 0;
  kamerasGeladen = true;
  if (alleAus()) { oeffneAus(RUHE); return; }
  zeichneKameraKopf();
  zeichneFuss();
}

// Nimmt notfalls einen kleineren Puffer, wenn der Speicher knapp ist
bool holeJpgPuffer() {
  for (jpgGroesse = JPG_MAX; jpgGroesse >= JPG_MIN; jpgGroesse -= 4 * 1024) {
    jpgPuffer = (uint8_t*)malloc(jpgGroesse);
    if (jpgPuffer) return true;
  }
  return false;
}

bool startetNoch() { return !startLive && startSeit && millis() - startSeit < 20000; }

unsigned long erstesBildMs = 0;      // vom Einschalten bis zum ersten Kamerabild
float bilderJeSekunde = 0;

// Zeigt das im Hintergrund geladene Bild
void bildErgebnis() {
  static uint32_t alteSumme = 0;
  static int abfragen = 0, bilder = 0;
  static unsigned long seit = 0, letzteAenderung = 0;
  bool erstes = !letztesBild;
  const size_t laenge = netz.laenge;
  const int code = netz.code;
  const String& fehler = netz.fehler;
  letztesBild = millis();

  static int inFolge = 0;
  if (code < 0 && code > -100) {     // keine Antwort: sofort noch einmal, erst danach als Störung zeigen
    bildFehler++;
    letzterBildFehler = code;
    Serial.printf("Bild-Fehler %d: %s\n", code, fehler.c_str());
    if (++inFolge >= 2) serverWeg = true;
    naechsterVersuch = millis() + (inFolge < 3 ? 50 : 1000);
    return;
  }
  inFolge = 0;
  serverWeg = false;

  if (laenge > 0) {
    abfragen++;
    uint32_t summe = esp_rom_crc32_le(0, jpgPuffer, laenge);
    // Nach dem Einschalten schickt Frigate erst ein Standbild. Erst wenn sich etwas ändert, ist es live
    if (startetNoch() && (!startSumme || summe == startSumme)) { startSumme = summe; return; }
    startLive = true;
    if (!erstesBildMs) erstesBildMs = millis();
    bool seiteWeg = seite.titel.length();
    if (seiteWeg) { seite.titel = ""; ui::flaeche(0, BILD_Y, 320, BILD_H, F_HINTERGRUND); }
    if (kopfFehler.length()) { kopfFehler = ""; zeichneKameraKopf(); }
    if (erstes || seiteWeg || summe != alteSumme) {   // gleiche Bilder nicht doppelt zeichnen
      alteSumme = summe;
      letzteAenderung = millis();
      bilder++;
      int bw, bh;
      jpegMasse(jpgPuffer, laenge, bw, bh);
      float skala = 1.0f;            // zu große Bilder verkleinern
      if (bw > 0 && bh > 0) skala = min(FEIN > 1 ? 9.0f : 1.0f, min(320.0f * FEIN / bw, (float)BILD_H * FEIN / bh));
      M5.Display.drawJpg(jpgPuffer, laenge, 0, BILD_Y * FEIN, 320 * FEIN, BILD_H * FEIN, 0, 0, skala, skala, middle_center);
    }
    if (millis() - letzteAenderung > 6000) gleicheAb();   // steht das Bild, weil die Kamera aus ist?
    if (ansicht != KAMERA) return;
    if (millis() - seit >= 5000) {
      float s = (millis() - seit) / 1000.0f;
      Serial.printf("%s: %.1f Bilder/s neu, %.1f Abfragen/s, %u Bytes\n",
                    kamera().name.c_str(), bilder / s, abfragen / s, (unsigned)laenge);
      bilderJeSekunde = bilder / s;
      abfragen = bilder = 0;
      seit = millis();
    }
  } else if (code == 401) {
    angemeldet = false;              // Sitzung abgelaufen, wird beim nächsten Durchlauf erneuert
  } else {
    Serial.printf("Bild-Fehler %d: %s\n", code, fehler.c_str());
    kopfFehler = fehler;
    zeichneKameraKopf();
    naechsterVersuch = millis() + 2000;
  }
}

void kameraSchritt() {
  if (kamerasGeladen) {
    if (mitteSeit) {                 // Mitte ist gedrückt: kurz warten, ob sie gehalten wird
      if (millis() - mitteSeit >= 300 && haltekreis()) oeffneAus(GEHT_AUS);
      return;
    }
    if (tasteB) {
      tasteA = tasteB = tasteC = false;
      oeffneEinstellungen();
      return;
    }
    if (tasteA || tasteC) {
      int n = kameras.size();
      kameraIndex = (kameraIndex + (tasteC ? 1 : -1) + n) % n;
      kopfFehler = "";
      ui::flaeche(0, BILD_Y, 320, BILD_H, F_HINTERGRUND);
      zeichneKameraKopf();
      letztesBild = 0;
      bildNr++;                      // ein noch ladendes Bild der alten Kamera verwerfen
      startSumme = 0;
      startLive = false;
      seite.titel = "";
      starteTon();                   // Ton folgt der gezeigten Kamera
    }
  }
  tasteA = tasteB = tasteC = false;
  if (!bereiteVor()) return;

  if (!jpgPuffer) {                  // wurde für die Einstellungen freigegeben
    if (tonAn && !steuerungFertig()) return;   // erst muss die Kamera-Verbindung zu sein
    if (!holeJpgPuffer()) return;
  }
  if (!kamera().an) {
    zeigeSeite(ui::ICON_KAMERA, "Kamera ist aus", "In Frigate abgeschaltet");
    gleicheAb();
    return;
  }
  // Ladeseite nur bis zum ersten echten Bild, danach nie wieder (sonst flackert es)
  if (startetNoch()) {
    zeigeSeite(ui::ICON_KAMERA, "Kamera startet", "Einen Moment …", true);
    if (startSumme && millis() - letztesBild < 400) return;      // Anzeige dreht sich flüssig weiter
  }
  if (letztesBild && millis() - letztesBild < (sparsam ? BILD_ABSTAND_AKKU_MS : BILD_ABSTAND_MS)) return;

  starteNetz(N_BILD);
}

// Holt fertige Ergebnisse aus dem Hintergrund ab
void netzSchritt() {
  raeumeAufWennFrei();
  if (!netzOffen || netzLaeuft) return;
  netzOffen = false;
  if (netz.art == N_VERBINDEN) verbindenErgebnis();
  else if (netz.art == N_ABGLEICH) abgleichErgebnis();
  else if (netz.nr == bildNr && ansicht == KAMERA && strom != STANDBY && !mitteSeit) bildErgebnis();
}

// Merkt sich den Router, damit das WLAN beim nächsten Einschalten ohne Suche sofort steht.
// Bei schwachem Empfang nicht: Vielleicht gibt es inzwischen einen näheren Zugangspunkt
bool schnellverbindung = false;      // läuft gerade ein Versuch mit dem gemerkten Router?

void verbindeWlan() {
  uint8_t platz[7] = {};             // Kanal, dann die Kennung des Routers
  Preferences p;
  p.begin("geraet", false);
  schnellverbindung = p.getBytesLength("router") == 7 && p.getBytes("router", platz, 7) == 7 && platz[0];
  p.end();
  if (schnellverbindung) WiFi.begin(zugang.wlanName.c_str(), zugang.wlanPasswort.c_str(), platz[0], platz + 1);
  else WiFi.begin(zugang.wlanName.c_str(), zugang.wlanPasswort.c_str());
}

void merkeRouter() {
  uint8_t alt[7] = {}, neu[7] = {};
  if (WiFi.RSSI() > -70) {
    neu[0] = WiFi.channel();
    if (uint8_t* kennung = WiFi.BSSID()) memcpy(neu + 1, kennung, 6);
    else neu[0] = 0;
  }
  Preferences p;
  p.begin("geraet", false);
  if (p.getBytesLength("router") == 7) p.getBytes("router", alt, 7);
  if (memcmp(alt, neu, 7)) p.putBytes("router", neu, 7);
  p.end();
}

// Der ESP32 verbindet sich meist selbst wieder. Klappt das nicht, von vorn anfangen
void wlanSchritt() {
  unsigned long& wegSeit = wlanWegSeit;
  static bool gemerkt = false;
  if (!zugang.wlanName.length()) return;
  if (WiFi.status() == WL_CONNECTED) {
    wegSeit = 0;
    if (!gemerkt) { gemerkt = true; merkeRouter(); }
    return;
  }
  if (!wegSeit) wegSeit = max(1UL, millis());
  if (millis() - wegSeit < (schnellverbindung ? 4000 : 20000)) return;
  schnellverbindung = gemerkt = false;
  wegSeit = max(1UL, millis());
  Serial.println("WLAN: neuer Versuch");
  WiFi.disconnect();
  WiFi.begin(zugang.wlanName.c_str(), zugang.wlanPasswort.c_str());
}

// ---------- Update über WLAN ----------

int updateProzent = 0;

void maleUpdate() {
  ui::kreis(160, 80, 30, F_KARTE);
  ui::symbol(ui::ICON_UPDATE, 160, 80, F_AKZENT);
  ui::text(ui::SCHRIFT_TITEL, "Update wird installiert", 160, 134, F_TEXT, ui::MITTE);
  ui::text(ui::SCHRIFT_KLEIN, "Bitte nicht ausschalten", 160, 158, F_NEBEN, ui::MITTE);
  ui::rund(60, 184, 200, 6, 3, F_FLAECHE);
  if (updateProzent > 2) ui::rund(60, 184, 2.0f * updateProzent, 6, 3, F_AKZENT);
}

// Ergebnis einer Suche von Hand melden. Gibt es ein Update, startet es von selbst
void sucheSchritt() {
  if (!suchtUpdate) return;
  letzteTaste = millis();            // so lange anbleiben
  auto s = fernupdate::suchstand();
  if (s == fernupdate::SUCHT) return;
  suchtUpdate = false;
  if (s == fernupdate::AKTUELL) toast(fernupdate::versionKurz() + " ist aktuell", false);
  else if (s == fernupdate::WIRD_GEBAUT) toast("Update kommt in ein paar Minuten", false);
  else toast(s == fernupdate::KEINE_ANTWORT ? "Raspi antwortet nicht" : "Suche hat nicht geklappt", true);
}

void updateAnzeige(int prozent) {
  if (prozent < 0) {                 // fehlgeschlagen: normal weiterlaufen
    if (kamerasGeladen && alleAus()) { M5.Display.fillScreen(F_HINTERGRUND); oeffneAus(RUHE); return; }
    schliesseEinstellungen();
    starteTon();
    return;
  }
  suchtUpdate = false;
  setzeSparen(false);                    // sonst lädt es langsam
  updateProzent = prozent;
  lebtSeit = millis();
  letzteTaste = millis();
  if (strom != WACH) wecke();        // das Update soll man sehen
  if (prozent > 0) { ui::male(56, 180, 208, 14, F_HINTERGRUND, maleUpdate); return; }
  ton::hoere("");                    // Speicher und Leitung für das Update frei machen
  trenneFrigate(true);
  for (unsigned long t = millis(); netzAufraeumen && millis() - t < 5000; delay(5)) raeumeAufWennFrei();
  toastText = "";
  seite.titel = "";
  ui::male(0, 0, 320, 240, F_HINTERGRUND, maleUpdate);
}

#ifdef TESTFOTO
// Nur in der Testversion (env "test"): "S" schickt den echten Displayinhalt über USB
void testfoto() {
  static uint16_t zeilen[320 * 8];
  Serial.flush(); delay(300); Serial.updateBaudRate(921600); delay(300);
  for (uint16_t y = 0; y < 240; y += 8) {
    uint16_t kopf[4] = { 0, 320, y, (uint16_t)(y + 8) };
    M5.Display.readRect(0, y, 320, 8, zeilen);
    Serial.write((uint8_t*)"STRF", 4);
    Serial.write((uint8_t*)kopf, 8);
    Serial.write((uint8_t*)zeilen, sizeof(zeilen));
  }
  Serial.flush(); delay(100); Serial.updateBaudRate(115200); delay(100);
}
#endif

// ---------- Programm ----------

String haenger = "keiner";            // letzter Neustart durch den Wächter, bleibt gespeichert

void ladeHaenger() {
  Preferences p;
  p.begin("geraet", false);
  if (haengerMarke == HAENGER_MARKE) {
    int anzahl = p.getInt("hanzahl", 0) + 1;
    p.putInt("hanzahl", anzahl);
    p.putString("haenger", String(anzahl) + "x, zuletzt Ort " + String(haengerOrt));
  }
  haengerMarke = 0;
  haenger = p.isKey("haenger") ? p.getString("haenger") : String("keiner");
  p.end();
  Serial.printf("Haenger: %s\n", haenger.c_str());
}

// Zusätzliche Angaben für http://<Adresse>/version, zur Fehlersuche ohne Kabel
String diagnose() {
  char t[460];
  snprintf(t, sizeof(t), ",\"akku\":%d,\"akkuchip\":\"%02x %02x %02x\",\"wlan\":%d,\"speicher\":\"%u/%u\","
           "\"stau\":\"%lu ms, Ort %d\",\"haenger\":\"%s\",\"akkuzeiten\":\"%s\",\"sparsam\":%d,\"last\":%.2f,\"bildfehler\":\"%d, zuletzt %d\","
           "\"bilder\":%.1f,\"erstesbild\":%lu", akku,
           M5.In_I2C.readRegister8(0x75, 0x70, 400000), M5.In_I2C.readRegister8(0x75, 0x71, 400000),
           M5.In_I2C.readRegister8(0x75, 0x78, 400000), WiFi.RSSI(), (unsigned)ESP.getFreeHeap(),
           (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT), stauMs, stauOrt, haenger.c_str(),
           akkustand::laufzeiten().c_str(), sparsam, last(), bildFehler, letzterBildFehler, bilderJeSekunde, erstesBildMs);
  return t;
}

void setup() {
  Serial.begin(115200);
  auto cfg = M5.config();
  cfg.serial_baudrate = 115200;
  M5.begin(cfg);
  // "Ausgang immer an" muss aus sein, sonst schaltet ein Doppelklick auf den roten Knopf das Gerät nicht aus.
  // Der Chip merkt sich die Einstellung über Neustarts hinweg, darum hier ausdrücklich
  M5.Power.Ip5306.setPowerBoostKeepOn(false);
  M5.Power.Ip5306.setChargeCurrent(LADESTROM_MA, nullptr);
  M5.Display.setBrightness(0);
  const esp_timer_create_args_t uhr = { .callback = blendeSchritt, .name = "helligkeit" };
  esp_timer_handle_t timer;
  esp_timer_create(&uhr, &timer);
  esp_timer_start_periodic(timer, 10000);
  blende(HELLIGKEIT, 300);
  M5.Display.fillScreen(F_HINTERGRUND);

  ladeZugang();
  ladeGeraet();
  ladeHaenger();
  akkustand::lade();
  ui::begin();
  holeJpgPuffer();
  xTaskCreatePinnedToCore(steuerTask, "steuer", 10240, nullptr, 1, &steuerTaskHandle, 0);
  xTaskCreatePinnedToCore(netzTask, "netz", 10240, nullptr, 1, &netzTaskHandle, 0);
  if (zugang.wlanName.length()) {
    WiFi.setHostname(zugang.geraetName.c_str());
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);            // flüssigere Bilder und Ton
    verbindeWlan();
  }
  fernupdate::begin(updateAnzeige, diagnose);
  Serial.println("Gestartet");
}

void loop() {
  betrete(O_TASTEN);
  pruefeTasten();
  while (Serial.available()) {
    char ch = Serial.read();
#ifdef TESTFOTO
    testBis = millis() + 15000;
    if (ch == 'S') testfoto();
    if (ch == 'N' && !beschaeftigt) starteBefehl(B_NACHT, kameras[0].ip, reolink::NACHT_AUTO);
    if (ch == 'H') { testHalten = true; mitteSeit = millis(); }
    if (ch == 'h') testHalten = false;
    if (ch == 'W') testStau = true;
    if (ch == 'G') for (;;) delay(100);   // Hänger, um den Wächter zu testen
    if (ch == 'V') Serial.println(diagnose());
    if (ch == 'R') for (int r : {0, 1, 2, 0x20, 0x21, 0x22, 0x23, 0x24, 0x70, 0x71, 0x78})
      Serial.printf("Akku-Chip %02x = %02x\n", r, M5.In_I2C.readRegister8(0x75, r, 400000));
    if (ch == 'T') letzteTaste -= 57000;                 // Zeit vorspulen
    if (ch == 'E') { oeffneAus(RUHE); setzePhase(GEHT_AN); kameraWunsch = ECHT_AN; }   // echter Befehl "an"
    if (ch >= '0' && ch <= '4') testAkku = (ch - '0') * 25;
    if (ch == 'L') testAkku += 1000;
    if (ch == 'X') abort();          // Absturz, um den Rückfall nach einem Update zu testen
#endif
    if (ch == 'A' && tasteZaehlt()) tasteA = true;
    if (ch == 'B' && tasteZaehlt()) tasteB = true;
    if (ch == 'C' && tasteZaehlt()) tasteC = true;
  }
  betrete(O_SERVER);
  fernupdate::schritt();
  sucheSchritt();
  wlanSchritt();
  betrete(O_AKKU);
  pruefeAkku();
  pruefeWlan();
  betrete(O_BEFEHLE);
  steuerSchritt();
  betrete(O_STROM);
  stromSchritt();
  betrete(O_ANZEIGE);
  netzSchritt();
  if (strom == STANDBY) { delay(10); return; }
  if (toastText.length() && (long)(millis() - toastBis) > 0) toastWeg();
  if (ansicht == KAMERA) kameraSchritt();
  else if (ansicht == AUS) ausSchritt();
  else                   einstellungenSchritt();
  delay(ansicht == EINSTELLUNGEN ? 8 : 1);
}
