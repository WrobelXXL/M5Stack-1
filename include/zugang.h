#pragma once
#include <Arduino.h>

// Zugangsdaten. Sie stehen im internen Speicher des M5Stack, nicht im Programm.
// Beim Aufspielen per USB werden sie aus include/*_daten.h dorthin übernommen.
// Das Programm von GitHub kennt diese Dateien nicht und nutzt die gespeicherten Werte.
struct Zugang {
  String geraetName;                 // z. B. "M5Stack-1"
  String wlanName, wlanPasswort;
  String frigateHost, frigateBenutzer, frigatePasswort;
  uint16_t frigatePort = 8971;
  String kameraBenutzer, kameraPasswort;
  String updatePasswort;
};
extern Zugang zugang;
void ladeZugang();
