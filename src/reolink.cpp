#include "reolink.h"
#include "zugang.h"
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>

namespace reolink {

static WiFiClientSecure client;
static String sitzungIp, token;
static unsigned long gesperrtBis = 0;   // Pause nach abgelehntem Login

bool eingerichtet() {
  return zugang.kameraBenutzer.length() > 0 && zugang.kameraPasswort.length() > 0;
}

// Sendet einen Befehl. rsp: 0 = ok, sonst Fehlercode der Kamera
static bool sende(const String& ip, const char* cmd, JsonVariantConst param,
                  JsonDocument& antwort, int& rsp, String& fehler) {
  JsonDocument anfrage;
  JsonObject o = anfrage.add<JsonObject>();
  o["cmd"] = cmd;
  o["action"] = 0;
  o["param"] = param;
  String json;
  serializeJson(anfrage, json);

  String pfad = String("/api.cgi?cmd=") + cmd;
  if (token.length()) pfad += "&token=" + token;
  client.setInsecure();   // Kameras haben ein selbst signiertes Zertifikat
  HTTPClient http;
  http.setReuse(true);
  http.setTimeout(6000);
  http.begin(client, ip, 443, pfad, true);
  http.addHeader("Content-Type", "application/json");
  int code = http.POST(json);
  rsp = -999;
  if (code != 200) {
    Serial.printf("Kamera %s: Fehler %d, Speicher %u, groesster Block %u\n", ip.c_str(), code,
                  (unsigned)heap_caps_get_free_size(MALLOC_CAP_8BIT), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
    fehler = code < 0 ? String("Kamera nicht erreichbar") : "Kamera: HTTP " + String(code);
    http.end();
    return false;
  }
  String text = http.getString();
  http.end();
  if (deserializeJson(antwort, text)) { fehler = "Antwort unlesbar"; return false; }
  rsp = antwort[0]["code"] == 0 ? 0 : (antwort[0]["error"]["rspCode"] | -998);
  if (rsp != 0) {
    fehler = "Kamera-Fehler " + String(rsp);
    Serial.printf("Reolink %s: %d %s\n", cmd, rsp, antwort[0]["error"]["detail"] | "");
  }
  return rsp == 0;
}

static bool anmelden(const String& ip, String& fehler) {
  if (token.length() && sitzungIp == ip) return true;
  abmelden();
  if (!eingerichtet()) { fehler = "Kamera-Zugang fehlt"; return false; }
  if ((long)(gesperrtBis - millis()) > 0) { fehler = "Login abgelehnt, bitte warten"; return false; }
  JsonDocument param, antwort;
  param["User"]["Version"] = "0";
  param["User"]["userName"] = zugang.kameraBenutzer;
  param["User"]["password"] = zugang.kameraPasswort;
  int rsp;
  if (!sende(ip, "Login", param, antwort, rsp, fehler)) {
    if (rsp > -900) {     // Kamera hat abgelehnt: nicht weiter probieren, sonst sperrt sie
      gesperrtBis = millis() + 60000;
      fehler = "Kamera-Login abgelehnt (" + String(rsp) + ")";
    }
    return false;
  }
  token = antwort[0]["value"]["Token"]["name"] | "";
  sitzungIp = ip;
  if (!token.length()) { fehler = "Kein Token erhalten"; return false; }
  return true;
}

static bool befehl(const String& ip, const char* cmd, JsonVariantConst param,
                   JsonDocument& antwort, String& fehler) {
  int rsp;
  if (!anmelden(ip, fehler)) return false;
  if (sende(ip, cmd, param, antwort, rsp, fehler)) return true;
  if (rsp != -6) return false;
  token = "";             // Sitzung abgelaufen: einmal neu anmelden
  if (!anmelden(ip, fehler)) return false;
  return sende(ip, cmd, param, antwort, rsp, fehler);
}

bool liesLicht(const String& ip, bool& an, String& fehler) {
  JsonDocument param, antwort;
  param["channel"] = 0;
  if (!befehl(ip, "GetWhiteLed", param, antwort, fehler)) return false;
  an = (antwort[0]["value"]["WhiteLed"]["state"] | 0) == 1;
  return true;
}

bool setzeLicht(const String& ip, bool an, String& fehler) {
  JsonDocument param, antwort;
  param["WhiteLed"]["channel"] = 0;
  param["WhiteLed"]["state"] = an ? 1 : 0;
  return befehl(ip, "SetWhiteLed", param, antwort, fehler);
}

bool liesNachtsicht(const String& ip, Nachtsicht& modus, String& fehler) {
  JsonDocument param, antwort;
  param["channel"] = 0;
  if (!befehl(ip, "GetIsp", param, antwort, fehler)) return false;
  String t = antwort[0]["value"]["Isp"]["dayNight"] | "";
  modus = t == "Auto" ? NACHT_AUTO : t == "Black&White" ? NACHT_AN
        : t == "Color" ? NACHT_AUS : NACHT_UNBEKANNT;
  return true;
}

// An = Schwarzweiß mit Infrarot, Aus = immer Farbe ohne Infrarot, Auto = Kamera entscheidet
bool setzeNachtsicht(const String& ip, Nachtsicht modus, String& fehler) {
  JsonDocument param, antwort;
  param["channel"] = 0;
  if (!befehl(ip, "GetIsp", param, antwort, fehler)) return false;
  JsonDocument isp;       // übrige Bildeinstellungen unverändert zurückschicken
  isp["Isp"] = antwort[0]["value"]["Isp"];
  isp["Isp"]["dayNight"] = modus == NACHT_AN ? "Black&White" : modus == NACHT_AUS ? "Color" : "Auto";
  antwort.clear();
  if (!befehl(ip, "SetIsp", isp, antwort, fehler)) return false;

  JsonDocument ir;
  ir["IrLights"]["channel"] = 0;
  ir["IrLights"]["state"] = modus == NACHT_AUS ? "Off" : "Auto";
  antwort.clear();
  return befehl(ip, "SetIrLights", ir, antwort, fehler);
}

bool liesMikrofon(const String& ip, bool& an, String& fehler) {
  JsonDocument param, antwort;
  param["channel"] = 0;
  if (!befehl(ip, "GetEnc", param, antwort, fehler)) return false;
  JsonVariant audio = antwort[0]["value"]["Enc"]["audio"];
  if (audio.isNull()) { fehler = "Tonaufnahme unbekannt"; return false; }
  an = audio.as<int>() == 1;
  return true;
}

bool alarm(const String& ip, String& fehler) {
  JsonDocument param, antwort;
  param["channel"] = 0;
  param["alarm_mode"] = "times";
  param["times"] = 1;
  return befehl(ip, "AudioAlarmPlay", param, antwort, fehler);
}

void abmelden() {
  if (token.length()) {
    JsonDocument param, antwort;
    param.to<JsonObject>();
    int rsp;
    String egal;
    sende(sitzungIp, "Logout", param, antwort, rsp, egal);
  }
  token = "";
  sitzungIp = "";
  client.stop();
}

}  // namespace reolink
