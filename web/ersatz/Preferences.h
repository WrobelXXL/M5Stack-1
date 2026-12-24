#pragma once
#include <Arduino.h>
#include <map>

// Statt im Flash liegen die Einstellungen als kleine Dateien im Ordner $DATEN.
// Die Zugangsdaten kommen nur aus Umgebungsvariablen und werden nie gespeichert.
class Preferences {
  String bereich;
  std::map<std::string, std::string> werte;
  bool finde(const char* name, std::string& wert);
  void setze(const char* name, const std::string& wert);
public:
  bool begin(const char* name, bool nurLesen);
  void end() {}
  bool isKey(const char* n) { std::string w; return finde(n, w); }
  String getString(const char* n) { std::string w; finde(n, w); return w; }
  int getInt(const char* n, int sonst) { std::string w; return finde(n, w) ? atoi(w.c_str()) : sonst; }
  uint32_t getUInt(const char* n, uint32_t sonst) { std::string w; return finde(n, w) ? strtoul(w.c_str(), nullptr, 10) : sonst; }
  uint16_t getUShort(const char* n, uint16_t sonst) { return getUInt(n, sonst); }
  bool getBool(const char* n, bool sonst) { return getInt(n, sonst); }
  float getFloat(const char* n, float sonst) { std::string w; return finde(n, w) ? atof(w.c_str()) : sonst; }
  // Nur für Akkustand und WLAN-Router, die gibt es hier nicht
  size_t getBytesLength(const char*) { return 0; }
  size_t getBytes(const char*, void*, size_t) { return 0; }
  size_t putBytes(const char*, const void*, size_t n) { return n; }
  void putString(const char* n, const String& w) { setze(n, w.c_str()); }
  void putInt(const char* n, int w) { setze(n, std::to_string(w)); }
  void putUInt(const char* n, uint32_t w) { setze(n, std::to_string(w)); }
  void putUShort(const char* n, uint16_t w) { setze(n, std::to_string(w)); }
  void putBool(const char* n, bool w) { setze(n, w ? "1" : "0"); }
  void putFloat(const char* n, float w) { setze(n, std::to_string(w)); }
};
