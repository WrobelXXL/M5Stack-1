#include "frigate.h"
#include "ui.h"
#include "zugang.h"
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <WiFiUdp.h>
#include <HTTPClient.h>
#include <ESPmDNS.h>
#include <ArduinoJson.h>

namespace frigate {

static WiFiClientSecure clientTls;
static WiFiClient clientPlain;
static int https = -1;    // -1 = noch unbekannt, 1 = HTTPS, 0 = HTTP
static String token;      // Sitzungs-Token (JWT) nach dem Login
static SemaphoreHandle_t tokenSperre = xSemaphoreCreateMutex();   // der Ton-Task liest mit
static String serverIp;
static bool mdnsGestartet = false;

bool eingerichtet() {
  return zugang.frigateBenutzer.length() > 0 && zugang.frigatePasswort.length() > 0;
}

static String codeText(int code) {
  if (code < 0)    return HTTPClient::errorToString(code);
  if (code == 401) return "Benutzer/Passwort falsch";
  if (code == 403) return "Keine Berechtigung";
  if (code == 404) return "Nicht gefunden";
  if (code == 429) return "Zu viele Versuche, bitte warten";
  return "HTTP-Fehler " + String(code);
}

// Überspringt einen DNS-Namen (Labels oder Kompressions-Zeiger)
static int ueberspringeName(const uint8_t* b, int laenge, int pos) {
  while (pos < laenge) {
    uint8_t l = b[pos];
    if (l == 0) return pos + 1;
    if ((l & 0xC0) == 0xC0) return pos + 2;
    pos += l + 1;
  }
  return -1;
}

// Fragt den DNS-Server des Routers direkt (A-Record). Nötig, weil der ESP32
// Namen auf ".local" sonst nur per mDNS sucht – manche Router kennen sie aber per DNS.
static bool dnsAbfrage(const String& name, IPAddress& ergebnis) {
  uint8_t paket[300];
  uint16_t id = esp_random() & 0xFFFF;
  int n = 0;
  paket[n++] = id >> 8; paket[n++] = id & 0xFF;
  paket[n++] = 0x01; paket[n++] = 0x00;            // Standardabfrage, rekursiv
  paket[n++] = 0; paket[n++] = 1;                  // 1 Frage
  for (int i = 0; i < 6; i++) paket[n++] = 0;
  int start = 0;
  while (start <= (int)name.length() && n < 280) {
    int punkt = name.indexOf('.', start);
    if (punkt < 0) punkt = name.length();
    int l = punkt - start;
    if (l <= 0 || l > 63) break;
    paket[n++] = l;
    memcpy(paket + n, name.c_str() + start, l);
    n += l;
    start = punkt + 1;
  }
  paket[n++] = 0;
  paket[n++] = 0; paket[n++] = 1;                  // Typ A
  paket[n++] = 0; paket[n++] = 1;                  // Klasse IN

  WiFiUDP udp;
  if (!udp.begin(40000 + (esp_random() % 2000))) return false;
  udp.beginPacket(WiFi.dnsIP(), 53);
  udp.write(paket, n);
  udp.endPacket();

  uint8_t a[512];
  int laenge = 0;
  unsigned long t = millis();
  while (millis() - t < 2000) {
    if (udp.parsePacket() > 0) { laenge = udp.read(a, sizeof(a)); break; }
    delay(5);
  }
  udp.stop();
  if (laenge < 12 || a[0] != (id >> 8) || a[1] != (id & 0xFF) || (a[3] & 0x0F) != 0) return false;

  int antworten = (a[6] << 8) | a[7];
  int pos = ueberspringeName(a, laenge, 12);
  if (pos < 0) return false;
  pos += 4;                                        // Typ + Klasse der Frage
  for (int i = 0; i < antworten && pos > 0 && pos + 10 <= laenge; i++) {
    pos = ueberspringeName(a, laenge, pos);
    if (pos < 0 || pos + 10 > laenge) return false;
    int typ = (a[pos] << 8) | a[pos + 1];
    int rdLaenge = (a[pos + 8] << 8) | a[pos + 9];
    pos += 10;
    if (typ == 1 && rdLaenge == 4 && pos + 4 <= laenge) {
      ergebnis = IPAddress(a[pos], a[pos + 1], a[pos + 2], a[pos + 3]);
      return true;
    }
    pos += rdLaenge;
  }
  return false;
}

// Findet die IP des Frigate-Servers: direkt, per Router-DNS oder per mDNS
static bool findeServer(String& fehler) {
  if (serverIp.length()) return true;
  String host = zugang.frigateHost;
  IPAddress ip;
  if (ip.fromString(host)) { serverIp = host; return true; }
  if (dnsAbfrage(host, ip)) { serverIp = ip.toString(); }
  if (!serverIp.length() && host.endsWith(".local")) {
    if (!mdnsGestartet) { MDNS.begin("m5stack-uhr"); mdnsGestartet = true; }
    ip = MDNS.queryHost(host.substring(0, host.length() - 6), 3000);
    if (ip.toString() != "0.0.0.0") { serverIp = ip.toString(); }
  }
  if (!serverIp.length() && WiFi.hostByName(host.c_str(), ip) == 1) {
    serverIp = ip.toString();
  }
  if (!serverIp.length()) { fehler = host + " nicht gefunden"; return false; }
  Serial.printf("Frigate-Server: %s -> %s\n", host.c_str(), serverIp.c_str());
  return true;
}

static void setzeToken(const String& t) {
  xSemaphoreTake(tokenSperre, portMAX_DELAY);
  token = t;
  xSemaphoreGive(tokenSperre);
}

void baueAnfrage(HTTPClient& http, WiFiClient& plain, WiFiClientSecure& tls, const String& pfad) {
  http.setReuse(true);    // Verbindung offen halten -> schnellere Bilder
  http.setTimeout(8000);
  if (https != 0) {
    tls.setInsecure();    // Frigate nutzt meist ein selbst signiertes Zertifikat
    http.begin(tls, serverIp, zugang.frigatePort, pfad, true);
  } else {
    http.begin(plain, serverIp, zugang.frigatePort, pfad, false);
  }
  xSemaphoreTake(tokenSperre, portMAX_DELAY);
  String t = token;
  xSemaphoreGive(tokenSperre);
  if (t.length()) http.addHeader("Cookie", "frigate_token=" + t);
}

static void beginne(HTTPClient& http, const String& pfad) {
  baueAnfrage(http, clientPlain, clientTls, pfad);
}

static int loginVersuch(String& fehler);

// Meldet sich an. Beim ersten Mal wird erkannt, ob der Port HTTPS oder HTTP spricht.
int anmelden(String& fehler) {
  if (!findeServer(fehler)) return -1;
  if (https != -1) return loginVersuch(fehler);

  https = 1;
  int code = loginVersuch(fehler);
  if (code == HTTPC_ERROR_CONNECTION_REFUSED) {
    Serial.println("HTTPS geht nicht, versuche HTTP");
    clientTls.stop();
    https = 0;
    fehler = "";
    code = loginVersuch(fehler);
  }
  if (code == HTTPC_ERROR_CONNECTION_REFUSED) https = -1;   // beim nächsten Mal neu testen
  return code;
}

static int loginVersuch(String& fehler) {
  setzeToken("");
  HTTPClient http;
  beginne(http, "/api/login");
  http.addHeader("Content-Type", "application/json");
  http.addHeader("X-CSRF-TOKEN", "1");
  const char* sammeln[] = { "Set-Cookie" };
  http.collectHeaders(sammeln, 1);

  JsonDocument body;
  body["user"] = zugang.frigateBenutzer;
  body["password"] = zugang.frigatePasswort;
  String json;
  serializeJson(body, json);

  int code = http.POST(json);
  if (code == 200) {
    String cookie = http.header("Set-Cookie");
    int a = cookie.indexOf("frigate_token=");
    if (a >= 0) {
      a += strlen("frigate_token=");
      int e = cookie.indexOf(';', a);
      setzeToken(cookie.substring(a, e < 0 ? cookie.length() : e));
    }
    if (!token.length()) { code = -200; fehler = "Kein Token erhalten"; }
  } else {
    fehler = codeText(code);
  }
  http.end();
  Serial.printf("Login: %d %s\n", code, fehler.c_str());
  return code;
}

// Rechnername aus "rtsp://benutzer:passwort@host:554/pfad"
static String hostAus(const String& url) {
  int a = url.indexOf("://");
  if (a < 0) return "";
  int at = url.lastIndexOf('@');
  a = at > a ? at + 1 : a + 3;
  int e = a;
  while (e < (int)url.length() && url[e] != ':' && url[e] != '/') e++;
  return url.substring(a, e);
}

int ladeKameras(std::vector<Kamera>& kameras, String& fehler) {
  HTTPClient http;
  http.useHTTP10(true);   // kein "chunked" -> JSON direkt aus dem Stream lesen
  beginne(http, "/api/config");
  int code = http.GET();
  if (code != 200) { fehler = codeText(code); http.end(); return code; }

  // Aus der großen Konfiguration nur das Nötige übernehmen
  JsonDocument filter;
  filter["cameras"]["*"]["enabled"] = true;
  filter["cameras"]["*"]["enabled_in_config"] = true;
  filter["cameras"]["*"]["ffmpeg"]["inputs"][0]["path"] = true;
  if (FEIN > 1) filter["cameras"]["*"]["detect"]["height"] = true;
  filter["go2rtc"]["streams"] = true;
  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, http.getStream(),
                                             DeserializationOption::Filter(filter),
                                             DeserializationOption::NestingLimit(20));
  http.end();
  if (err) { fehler = String("Config: ") + err.c_str(); return -300; }

  kameras.clear();
  for (JsonPair p : doc["cameras"].as<JsonObject>()) {
    bool an = p.value()["enabled"] | true;
    if (!(p.value()["enabled_in_config"] | an)) continue;   // in der Konfiguration ganz abgeschaltet
    Kamera k;
    k.an = an;
    k.name = p.key().c_str();
    k.hoehe = p.value()["detect"]["height"] | 0;
    // Letzter Eingang = kleiner Stream. Zeigt er auf go2rtc (127.0.0.1), steht dort die Kamera-IP
    JsonArray eingaenge = p.value()["ffmpeg"]["inputs"].as<JsonArray>();
    if (eingaenge.size()) {
      String pfad = eingaenge[eingaenge.size() - 1]["path"] | "";
      k.ip = hostAus(pfad);
      if (k.ip == "127.0.0.1" || k.ip == "localhost") {
        k.tonStream = pfad.substring(pfad.lastIndexOf('/') + 1);
        int f = k.tonStream.indexOf('?');
        if (f >= 0) k.tonStream = k.tonStream.substring(0, f);
        JsonVariant quelle = doc["go2rtc"]["streams"][k.tonStream];
        if (quelle.is<JsonArray>()) quelle = quelle[0];
        k.ip = hostAus(quelle | "");
      }
    }
    Serial.printf("Kamera %s: %s, IP %s, Ton %s\n", k.name.c_str(), k.an ? "an" : "aus", k.ip.c_str(), k.tonStream.c_str());
    kameras.push_back(k);
  }
  return 200;
}

// Schickt einen Text über eine WebSocket-Verbindung (Clients müssen maskieren)
static void sendeWs(Client& c, uint8_t art, const String& text) {
  uint8_t kopf[8] = { (uint8_t)(0x80 | art) }, maske[4];
  int k = 2;
  size_t n = text.length();
  if (n < 126) kopf[1] = 0x80 | n;
  else { kopf[1] = 0x80 | 126; kopf[2] = n >> 8; kopf[3] = n & 0xFF; k = 4; }
  esp_fill_random(maske, 4);
  std::vector<uint8_t> paket(k + 4 + n);
  memcpy(&paket[0], kopf, k);
  memcpy(&paket[k], maske, 4);
  for (size_t i = 0; i < n; i++) paket[k + 4 + i] = text[i] ^ maske[i % 4];
  c.write(paket.data(), paket.size());
}

// Frigate schaltet Kameras nur über seine Live-Verbindung (/ws), nicht über normale Aufrufe
int schalteKameras(const std::vector<Kamera>& kameras, bool an, String& fehler) {
  WiFiClient plain;
  WiFiClientSecure tls;
  tls.setInsecure();
  Client& c = https == 1 ? (Client&)tls : (Client&)plain;
  c.setTimeout(5000);
  if (!c.connect(serverIp.c_str(), zugang.frigatePort)) { fehler = "Keine Verbindung zu Frigate"; return -1; }
  xSemaphoreTake(tokenSperre, portMAX_DELAY);
  String t = token;
  xSemaphoreGive(tokenSperre);
  c.print("GET /ws HTTP/1.1\r\nHost: " + serverIp + ":" + String(zugang.frigatePort) +
          "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Version: 13"
          "\r\nSec-WebSocket-Key: bTVzdGFjay1rYW1lcmEtMQ==\r\nCookie: frigate_token=" + t + "\r\n\r\n");
  String zeile = c.readStringUntil('\n');             // "HTTP/1.1 101 Switching Protocols"
  int code = zeile.substring(9, 12).toInt();
  if (code != 101) {
    fehler = code ? codeText(code) : String("Frigate antwortet nicht");
    c.stop();
    return code ? code : -1;
  }
  while (c.connected() && c.readStringUntil('\n').length() > 1) {}   // Rest des Kopfs

  for (auto& k : kameras)
    sendeWs(c, 1, "{\"topic\":\"" + k.name + "/enabled/set\",\"payload\":\"" + (an ? "ON" : "OFF") + "\"}");

  // Frigate bestätigt jede Kamera mit ".../enabled/state"
  static const char SUCHE[] = "/enabled/state";
  size_t treffer = 0, passt = 0;
  unsigned long start = millis();
  while (treffer < kameras.size() && millis() - start < 3000 && c.connected()) {
    if (!c.available()) { delay(5); continue; }
    char z = c.read();
    passt = z == SUCHE[passt] ? passt + 1 : z == SUCHE[0] ? 1 : 0;
    if (!SUCHE[passt]) { treffer++; passt = 0; }
  }
  sendeWs(c, 8, "");
  c.stop();
  Serial.printf("Kameras %s: %u von %u bestätigt\n", an ? "ein" : "aus", (unsigned)treffer, (unsigned)kameras.size());
  return 200;
}

size_t ladeBild(const String& kamera, int hoehe, uint8_t* puffer, size_t max,
                int& code, String& fehler, void (*warten)()) {
  HTTPClient http;
  beginne(http, "/api/" + kamera + "/latest.jpg?h=" + String(hoehe) + "&height=" + String(hoehe) + (FEIN > 1 ? "&quality=85" : "&quality=60"));
  http.setTimeout(2000);
  http.setConnectTimeout(2000);
  code = http.GET();
  if (code != 200) {
    fehler = codeText(code);
    http.end();
    if (code < 0) trennen();         // die nächste Anfrage bekommt eine frische Verbindung
    return 0;
  }

  int groesse = http.getSize();   // -1 = unbekannt
  if (groesse > (int)max) {
    fehler = "Bild zu groß (" + String(groesse / 1024) + " KB)"; code = -400; http.end(); return 0;
  }
  auto* stream = http.getStreamPtr();
  size_t gelesen = 0;
  size_t ziel = groesse > 0 ? (size_t)groesse : max;
  unsigned long start = millis();
  while (gelesen < ziel && millis() - start < 4000) {
    size_t verfuegbar = stream->available();
    if (verfuegbar) {
      gelesen += stream->readBytes(puffer + gelesen, min(verfuegbar, ziel - gelesen));
    } else if (!http.connected()) {
      break;
    } else {
      delay(2);
    }
    if (warten) warten();
  }
  http.end();
  if (groesse > 0 && gelesen != (size_t)groesse) {
    fehler = "Bild unvollständig"; code = -401; return 0;
  }
  return gelesen;
}

void trennen() {
  clientTls.stop();
  clientPlain.stop();
}

}  // namespace frigate
