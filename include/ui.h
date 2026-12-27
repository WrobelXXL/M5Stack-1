#pragma once
#include <M5Unified.h>

// So viele echte Pixel hat ein Pixel in Breite und Höhe. Am Gerät 1, die Web-Version zeichnet dreifach fein.
// Alle Maße im Programm bleiben 320 x 240, nur wer direkt auf M5.Display malt, muss damit malnehmen
#ifndef FEIN
#define FEIN 1
#endif

// Kleine Zeichenschicht: alles wird erst im Speicher gemalt und dann
// streifenweise aufs Display geschoben. Dadurch flackert nichts, und
// Kanten, Icons und Schrift sind geglättet.
namespace ui {
  struct Symbol  { uint8_t b, h; const uint8_t* deckkraft; };
  struct Glyphe  { uint16_t zeichen; uint8_t b, h; int8_t dx, dy; uint8_t vorschub; uint32_t start; };
  struct Schrift { uint16_t anzahl; uint8_t versalhoehe; const Glyphe* glyphen; const uint8_t* deckkraft; };

  extern const Symbol ICON_LICHT_AN, ICON_LICHT_AUS, ICON_NACHT, ICON_TON_AN, ICON_TON_AUS,
                      ICON_ALARM, ICON_ZURUECK, ICON_LINKS, ICON_RECHTS, ICON_ZAHNRAD, ICON_OK,
                      ICON_HAKEN_KLEIN, ICON_FEHLER_KLEIN, ICON_TON_KLEIN, ICON_BLITZ, ICON_POWER, ICON_POWER_KLEIN, ICON_HAKEN, ICON_UHR, ICON_INFO,
                      ICON_WLAN, ICON_UPDATE, ICON_KAMERA, ICON_FEHLER;
  extern const Schrift SCHRIFT_TITEL, SCHRIFT_FETT, SCHRIFT_NORMAL, SCHRIFT_KLEIN;

  constexpr uint16_t rgb(uint32_t f) {   // 0xRRGGBB -> Displayfarbe
    return ((f >> 8) & 0xF800) | ((f >> 5) & 0x07E0) | ((f >> 3) & 0x001F);
  }
  uint16_t mische(uint16_t a, uint16_t b, float t);   // t = 0: a, t = 1: b

  enum Ausrichtung { LINKS, MITTE, RECHTS };

  bool begin();
  // Malt den Bereich neu. maler() zeichnet mit den Funktionen unten in Display-Koordinaten.
  void male(int x, int y, int b, int h, uint16_t hintergrund, void (*maler)());
  // Wie male(), aber auf ein vorher ausgelesenes Stück Display (b*h Pixel, je FEIN*FEIN) statt auf eine Farbe
  void maleAuf(int x, int y, int b, int h, const uint16_t* bild, void (*maler)());

  void flaeche(int x, int y, int b, int h, uint16_t farbe);   // sofort aufs Display

  void rund(float x, float y, float b, float h, float radius, uint16_t farbe);
  void kreis(float mx, float my, float radius, uint16_t farbe);
  // Ringstück mit runden Enden. start/laenge in Umdrehungen, 0 = oben, im Uhrzeigersinn
  void ring(float mx, float my, float radius, float breite, float start, float laenge, uint16_t farbe, float deckkraft = 1);
  void symbol(const Symbol& s, int mx, int my, uint16_t farbe, float deckkraft = 1);
  int  textBreite(const Schrift& s, const String& t);
  // my = senkrechte Mitte der Großbuchstaben
  void text(const Schrift& s, const String& t, int x, int my, uint16_t farbe, Ausrichtung a = LINKS);
  void ladekreis(int mx, int my, int radius, uint16_t farbe);   // dreht sich mit der Zeit
}
