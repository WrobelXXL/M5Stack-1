// Updates der Web-Version: Laden und Prüfen erledigt die API, hier wird es nur angezeigt.
// Ersetzt src/fernupdate.cpp
#include "../include/fernupdate.h"
#include "bruecke.h"

#ifndef FIRMWARE_VERSION
#define FIRMWARE_VERSION "lokal"
#endif

namespace fernupdate {

static void (*anzeige)(int) = nullptr;
static Suche stand = NICHTS;
static unsigned long suchtSeit = 0;

void begin(void (*a)(int), String (*)()) {
  anzeige = a;
  Serial.println("Version " FIRMWARE_VERSION);
}

String versionKurz() {
  String v = FIRMWARE_VERSION;
  int strich = v.indexOf('-');
  return strich > 0 && isdigit(v[0]) ? "v" + v.substring(0, strich) : String("Test");
}

void suche() {
  stand = SUCHT;
  suchtSeit = millis();
  bruecke::sende('S', nullptr, 0);
}

Suche suchstand() {
  if (stand == SUCHT && millis() - suchtSeit > 40000) stand = KEINE_ANTWORT;
  Suche s = stand;
  if (s != SUCHT) stand = NICHTS;
  return s;
}

bool bestaetigt() { return true; }
int probe() { return -1; }

void schritt() {
  std::string z;
  while (bruecke::nachricht(z)) {
    if (z[0] == 'R' && stand == SUCHT) stand = z == "Raktuell" ? AKTUELL : z == "Rbaut" ? WIRD_GEBAUT : FEHLGESCHLAGEN;
    if (z[0] == 'U') { stand = NICHTS; anzeige(atoi(z.c_str() + 1)); }
  }
}

}  // namespace fernupdate
