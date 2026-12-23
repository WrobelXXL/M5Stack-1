#pragma once
#include <Arduino.h>

// Der Akku-Chip meldet nur vier Stufen (25, 50, 75, 100 %). Dazwischen wird geschätzt:
// aus der Zeit, die das Gerät auf dieser Stufe schon läuft, und wie lange eine Stufe
// bei diesem Akku erfahrungsgemäß hält. Das wird bei jeder ganz durchlaufenen Stufe gelernt.
namespace akkustand {
  void lade();                                   // beim Start: gespeicherten Stand holen
  // stufe = Meldung des Chips, vergangen = ms seit dem letzten Aufruf. Ergebnis: Prozent
  int  schritt(int stufe, bool laedt, bool voll, uint32_t vergangen);
}
