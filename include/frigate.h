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
    int hoehe = 0;      // Bildhöhe in Frigate, nur in der Web-Version bekannt
    bool an = true;     // false = in Frigate abgeschaltet (keine Aufnahme, keine Erkennung)
  };
  bool eingerichtet();                       // Benutzer + Passwort eingetragen?
  int  anmelden(String& fehler);             // HTTP-Code, 200 = ok
  int  ladeKameras(std::vector<Kamera>& kameras, String& fehler);
  // Schaltet alle Kameras in Frigate ein oder aus. HTTP-Code, 200 = Befehle angenommen.
  // Ob es geklappt hat, zeigt danach ladeKameras().
  int  schalteKameras(const std::vector<Kamera>& kameras, bool an, String& fehler);
  // Lädt das aktuelle Bild einer Kamera als JPEG in den Puffer.
  // Gibt die Länge zurück (0 = Fehler, Details in code/fehler).
  // warten() wird während des Downloads aufgerufen (z. B. Tasten abfragen).
  size_t ladeBild(const String& kamera, int hoehe, uint8_t* puffer, size_t max,
                  int& code, String& fehler, void (*warten)());
  // Bereitet eine angemeldete Anfrage mit eigener Verbindung vor (für den Ton-Task)
  void baueAnfrage(HTTPClient& http, WiFiClient& plain, WiFiClientSecure& tls, const String& pfad);
  void trennen();                            // Verbindung schließen, Speicher frei
}
