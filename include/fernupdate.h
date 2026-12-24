#pragma once
#include <Arduino.h>

// Nimmt neue Programme über WLAN an (geschickt vom Verteiler auf dem Raspi).
//   GET  /version  -> Name, Version, Bauzeit und eine Einmal-Zahl
//   POST /update   -> neues Programm, unterschrieben mit dem Update-Passwort
// Das Passwort selbst geht dabei nie über das Netzwerk.
namespace fernupdate {
  // anzeige(prozent): 0 = es geht los (Speicher freigeben!), -1 = abgebrochen
  // diagnose liefert weitere Angaben für /version, z. B. ,"wlan":-60
  void begin(void (*anzeige)(int prozent), String (*diagnose)());
  String versionKurz();              // "v3" = drittes Programm von GitHub, "Test" = per USB aufgespielt
  // Suche von Hand: /version meldet dem Verteiler auf dem Raspi, dass er sofort nachsehen soll.
  // Er spielt das Update dann auf oder antwortet über /stand
  enum Suche { NICHTS, SUCHT, AKTUELL, WIRD_GEBAUT, FEHLGESCHLAGEN, KEINE_ANTWORT };
  void  suche();
  Suche suchstand();                 // Ergebnisse werden genau einmal geliefert
  bool bestaetigt();                 // läuft das Programm stabil? Vorher nicht neu starten
  int  probe();                      // Messung der Stromsparstufen über /probe?modus=..., -1 = keine
  void schritt();                    // regelmäßig in loop() aufrufen
}
