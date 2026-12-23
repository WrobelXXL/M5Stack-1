#pragma once
#include <Arduino.h>

// Live-Ton einer Kamera (AAC über Frigate/go2rtc), läuft in einem eigenen Task
namespace ton {
  void hoere(const String& stream);   // Stream-Name in go2rtc, "" = aus
  bool verbindet();                   // wird gerade aufgebaut?
  String meldung();                   // "" = ok/aus, sonst kurzer Hinweis
}
