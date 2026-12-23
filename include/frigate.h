#pragma once
#include <Arduino.h>
#include <vector>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>

// Zugriff auf die Frigate-API (HTTP oder HTTPS, Login per Benutzer/Passwort)
namespace frigate {
  struct Kamera {
    String name;
    String ip;          // Adresse der Kamera selbst, "" = unbekannt
    String tonStream;   // Stream-Name in go2rtc, "" = kein Ton möglich
  };
  bool eingerichtet();                       // Benutzer + Passwort eingetragen?
  int  anmelden(String& fehler);             // HTTP-Code, 200 = ok
  int  ladeKameras(std::vector<Kamera>& kameras, String& fehler);
  // Lädt das aktuelle Bild einer Kamera als JPEG in den Puffer.
  // Gibt die Länge zurück (0 = Fehler, Details in code/fehler).
  // warten() wird während des Downloads aufgerufen (z. B. Tasten abfragen).
  size_t ladeBild(const String& kamera, int hoehe, uint8_t* puffer, size_t max,
                  int& code, String& fehler, void (*warten)());
  // Bereitet eine angemeldete Anfrage mit eigener Verbindung vor (für den Ton-Task)
  void baueAnfrage(HTTPClient& http, WiFiClient& plain, WiFiClientSecure& tls, const String& pfad);
  void trennen();                            // Verbindung schließen, Speicher frei
}
