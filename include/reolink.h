#pragma once
#include <Arduino.h>

// Steuert Reolink-Kameras direkt über deren HTTPS-Schnittstelle
namespace reolink {
  enum Nachtsicht { NACHT_UNBEKANNT = -1, NACHT_AUTO, NACHT_AN, NACHT_AUS };
  bool eingerichtet();
  // Alle Funktionen: true = von der Kamera bestätigt, sonst steht der Grund in fehler
  bool liesLicht(const String& ip, bool& an, String& fehler);
  bool setzeLicht(const String& ip, bool an, String& fehler);
  bool liesNachtsicht(const String& ip, Nachtsicht& modus, String& fehler);
  bool setzeNachtsicht(const String& ip, Nachtsicht modus, String& fehler);
  bool liesMikrofon(const String& ip, bool& an, String& fehler);   // Tonaufnahme der Kamera
  bool alarm(const String& ip, String& fehler);   // Sirene einmal abspielen
  void abmelden();                                // Sitzung beenden, Speicher frei
}
