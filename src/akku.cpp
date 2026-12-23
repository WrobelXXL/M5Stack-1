#include "akku.h"
#include <Preferences.h>

namespace akkustand {

static const uint32_t MINUTE = 60000;
static float prozent = -1;
static int stufeAlt = -1;
static bool laedtAlt = false;
static bool ganz = false;                        // wurde diese Stufe von Anfang an beobachtet?
static uint32_t dauer = 0;                       // Laufzeit auf dieser Stufe
static uint32_t jeStufe = 10 * MINUTE;           // gelernte Laufzeit je Stufe auf Akku
static const uint32_t LADEN_JE_STUFE = 25 * MINUTE;

void lade() {
  Preferences p;
  p.begin("akku", false);
  prozent = p.getFloat("prozent", -1);
  stufeAlt = p.getInt("stufe", -1);
  laedtAlt = p.getBool("laedt", false);
  ganz = p.getBool("ganz", false);
  dauer = p.getUInt("dauer", 0);
  jeStufe = p.getUInt("jestufe", jeStufe);
  p.end();
}

static void speichere() {
  Preferences p;
  p.begin("akku", false);
  p.putFloat("prozent", prozent);
  p.putInt("stufe", stufeAlt);
  p.putBool("laedt", laedtAlt);
  p.putBool("ganz", ganz);
  p.putUInt("dauer", dauer);
  p.putUInt("jestufe", jeStufe);
  p.end();
}

int schritt(int stufe, bool laedt, bool voll, uint32_t vergangen) {
  static bool erstes = true;
  const float oben = voll ? 100 : stufe == 0 ? 3 : laedt ? min(stufe, 99) : stufe;
  const float unten = voll ? 100 : max(1, stufe - 24);

  if (stufe != stufeAlt || laedt != laedtAlt) {
    bool weiter = stufeAlt >= 0 && !laedt && !laedtAlt && stufe == stufeAlt - 25;   // normal eine Stufe tiefer
    if (weiter && ganz && dauer > 2 * MINUTE) jeStufe = constrain((jeStufe + dauer) / 2, 3 * MINUTE, 90 * MINUTE);
    ganz = weiter;
    dauer = 0;
    stufeAlt = stufe;
    laedtAlt = laedt;
  }
  dauer += vergangen;

  if (prozent < 0) prozent = (oben + unten) / 2;
  if (erstes) prozent = constrain(prozent, unten, oben);   // war aus oder wurde inzwischen geladen
  erstes = false;

  const float weich = vergangen / 3000.0f;       // Abweichungen gleitend ausgleichen, 1 % je 3 s
  if (laedt || voll) {
    if (prozent < unten) prozent = min(prozent + weich, unten);
    else if (prozent < oben) prozent = min(prozent + 25.0f * vergangen / LADEN_JE_STUFE, oben);
  } else {
    if (prozent > oben) prozent = max(prozent - weich, oben);
    else if (prozent > unten) prozent = max(prozent - 25.0f * vergangen / jeStufe, unten);
  }

  static int gespeichert = -1;
  int anzeige = constrain((int)lroundf(prozent), 1, 100);
  if (anzeige != gespeichert) { gespeichert = anzeige; speichere(); }
  return anzeige;
}

}  // namespace akkustand
