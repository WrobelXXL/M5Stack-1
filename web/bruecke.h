#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

// Verbindung zur API (Repo M5Stack-API), die dieses Programm startet.
//
// Hinaus (stdout): Art (1 Byte), Länge (4 Byte, little endian), Inhalt
//   'B' Bildausschnitt: x, y, b, h (je 2 Byte), dann zlib(RGB565 little endian)
//   'H' Helligkeit in Prozent (1 Byte)
//   'T' Ton: Abtastrate (4 Byte), dann Mono-Samples (je 2 Byte)
//   'X' Ton sofort beenden
//   'S' bitte jetzt nach einem Update suchen
// Herein (stdin), eine Zeile je Nachricht:
//   "A1" / "A0" Taste A gedrückt / losgelassen, genauso B und C
//   "U<Prozent>" Update wird geladen, "U-1" = abgebrochen
//   "R<Ergebnis>" Antwort auf 'S': "aktuell", "baut" (neue Version wird gerade gebaut) oder "fehler"
namespace bruecke {
  void sende(char art, const void* kopf, size_t kopfLaenge, const void* daten = nullptr, size_t laenge = 0);
  bool nachricht(std::string& zeile);  // nächste Nachricht außer Tasten
}
