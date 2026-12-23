#pragma once
#include <WiFi.h>
// Im Docker-Netz kommt mDNS nicht an. Namen löst dort der Router oder der Raspi auf
struct MdnsKlasse {
  bool begin(const char*) { return true; }
  IPAddress queryHost(const String&, int) { return {}; }
};
extern MdnsKlasse MDNS;
