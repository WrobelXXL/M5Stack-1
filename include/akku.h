#pragma once
#include <Arduino.h>

// Der Akku-Chip meldet nur vier Stufen (25, 50, 75, 100 %) und richtet sich dabei nach der Spannung.
// Einen Sensor für Strom oder Spannung hat das Gerät nicht. Darum wird der Verbrauch mitgerechnet: Laufzeit
// mal Last, z. B. zählt eine Minute mit hellem Display mehr als eine mit dunklem. Wie viel in jeder Stufe
// steckt, wird bei jedem Entladen am Chip abgeglichen, auch über viele kurze Einschaltungen hinweg.
namespace akkustand {
  void lade();                                   // beim Start: gespeicherten Stand holen
  // stufe = Meldung des Chips, vergangen = ms seit dem letzten Aufruf, last = Verbrauch seitdem,
  // 1 = wie beim Messen der Startwerte. Ergebnis: Prozent
  int  schritt(int stufe, bool laedt, bool voll, uint32_t vergangen, float last);
  void sichere();                                // vor dem Ausschalten
  String laufzeiten();                           // für /version: Inhalt je Stufe in Sekunden bei Last 1
}
