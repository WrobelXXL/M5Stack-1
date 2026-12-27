#include "ui.h"

namespace ui {

static const int STREIFEN_H = 10 * FEIN;   // 6 KB; mehr fehlt der Verbindung zur Kamera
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
  uint32_t rb = (((alt & 0xF81F) * (32 - w) + (farbe & 0xF81F) * w + 0x8010) >> 5) & 0xF81F;
  uint32_t g = (((alt & 0x07E0) * (32 - w) + (farbe & 0x07E0) * w + 0x0200) >> 5) & 0x07E0;
  p = __builtin_bswap16(rb | g);
}

bool begin() {
  streifen.setColorDepth(16);
  puffer = (uint16_t*)streifen.createSprite(M5.Display.width(), STREIFEN_H);
  return puffer;
}

static void maleBereich(int x, int y, int b, int h, uint16_t hintergrund, const uint16_t* bild, void (*maler)()) {
  if (!puffer) return;
  x *= FEIN; y *= FEIN; b *= FEIN; h *= FEIN;
  x0 = max(x, 0); x1 = min(x + b, (int)M5.Display.width());
  int ende = min(y + h, (int)M5.Display.height());
  M5.Display.startWrite();
  M5.Display.setClipRect(x0, y, x1 - x0, ende - y);
  for (obenY = max(y, 0); obenY < ende; obenY += STREIFEN_H) {
    y0 = obenY; y1 = min(obenY + STREIFEN_H, ende);
    if (bild) {
      for (int z = y0; z < y1; z++)
        memcpy(puffer + (z - y0) * M5.Display.width() + x0, bild + (z - y) * b, (x1 - x0) * 2);
    } else {
      streifen.fillScreen(hintergrund);
    }
    maler();
    streifen.pushSprite(0, obenY);
    M5.Display.waitDMA();   // Übertragung läuft im Hintergrund: erst danach neu malen
  }
  M5.Display.clearClipRect();
  M5.Display.endWrite();
}

void male(int x, int y, int b, int h, uint16_t hintergrund, void (*maler)()) {
  maleBereich(x, y, b, h, hintergrund, nullptr, maler);
}

void maleAuf(int x, int y, int b, int h, const uint16_t* bild, void (*maler)()) {
  maleBereich(x, y, b, h, 0, bild, maler);
}

void flaeche(int x, int y, int b, int h, uint16_t farbe) {
  M5.Display.fillRect(x * FEIN, y * FEIN, b * FEIN, h * FEIN, farbe);
}

void rund(float x, float y, float b, float h, float r, uint16_t farbe) {
  if (FEIN > 1) { x *= FEIN; y *= FEIN; b *= FEIN; h *= FEIN; r *= FEIN; }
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

void ring(float mx, float my, float r, float breite, float start, float laenge, uint16_t farbe, float deckkraft) {
  if (r < 1 || breite <= 0 || laenge <= 0) return;
  if (FEIN > 1) { mx *= FEIN; my *= FEIN; r *= FEIN; breite *= FEIN; }
  const int voll = deckkraft * 255;
  const float halb = min(breite / 2, r), mitte = r - halb, innen = r - 2 * halb;
  const bool ganz = laenge >= 0.999f;
  const float wa = start * 2 * PI, we = (start + laenge) * 2 * PI;
  const float ax = mx + sinf(wa) * mitte, ay = my - cosf(wa) * mitte;   // Mittelpunkte der runden Enden
  const float ex = mx + sinf(we) * mitte, ey = my - cosf(we) * mitte;
  const float sa = sinf(wa), ca = cosf(wa), se = sinf(we), ce = cosf(we);
  const float aussen2 = (r + 1) * (r + 1), innen2 = innen > 1 ? (innen - 1) * (innen - 1) : 0;
  for (int py = max((int)(my - r) - 1, y0); py < min((int)ceilf(my + r) + 1, y1); py++) {
    float dy = py + 0.5f - my;
    for (int px = max((int)(mx - r) - 1, x0); px < min((int)ceilf(mx + r) + 1, x1); px++) {
      float dx = px + 0.5f - mx, q = dx * dx + dy * dy;
      if (q > aussen2 || q < innen2) continue;
      float abstand = fabsf(sqrtf(q) - mitte);          // von der Mittellinie des Rings
      if (!ganz) {
        // Vorzeichen statt Winkelfunktionen, das ist auf dem ESP32 um ein Vielfaches schneller
        bool nachStart = sa * dy + ca * dx >= 0, vorEnde = se * dy + ce * dx <= 0;
        if (laenge <= 0.5f ? !(nachStart && vorEnde) : !(nachStart || vorEnde)) {   // nur noch die runden Enden
          float a1 = px + 0.5f - ax, a2 = py + 0.5f - ay, e1 = px + 0.5f - ex, e2 = py + 0.5f - ey;
          float n = min(a1 * a1 + a2 * a2, e1 * e1 + e2 * e2);
          if (n > (halb + 1) * (halb + 1)) continue;
          abstand = sqrtf(n);
        }
      }
      float d = halb - abstand + 0.5f;
      if (d > 0) pixel(px, py, farbe, d >= 1 ? voll : (int)(d * voll));
    }
  }
}

static void maske(const uint8_t* d, int b, int h, int x, int y, uint16_t farbe, int staerke = 256) {
  if (x >= x1 || y >= y1 || x + b <= x0 || y + h <= y0) return;
  for (int j = max(0, y0 - y); j < h && y + j < y1; j++)
    for (int i = 0; i < b; i++) pixel(x + i, y + j, farbe, d[j * b + i] * staerke >> 8);
}

void symbol(const Symbol& s, int mx, int my, uint16_t farbe, float deckkraft) {
  maske(s.deckkraft, s.b, s.h, mx * FEIN - s.b / 2, my * FEIN - s.h / 2, farbe, constrain(deckkraft, 0.0f, 1.0f) * 256);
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

static int breiteFein(const Schrift& s, const String& t) {
  int b = 0;
  for (const char* p = t.c_str(); *p; ) b += finde(s, naechstes(p))->vorschub;
  return b;
}

int textBreite(const Schrift& s, const String& t) { return (breiteFein(s, t) + FEIN / 2) / FEIN; }

void text(const Schrift& s, const String& t, int x, int my, uint16_t farbe, Ausrichtung a) {
  x *= FEIN;
  int grundlinie = my * FEIN + (s.versalhoehe + 1) / 2;
  if (grundlinie + 8 * FEIN < y0 || grundlinie - 24 * FEIN > y1) return;
  if (a != LINKS) x -= a == MITTE ? breiteFein(s, t) / 2 : breiteFein(s, t);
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
