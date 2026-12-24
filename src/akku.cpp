#include "akku.h"
#include <Preferences.h>

namespace akkustand {

static const uint32_t MINUTE = 60000;
static const uint32_t LADEN_GESAMT = 100 * MINUTE;
static const uint32_t PRELLEN = 10000;           // so lange muss eine tiefere Stufe gemeldet werden

static struct {
  float prozent = -1;
  int8_t stufe = -1;                             // 4..0 = 100..0 %, auf Akku die tiefste seit dem Laden
  bool laedt = false;
  bool ganz = false;                             // wurde diese Stufe von Anfang an beobachtet?
  uint32_t dauer = 0;                            // Verbrauch auf dieser Stufe, in ms bei Last 1
  // Inhalt je Stufe (0, 25, 50, 75, 100 %) in derselben Einheit, wird gelernt. Startwerte aus einer Messung
  // von voll bis leer
  uint32_t zeit[5] = { 30000, 500000, 1080000, 575000, 275000 };
} z;

void lade() {
  Preferences p;
  p.begin("akku", false);
  decltype(z) neu;
  auto hole = [&](const char* name) {
    return p.getBytesLength(name) == sizeof neu && p.getBytes(name, &neu, sizeof neu) == sizeof neu;
  };
  if (hole("stand3")) z = neu;
  else if (hole("stand2")) { memcpy(neu.zeit, z.zeit, sizeof neu.zeit); z = neu; }   // Version 7-9: noch ohne Messung
  p.end();
}

void sichere() {
  Preferences p;
  p.begin("akku", false);
  p.putBytes("stand3", &z, sizeof z);
  p.end();
}

String laufzeiten() {
  String t;
  for (int i = 4; i >= 0; i--) t += String((unsigned)(z.zeit[i] / 1000)) + (i ? "/" : "");
  return t + ", Stufe " + String((int)z.stufe) + " seit " + String((unsigned)(z.dauer / 1000));
}

int schritt(int gemeldet, bool laedt, bool voll, uint32_t vergangen, float last) {
  const uint32_t verbraucht = lroundf(vergangen * last);
  static bool erstes = true;
  static uint32_t tieferSeit = 0;
  const bool akku = !laedt && !voll;
  int stufe = constrain(gemeldet / 25, 0, 4);

  // Auf Akku erholt sich die Spannung in Pausen: Eine Stufe höher heißt dann nicht mehr Ladung.
  // Zwei Stufen höher gibt es nur, wenn inzwischen geladen wurde
  if (akku && !z.laedt && z.stufe >= 0) {
    if (stufe == z.stufe + 1) stufe = z.stufe;
    tieferSeit = stufe < z.stufe ? tieferSeit + vergangen : 0;
    if (tieferSeit) stufe = tieferSeit < PRELLEN ? z.stufe : z.stufe - 1;   // kurze Einbrüche unter Last, nur eine Stufe je Schritt
  }
  if (stufe != z.stufe || akku == z.laedt) {
    const bool weiter = akku && !z.laedt && stufe == z.stufe - 1;   // normal eine Stufe tiefer
    if (weiter && z.ganz) z.zeit[z.stufe] = constrain((z.zeit[z.stufe] + z.dauer) / 2, MINUTE / 2, 300 * MINUTE);
    // Die letzte Stufe endet mit dem leeren Akku, nicht mit einem Wechsel. Hielt sie länger als gedacht, merken
    if (!akku && !z.laedt && z.ganz && z.stufe == 1 && z.dauer > z.zeit[1]) z.zeit[1] = (z.zeit[1] + z.dauer) / 2;
    z.ganz = weiter || (akku && z.laedt && stufe == 4 && z.prozent >= 99);   // oder frisch vom vollen Laden
    z.dauer = 0;
    z.stufe = stufe;
    z.laedt = !akku;
    tieferSeit = 0;
  }
  if (akku) z.dauer += verbraucht;

  // Die Stufe grenzt die Prozente ein, je nachdem welchen Anteil an der Ladung sie hat
  float gesamt = 0, darunter = 0;
  for (int i = 0; i < 5; i++) { gesamt += z.zeit[i]; if (i < stufe) darunter += z.zeit[i]; }
  float unten = 100 * darunter / gesamt, oben = 100 * (darunter + z.zeit[stufe]) / gesamt;
  if (voll) unten = oben = 100;
  else if (laedt) { oben = min(oben, 99.0f); unten = min(unten, oben); }

  if (z.prozent < 0) z.prozent = voll || stufe == 4 ? oben : (oben + unten) / 2;
  if (erstes) z.prozent = constrain(z.prozent, unten, oben);   // war aus oder wurde inzwischen geladen
  erstes = false;

  const float weich = vergangen / 3000.0f;       // Abweichungen gleitend ausgleichen, 1 % je 3 s
  if (!akku) {
    if (z.prozent < unten) z.prozent = min(z.prozent + weich, unten);
    else if (z.prozent < oben) z.prozent = min(z.prozent + 100.0f * vergangen / LADEN_GESAMT, oben);
  } else {
    if (z.prozent > oben) z.prozent = max(z.prozent - weich, oben);
    else if (z.prozent > unten) z.prozent = max(z.prozent - 100.0f * verbraucht / gesamt, unten);
  }

  static int gespeichert = -1;
  static uint32_t gesichertBei = 0;
  if (akku && z.dauer > gesichertBei + MINUTE) gespeichert = -1;   // auch wenn die Anzeige am Anschlag steht
  int anzeige = constrain((int)lroundf(z.prozent), 1, 100);
  if (anzeige != gespeichert) { gespeichert = anzeige; gesichertBei = z.dauer; sichere(); }
  return anzeige;
}

}  // namespace akkustand
