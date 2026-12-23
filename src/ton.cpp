#include "ton.h"
#include "frigate.h"
#include <M5Unified.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include "libhelix-aac/aacdec.h"

namespace ton {

static const uint8_t KANAL = 7;
static const char* VERBINDET = "Verbinde …";
static const int EINGANG_MAX = 4096;
static const int AUSGANG_MAX = AAC_MAX_NSAMPS;   // Samples pro Block, nur Mono (spart 6 KB)

static SemaphoreHandle_t sperre = xSemaphoreCreateMutex();
static String wunsch;                 // gewünschter Stream
static String hinweis;
static volatile uint32_t auftrag = 0; // zählt bei jeder Änderung hoch
static TaskHandle_t task = nullptr;

static void setzeHinweis(const String& t) {
  xSemaphoreTake(sperre, portMAX_DELAY);
  hinweis = t;
  xSemaphoreGive(sperre);
}

String meldung() {
  xSemaphoreTake(sperre, portMAX_DELAY);
  String t = hinweis;
  xSemaphoreGive(sperre);
  return t;
}

// Bleiben beim Kamerawechsel bestehen, damit der Speicher nicht zerstückelt wird
static uint8_t* ein = nullptr;
static int16_t* aus = nullptr;
static HAACDecoder dekoder = nullptr;

static void gibFrei() {
  M5.Speaker.end();       // danach greift niemand mehr auf den Puffer zu
  if (dekoder) AACFreeDecoder(dekoder);
  free(aus);
  free(ein);
  dekoder = nullptr; aus = nullptr; ein = nullptr;
}

static bool holeSpeicher() {
  if (!dekoder) dekoder = AACInitDecoder();   // größter Block zuerst
  if (!aus) aus = (int16_t*)malloc(3 * AUSGANG_MAX * sizeof(int16_t));
  if (!ein) ein = (uint8_t*)malloc(EINGANG_MAX);
  if (dekoder && aus && ein) return true;
  gibFrei();
  return false;
}

bool verbindet() { return meldung() == VERBINDET; }

// Spielt den Stream, bis sich der Auftrag ändert oder die Verbindung abbricht
static void spiele(const String& stream, uint32_t meinAuftrag) {
  if (!holeSpeicher()) { setzeHinweis("Ton: zu wenig Speicher"); return; }
  AACFlushCodec(dekoder);
  WiFiClient plain;
  WiFiClientSecure tls;
  HTTPClient http;
  http.useHTTP10(true);   // Rohdaten ohne "chunked"
  frigate::baueAnfrage(http, plain, tls, "/api/go2rtc/api/stream.aac?src=" + stream);
  int code = http.GET();
  if (code != 200) {
    Serial.printf("Ton %s: Fehler %d\n", stream.c_str(), code);
    setzeHinweis(code < 0 ? String("Ton: keine Verbindung") : "Ton: Fehler " + String(code));
    http.end();
    return;
  }

  auto* s = http.getStreamPtr();
  int voll = 0, block = 0, bloecke = 0, fehler = 0, luecken = 0, spitze = 0;
  unsigned long letzteDaten = millis(), statistik = millis();
  while (auftrag == meinAuftrag) {
    int da = s->available();
    if (da > 0 && voll < EINGANG_MAX) {
      int n = s->read(ein + voll, min(da, EINGANG_MAX - voll));
      if (n > 0) { voll += n; letzteDaten = millis(); }
    } else if (da <= 0 && (!http.connected() || millis() - letzteDaten > 10000)) {
      setzeHinweis("Ton unterbrochen");
      break;
    }

    // Anfang eines ADTS-Blocks suchen (Sync-Wort 0xFFF)
    int p = 0;
    while (p + 1 < voll && !(ein[p] == 0xFF && (ein[p + 1] & 0xF6) == 0xF0)) p++;
    if (p > 0) { voll -= p; memmove(ein, ein + p, voll); }
    int laenge = voll >= 7 ? ((ein[3] & 3) << 11) | (ein[4] << 3) | (ein[5] >> 5) : 0;
    if (voll >= 7 && (laenge < 7 || laenge > EINGANG_MAX)) {   // kein echter Block
      voll--; memmove(ein, ein + 1, voll);
      continue;
    }
    if (voll < 7 || voll < laenge) { vTaskDelay(pdMS_TO_TICKS(5)); continue; }

    if ((((ein[2] & 1) << 2) | (ein[3] >> 6)) != 1) {   // Stereo passt nicht in den Puffer
      setzeHinweis("Ton: nur Mono möglich");
      break;
    }

    int16_t* ziel = aus + block * AUSGANG_MAX;
    uint8_t* lies = ein;
    int rest = laenge;
    int err = AACDecode(dekoder, &lies, &rest, ziel);
    voll -= laenge;
    memmove(ein, ein + laenge, voll);
    if (err) { fehler++; continue; }

    AACFrameInfo info;
    AACGetLastFrameInfo(dekoder, &info);
    if (info.outputSamps <= 0) continue;
    while (M5.Speaker.isPlaying(KANAL) >= 2 && auftrag == meinAuftrag) vTaskDelay(pdMS_TO_TICKS(4));
    if (auftrag != meinAuftrag) break;
    if (bloecke > 0 && M5.Speaker.isPlaying(KANAL) == 0) luecken++;
    M5.Speaker.playRaw(ziel, info.outputSamps, info.sampRateOut, info.nChans == 2, 1, KANAL);
    block = (block + 1) % 3;
    if (bloecke++ == 0) setzeHinweis("");
    for (int i = 0; i < info.outputSamps; i++) spitze = max(spitze, abs((int)ziel[i]));

    if (millis() - statistik > 5000) {
      Serial.printf("Ton %s: %d Hz, %d Bloecke, %d Fehler, %d Luecken, Pegel %d, Speicher %u\n",
                    stream.c_str(), info.sampRateOut, bloecke, fehler, luecken, spitze, (unsigned)ESP.getFreeHeap());
      // Völlige Stille gibt es bei einem echten Mikrofon nicht
      setzeHinweis(spitze == 0 ? "Kamera sendet nur Stille" : "");
      spitze = 0;
      statistik = millis();
    }
  }
  M5.Speaker.stop(KANAL);
  while (M5.Speaker.isPlaying(KANAL)) vTaskDelay(pdMS_TO_TICKS(5));   // Puffer wieder frei
  http.end();
}

static void tonTask(void*) {
  for (;;) {
    xSemaphoreTake(sperre, portMAX_DELAY);
    String stream = wunsch;
    uint32_t meinAuftrag = auftrag;
    xSemaphoreGive(sperre);
    if (!stream.length()) gibFrei();
    else if (WiFi.status() == WL_CONNECTED) spiele(stream, meinAuftrag);
    // Warten bis zur nächsten Änderung bzw. 3 s bis zum neuen Versuch
    if (auftrag == meinAuftrag) {
      ulTaskNotifyTake(pdTRUE, stream.length() ? pdMS_TO_TICKS(3000) : portMAX_DELAY);
    }
  }
}

void hoere(const String& stream) {
  xSemaphoreTake(sperre, portMAX_DELAY);
  bool neu = stream != wunsch;
  if (neu) {
    wunsch = stream;
    hinweis = stream.length() ? VERBINDET : "";
    auftrag = auftrag + 1;
  }
  xSemaphoreGive(sperre);
  if (!neu) return;
  if (!task) xTaskCreatePinnedToCore(tonTask, "ton", 10240, nullptr, 2, &task, 0);
  else xTaskNotifyGive(task);
}

}  // namespace ton
