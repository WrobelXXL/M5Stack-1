#pragma once
#include <WiFi.h>

class WiFiUDP {
  int fd = -1;
  IPAddress ziel;
  uint16_t zielPort = 0;
  std::vector<uint8_t> raus, rein;
public:
  ~WiFiUDP() { stop(); }
  int begin(uint16_t port);
  void beginPacket(IPAddress ip, uint16_t port) { ziel = ip; zielPort = port; raus.clear(); }
  size_t write(const uint8_t* d, size_t n) { raus.insert(raus.end(), d, d + n); return n; }
  int endPacket();
  int parsePacket();
  int read(uint8_t* d, size_t n);
  void stop();
};
