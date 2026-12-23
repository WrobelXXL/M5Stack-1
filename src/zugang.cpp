#include "zugang.h"
#include <Preferences.h>
#if __has_include("geraet_daten.h")
#include "geraet_daten.h"
#endif
#if __has_include("wifi_daten.h")
#include "wifi_daten.h"
#endif
#if __has_include("frigate_daten.h")
#include "frigate_daten.h"
#endif
#if __has_include("kamera_daten.h")
#include "kamera_daten.h"
#endif
#if __has_include("update_daten.h")
#include "update_daten.h"
#endif

#ifndef GERAET_NAME
#define GERAET_NAME ""
#endif
#ifndef WLAN_SSID
#define WLAN_SSID ""
#define WLAN_PASSWORT ""
#endif
#ifndef FRIGATE_HOST
#define FRIGATE_HOST ""
#define FRIGATE_PORT 0
#define FRIGATE_BENUTZER ""
#define FRIGATE_PASSWORT ""
#endif
#ifndef KAMERA_BENUTZER
#define KAMERA_BENUTZER ""
#define KAMERA_PASSWORT ""
#endif
#ifndef UPDATE_PASSWORT
#define UPDATE_PASSWORT ""
#endif

Zugang zugang;

// Gespeicherten Wert lesen; steht im Programm ein neuer, diesen übernehmen
static void hole(Preferences& p, const char* name, const char* neu, String& ziel) {
  ziel = p.isKey(name) ? p.getString(name) : String();
  if (!strlen(neu) || ziel == neu) return;
  ziel = neu;
  p.putString(name, neu);
}

void ladeZugang() {
  Preferences p;
  p.begin("zugang", false);
  hole(p, "name", GERAET_NAME, zugang.geraetName);
  if (!zugang.geraetName.length()) zugang.geraetName = "M5Stack";
  hole(p, "wlan", WLAN_SSID, zugang.wlanName);
  hole(p, "wlanpw", WLAN_PASSWORT, zugang.wlanPasswort);
  hole(p, "frihost", FRIGATE_HOST, zugang.frigateHost);
  hole(p, "friuser", FRIGATE_BENUTZER, zugang.frigateBenutzer);
  hole(p, "fripw", FRIGATE_PASSWORT, zugang.frigatePasswort);
  hole(p, "kamuser", KAMERA_BENUTZER, zugang.kameraBenutzer);
  hole(p, "kampw", KAMERA_PASSWORT, zugang.kameraPasswort);
  hole(p, "updpw", UPDATE_PASSWORT, zugang.updatePasswort);
  uint16_t port = p.getUShort("friport", 8971);
  if (FRIGATE_PORT && port != FRIGATE_PORT) p.putUShort("friport", port = FRIGATE_PORT);
  zugang.frigatePort = port;
  p.end();
}
