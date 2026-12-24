#pragma once
#include <Arduino.h>

// Der Akku-Chip meldet nur vier Stufen (25, 50, 75, 100 %) und richtet sich dabei nach der Spannung.
// Die Stufen halten darum sehr verschieden lange: Unter Last ist "100" schon nach ein, zwei Minuten vorbei.
// Angezeigt wird deshalb, wie viel LAUFZEIT noch übrig ist. Wie lange jede Stufe hält, wird bei jedem
// Entladen gelernt, auch über viele kurze Einschaltungen hinweg.
namespace akkustand {
  void lade();                                   // beim Start: gespeicherten Stand holen
  // stufe = Meldung des Chips, vergangen = ms seit dem letzten Aufruf. Ergebnis: Prozent
  int  schritt(int stufe, bool laedt, bool voll, uint32_t vergangen);
  void sichere();                                // vor dem Ausschalten
  String laufzeiten();                           // für /version: Sekunden je Stufe, zur Fehlersuche
}
