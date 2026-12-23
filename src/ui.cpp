#include "ui.h"

namespace ui {

static const int STREIFEN_H = 10;   // 6 KB; mehr fehlt der Verbindung zur Kamera
static M5Canvas streifen(&M5.Display);
static uint16_t* puffer = nullptr;        // Farben liegen byteweise vertauscht im Speicher
static int obenY = 0;                     // Display-Zeile der ersten Streifenzeile
static int x0 = 0, x1 = 0, y0 = 0, y1 = 0;   // sichtbarer Ausschnitt (x1/y1 ausschließlich)

uint16_t mische(uint16_t a, uint16_t b, float t) {
  int w = constrain((int)(t * 256), 0, 256);
  int r = ((a >> 11) * (256 - w) + (b >> 11) * w) >> 8;
  int g = (((a >> 5) & 63) * (256 - w) + ((b >> 5) & 63) * w) >> 8;
  int bl = ((a & 31) * (256 - w) + (b & 31) * w) >> 8;
  return (r << 11) | (g << 5) | bl;
}

static inline void pixel(int x, int y, uint16_t farbe, int deckkraft) {
  if (deckkraft <= 0 || x < x0 || x >= x1 || y < y0 || y >= y1) return;
  uint16_t& p = puffer[(y - obenY) * M5.Display.width() + x];
  if (deckkraft >= 255) { p = __builtin_bswap16(farbe); return; }
  // 32 Stufen: so laufen die Nachkommastellen von Rot nicht in Blau hinein
  uint32_t alt = __builtin_bswap16(p), w = (deckkraft + 4) >> 3;
  uint32_t rb = (((alt & 0xF81F) * (32 - w) + (farbe & 0xF81F) * w) >> 5) & 0xF81F;
  uint32_t g = (((alt & 0x07E0) * (32 - w) + (farbe & 0x07E0) * w) >> 5) & 0x07E0;
  p = __builtin_bswap16(rb | g);
}

bool begin() {
  streifen.setColorDepth(16);
  puffer = (uint16_t*)streifen.createSprite(M5.Display.width(), STREIFEN_H);
  return puffer;
}

void male(int x, int y, int b, int h, uint16_t hintergrund, void (*maler)()) {
  if (!puffer) return;
  x0 = max(x, 0); x1 = min(x + b, (int)M5.Display.width());
  int ende = min(y + h, (int)M5.Display.height());
  M5.Display.startWrite();
  M5.Display.setClipRect(x0, y, x1 - x0, ende - y);
  for (obenY = max(y, 0); obenY < ende; obenY += STREIFEN_H) {
    y0 = obenY; y1 = min(obenY + STREIFEN_H, ende);
    streifen.fillScreen(hintergrund);
    maler();
    streifen.pushSprite(0, obenY);
    M5.Display.waitDMA();   // Übertragung läuft im Hintergrund: erst danach neu malen
  }
  M5.Display.clearClipRect();
  M5.Display.endWrite();
}

void rund(float x, float y, float b, float h, float r, uint16_t farbe) {
  r = min(r, min(b, h) / 2);
  int ya = max((int)floorf(y), y0), yb = min((int)ceilf(y + h), y1);
  int xa = max((int)floorf(x), x0), xb = min((int)ceilf(x + b), x1);
  for (int py = ya; py < yb; py++) {
    // Abstand zum inneren Rechteck ergibt die Deckkraft an den Kanten
    float dy = max(max(y + r - (py + 0.5f), (py + 0.5f) - (y + h - r)), 0.0f);
    for (int px = xa; px < xb; px++) {
      float dx = max(max(x + r - (px + 0.5f), (px + 0.5f) - (x + b - r)), 0.0f);
      if (dx + dy <= r - 1) { pixel(px, py, farbe, 255); continue; }
      pixel(px, py, farbe, constrain((int)((r - sqrtf(dx * dx + dy * dy) + 0.5f) * 255), 0, 255));
    }
  }
}

void kreis(float mx, float my, float r, uint16_t farbe) { rund(mx - r, my - r, 2 * r, 2 * r, r, farbe); }

static void maske(const uint8_t* d, int b, int h, int x, int y, uint16_t farbe) {
  if (x >= x1 || y >= y1 || x + b <= x0 || y + h <= y0) return;
  for (int j = max(0, y0 - y); j < h && y + j < y1; j++)
    for (int i = 0; i < b; i++) pixel(x + i, y + j, farbe, d[j * b + i]);
}

void symbol(const Symbol& s, int mx, int my, uint16_t farbe) {
  maske(s.deckkraft, s.b, s.h, mx - s.b / 2, my - s.h / 2, farbe);
}

// Nächstes Zeichen aus UTF-8 lesen (reicht für alle Zeichen der Schrift)
static uint16_t naechstes(const char*& p) {
  uint8_t c = *p++;
  if (c < 0x80) return c;
  int n = (c & 0xE0) == 0xC0 ? 1 : 2;
  uint16_t z = n == 1 ? c & 0x1F : c & 0x0F;
  while (n-- && *p) z = (z << 6) | (*p++ & 0x3F);
  return z;
}

static const Glyphe* finde(const Schrift& s, uint16_t z) {
  if (z >= 32 && z < 127) return &s.glyphen[z - 32];
  for (int i = 95; i < s.anzahl; i++) if (s.glyphen[i].zeichen == z) return &s.glyphen[i];
  return &s.glyphen['?' - 32];
}

int textBreite(const Schrift& s, const String& t) {
  int b = 0;
  for (const char* p = t.c_str(); *p; ) b += finde(s, naechstes(p))->vorschub;
  return b;
}

void text(const Schrift& s, const String& t, int x, int my, uint16_t farbe, Ausrichtung a) {
  int grundlinie = my + (s.versalhoehe + 1) / 2;
  if (grundlinie + 8 < y0 || grundlinie - 24 > y1) return;
  if (a != LINKS) x -= a == MITTE ? textBreite(s, t) / 2 : textBreite(s, t);
  for (const char* p = t.c_str(); *p; ) {
    const Glyphe* g = finde(s, naechstes(p));
    maske(s.deckkraft + g->start, g->b, g->h, x + g->dx, grundlinie + g->dy, farbe);
    x += g->vorschub;
  }
}

void ladekreis(int mx, int my, int radius, uint16_t farbe) {
  float kopf = (millis() % 900) / 900.0f * 8;
  for (int i = 0; i < 8; i++) {
    float w = i * PI / 4;
    float alter = fmodf(kopf - i + 8, 8) / 8;        // 0 = gerade vorbei, 1 = am ältesten
    float px = mx + cosf(w) * radius, py = my + sinf(w) * radius;
    kreis(px, py, radius * 0.24f * (1.15f - 0.75f * alter), farbe);
  }
}

}  // namespace ui
