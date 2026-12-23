#pragma once
#include <Arduino.h>

// Nimmt neue Programme über WLAN an (geschickt vom Verteiler auf dem Raspi).
//   GET  /version  -> Name, Version, Bauzeit und eine Einmal-Zahl
//   POST /update   -> neues Programm, unterschrieben mit dem Update-Passwort
// Das Passwort selbst geht dabei nie über das Netzwerk.
namespace fernupdate {
  // anzeige(prozent): 0 = es geht los (Speicher freigeben!), -1 = abgebrochen
  void begin(void (*anzeige)(int prozent));
  String versionKurz();              // "v3" = drittes Programm von GitHub, "Test" = per USB aufgespielt
  bool bestaetigt();                 // läuft das Programm stabil? Vorher nicht neu starten
  void schritt();                    // regelmäßig in loop() aufrufen
}
